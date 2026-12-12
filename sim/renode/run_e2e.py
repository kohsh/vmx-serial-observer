#!/usr/bin/env python3
"""
Headless Full-ELF End-to-End Integration Test (Renode + real server --mock-mixer).

Boots the exact STM32F411CE FreeRTOS binary (`client.elf`) inside Renode, bridges its
emulated USART1 to `server --mock-mixer`, drives real encoder detents and pushbutton
presses over `VmxDeckFrontPanel.cs`, and verifies:
  1. FreeRTOS boot + ST7789VW SPI1/DMA2 initial render, at the panel size the
     board's spec.h declares (Renode's frame headers must advertise it too)
  2. Handshake (`CLIENT_HELLO` -> `SERVER_HELLO` -> Snapshot) + PC13 LED solid ON
  3. Knob 2 turn -> `SET_DEVICE_VOLUME` received by server
  4. Knob 1 push -> `SET_DEVICE_MUTE` received by server
  5. Mode cycling across all 5 modes with distinct RGB565 framebuffers
  6. Settings mode Backlight adjustment -> real TIM2_CH2 PWM duty drops 100% -> 70%
  7. Long-press Knob 2 -> Display Sleep (0% PWM + all-black screen) & Wake (70% PWM)
"""

import argparse
import hashlib
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

# Import the shared board_spec module without leaving __pycache__/ in the tree.
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/board"))
from board_spec import DEFAULT_BOARD, read_display_spec  # noqa: E402

# Panel geometry; set from the board's spec.h by configure_geometry().
LCD_W = 0
LCD_H = 0
FRAME_BYTES = 0
HEADER_STRIP_BYTES = 0


def configure_geometry(repo: Path, board: str) -> None:
    """Take the panel size from src/client/boards/<board>/include/vmxdeck/board/spec.h."""
    global LCD_W, LCD_H, FRAME_BYTES, HEADER_STRIP_BYTES
    spec = read_display_spec(repo, board)
    LCD_W, LCD_H = spec.width, spec.height
    FRAME_BYTES = spec.frame_bytes
    HEADER_STRIP_BYTES = LCD_W * spec.strip_height * 2


def header_hash(fb: bytes) -> str:
    """Hash Strip 0 (top 24 rows: mode pill + index badge), invariant to peak animations."""
    return hashlib.sha256(fb[:HEADER_STRIP_BYTES]).hexdigest()


def find_renode(repo: Path) -> str:
    portable = repo / ".renode-portable"
    for c in (
        shutil.which("renode"),
        shutil.which("Renode"),
        str(portable / "renode"),
        str(portable / "Renode.exe"),
        str(portable / "bin" / "Renode.exe"),
        str(portable / "Renode.app" / "Contents" / "MacOS" / "renode"),
        "/opt/homebrew/bin/renode",
        "/Applications/Renode.app/Contents/MacOS/renode",
        r"C:\Program Files\Renode\bin\Renode.exe",
    ):
        if c and Path(c).is_file():
            return c
    raise FileNotFoundError("Renode not found on PATH, in .renode-portable/, or in standard install paths")


def recv_exact(sock: socket.socket, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("Socket closed")
        buf.extend(chunk)
    return bytes(buf)


def wait_tcp(host: str, port: int, timeout_s: float = 20.0) -> bool:
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        try:
            with socket.create_connection((host, port), timeout=0.3):
                return True
        except OSError:
            time.sleep(0.1)
    return False


def save_rgb565_ppm(fb: bytes, path: Path) -> None:
    rgb = bytearray(LCD_W * LCD_H * 3)
    for i in range(LCD_W * LCD_H):
        px = fb[i * 2] | (fb[i * 2 + 1] << 8)
        rgb[i * 3 + 0] = ((px >> 11) & 0x1F) * 255 // 31
        rgb[i * 3 + 1] = ((px >> 5) & 0x3F) * 255 // 63
        rgb[i * 3 + 2] = (px & 0x1F) * 255 // 31
    path.write_bytes(f"P6\n{LCD_W} {LCD_H}\n255\n".encode("ascii") + bytes(rgb))


class HeadlessPanelClient:
    def __init__(self, host: str, port: int) -> None:
        self.sock = socket.create_connection((host, port), timeout=5.0)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.lock = threading.Lock()
        self.fb = bytes(FRAME_BYTES)
        self.led_on = False
        self.backlight_pct = 0
        self.frames_rx = 0
        self.size_mismatch = None  # (width, height) of a wrong-sized frame
        self.stop_ev = threading.Event()
        self.rx_thread = threading.Thread(target=self._rx_loop, daemon=True)
        self.rx_thread.start()

    def _rx_loop(self) -> None:
        try:
            while not self.stop_ev.is_set():
                hdr = recv_exact(self.sock, 8)
                if hdr[:2] != b"VF":
                    break
                led = hdr[2] != 0
                bl = hdr[3]
                width, height = struct.unpack_from("<HH", hdr, 4)
                if (width, height) != (LCD_W, LCD_H):
                    # Renode's panel size (the .repl) disagrees with spec.h.
                    self.size_mismatch = (width, height)
                    break
                data = recv_exact(self.sock, FRAME_BYTES)
                with self.lock:
                    self.led_on = led
                    self.backlight_pct = bl
                    self.fb = data
                    self.frames_rx += 1
        except OSError:
            pass

    def snapshot(self):
        with self.lock:
            return self.frames_rx, self.led_on, self.backlight_pct, self.fb

    def wait_for(self, predicate, timeout_s: float = 10.0, desc: str = "") -> bool:
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            if predicate(*self.snapshot()):
                return True
            time.sleep(0.05)
        print(f"[e2e] TIMEOUT waiting for: {desc}", file=sys.stderr)
        return False

    def turn_encoder(self, enc_id: int, detents: int) -> None:
        self.sock.sendall(struct.pack("<BBbB", ord("E"), enc_id, detents, 0))

    def set_button(self, btn_id: int, pressed: bool) -> None:
        self.sock.sendall(struct.pack("<BBBB", ord("B"), btn_id, 1 if pressed else 0, 0))

    def press_button(self, btn_id: int, virtual_ms: int = 80) -> None:
        """Pulse pushbutton for exact MCU virtual time via VmxDeckFrontPanel 'P' command."""
        units_10ms = max(1, min(255, (virtual_ms + 9) // 10))
        self.sock.sendall(struct.pack("<BBBB", ord("P"), btn_id, units_10ms, 0))

    def close(self) -> None:
        self.stop_ev.set()
        try:
            self.sock.close()
        except OSError:
            pass


class UartRelay:
    def __init__(self, srv_port: int, uart_port: int) -> None:
        self.srv_port = srv_port
        self.uart_port = uart_port
        self.stop_ev = threading.Event()
        self.thread = threading.Thread(target=self._run, daemon=True)

    def start(self) -> None:
        self.thread.start()

    def stop(self) -> None:
        self.stop_ev.set()

    def _pipe(self, src: socket.socket, dst: socket.socket) -> None:
        try:
            while not self.stop_ev.is_set():
                d = src.recv(1024)
                if not d:
                    break
                dst.sendall(d)
        except OSError:
            pass

    def _run(self) -> None:
        s1 = None
        s2 = None
        deadline = time.monotonic() + 15.0
        while not self.stop_ev.is_set() and time.monotonic() < deadline:
            try:
                s1 = socket.create_connection(("127.0.0.1", self.uart_port), timeout=1.0)
                s2 = socket.create_connection(("127.0.0.1", self.srv_port), timeout=1.0)
                break
            except OSError:
                for s in (s1, s2):
                    if s is not None:
                        try:
                            s.close()
                        except OSError:
                            pass
                s1 = s2 = None
                time.sleep(0.1)
        if s1 is None or s2 is None:
            return
        s1.settimeout(None)
        s2.settimeout(None)
        s1.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        s2.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        t1 = threading.Thread(target=self._pipe, args=(s1, s2), daemon=True)
        t2 = threading.Thread(target=self._pipe, args=(s2, s1), daemon=True)
        t1.start()
        t2.start()
        while not self.stop_ev.is_set() and t1.is_alive() and t2.is_alive():
            time.sleep(0.05)
        for s in (s1, s2):
            try:
                s.close()
            except OSError:
                pass


def main() -> int:
    repo = Path(__file__).resolve().parent.parent.parent
    parser = argparse.ArgumentParser(description="Headless Renode E2E test for client.elf")
    parser.add_argument("--elf", default=str(repo / "build/firmware-debug/src/client/client.elf"))
    parser.add_argument("--server", default=str(repo / "build/host-debug/src/server/server"))
    parser.add_argument("--capture-dir", default="", help="Optional directory to dump PPM frames of all 5 modes")
    parser.add_argument("--board", default=DEFAULT_BOARD, help="Board package whose spec.h sets the panel size")
    args = parser.parse_args()
    configure_geometry(repo, args.board)

    capture_dir = Path(args.capture_dir) if args.capture_dir else None
    if capture_dir:
        capture_dir.mkdir(parents=True, exist_ok=True)

    elf_path = Path(args.elf).resolve()
    server_path = Path(args.server).resolve()
    if not elf_path.is_file():
        print(f"[e2e] ERROR: ELF not found: {elf_path}", file=sys.stderr)
        return 1
    if not server_path.is_file():
        print(f"[e2e] ERROR: server binary not found: {server_path}", file=sys.stderr)
        return 1

    renode_bin = find_renode(repo)
    srv_port = 19000
    uart_port = 19001
    panel_port = 9100

    srv_logs: list[str] = []
    srv_log_lock = threading.Lock()
    renode_logs: list[str] = []
    renode_log_lock = threading.Lock()

    def collect_logs(proc: subprocess.Popen, dst: list[str], lock: threading.Lock, max_lines: int = 400) -> None:
        assert proc.stdout is not None
        for line in proc.stdout:
            with lock:
                dst.append(line.rstrip())
                if len(dst) > max_lines:
                    del dst[: len(dst) - max_lines]

    def has_log(substr: str) -> bool:
        with srv_log_lock:
            return any(substr in l for l in srv_logs)

    procs: list[subprocess.Popen] = []
    relay = UartRelay(srv_port, uart_port)
    panel = None
    passed = False

    try:
        # 1. Start real host server with --mock-mixer
        srv = subprocess.Popen(
            [
                str(server_path),
                "--mock-mixer",
                "--tcp", str(srv_port),
                "--bind", "127.0.0.1",
                "--peakSamplingPeriod", "200",
                "--heartbeatTimeout", "30000",
            ],
            cwd=repo,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
        )
        procs.append(srv)
        threading.Thread(target=collect_logs, args=(srv, srv_logs, srv_log_lock), daemon=True).start()
        assert wait_tcp("127.0.0.1", srv_port, 15.0), "server failed to bind"

        # 2. Start Renode executing exact client.elf
        resc = f"$elf=@{elf_path.as_posix()}; $uartPort={uart_port}; include @sim/renode/vmxdeck_client.resc"
        renode = subprocess.Popen(
            [renode_bin, "--disable-xwt", "--console", "-e", resc],
            cwd=repo,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
        )
        procs.append(renode)
        threading.Thread(target=collect_logs, args=(renode, renode_logs, renode_log_lock), daemon=True).start()
        assert wait_tcp("127.0.0.1", panel_port, 60.0), "Renode panel bridge failed to bind"

        panel = HeadlessPanelClient("127.0.0.1", panel_port)

        # Wait for first frame from ST7789VW
        frame_ok = panel.wait_for(lambda n, led, bl, fb: n >= 1 and bl == 100, 25.0, "initial frame + 100% BL")
        assert panel.size_mismatch is None, (
            f"Renode panel sends {panel.size_mismatch[0]}x{panel.size_mismatch[1]} frames but "
            f"{args.board}/include/vmxdeck/board/spec.h declares {LCD_W}x{LCD_H}: fix the .repl panel width/height"
        )
        assert frame_ok, "no initial frame"
        _, _, _, fb_wait = panel.snapshot()
        h_wait = hashlib.sha256(fb_wait).hexdigest()
        print(f"[e2e] PASS 1/7: client.elf booted FreeRTOS and rendered initial {LCD_W}x{LCD_H} frame (BL=100%)", flush=True)

        # 3. Connect USART1 relay -> server handshake & snapshot
        relay.start()
        deadline = time.monotonic() + 20.0
        while time.monotonic() < deadline and not has_log("TX SNAPSHOT"):
            time.sleep(0.05)
        assert has_log("TX SNAPSHOT"), f"Missing TX SNAPSHOT in server logs: {srv_logs}"
        assert panel.wait_for(
            lambda n, led, bl, fb: led and hashlib.sha256(fb).hexdigest() != h_wait,
            15.0,
            "synced Mixer List framebuffer + PC13 LED ON",
        )
        time.sleep(0.5)  # Allow live peak bars to draw
        _, _, _, fb_mode1 = panel.snapshot()
        if capture_dir:
            save_rgb565_ppm(fb_mode1, capture_dir / "mode1_mixer.ppm")
        print("[e2e] PASS 2/7: CLIENT_HELLO -> SERVER_HELLO -> Snapshot synced (PC13 LED ON)", flush=True)

        # 4. Turn Encoder 2 (+5 detents) -> verify server receives SET_DEVICE_VOLUME
        panel.turn_encoder(2, 5)
        deadline = time.monotonic() + 10.0
        while time.monotonic() < deadline and not has_log("SET_DEVICE_VOLUME"):
            time.sleep(0.05)
        assert has_log("SET_DEVICE_VOLUME"), f"Missing SET_DEVICE_VOLUME in server logs: {srv_logs[-10:]}"
        print("[e2e] PASS 3/7: Encoder 2 rotation triggered real SET_DEVICE_VOLUME over USART1", flush=True)

        # 5. Push Encoder 2 -> verify server receives SET_DEVICE_MUTE
        panel.press_button(2, virtual_ms=80)
        deadline = time.monotonic() + 12.0
        while time.monotonic() < deadline and not has_log("SET_DEVICE_MUTE"):
            time.sleep(0.05)
        assert has_log("SET_DEVICE_MUTE"), f"Missing SET_DEVICE_MUTE in server logs: {srv_logs[-10:]}"
        # Unmute cleanly so Focus/Fader captures look vibrant
        panel.press_button(2, virtual_ms=80)
        deadline = time.monotonic() + 12.0
        while time.monotonic() < deadline and not has_log("muted=false"):
            time.sleep(0.05)
        assert has_log("muted=false"), f"Missing unmute ACK in server logs: {srv_logs[-10:]}"
        print("[e2e] PASS 4/7: Encoder 2 pushbutton triggered real SET_DEVICE_MUTE over USART1", flush=True)

        # 6. Cycle through Modes 2, 3, 4 (and dim BL to 70%), and Mode 5 via Encoder 1 pushbutton
        mode_header_hashes = {header_hash(fb_mode1)}
        mode_full_hashes = {hashlib.sha256(fb_mode1).hexdigest()}

        # Mode 2: Focus Big VU
        panel.press_button(1, virtual_ms=80)
        assert panel.wait_for(
            lambda n, led, bl, fb: header_hash(fb) not in mode_header_hashes,
            15.0,
            "Mode 2 (Focus Big VU) header transition",
        )
        time.sleep(0.4)
        _, _, _, fb_mode2 = panel.snapshot()
        mode_header_hashes.add(header_hash(fb_mode2))
        h2 = hashlib.sha256(fb_mode2).hexdigest()
        assert h2 not in mode_full_hashes, "Mode 2 framebuffer identical to Mode 1"
        mode_full_hashes.add(h2)
        if capture_dir:
            save_rgb565_ppm(fb_mode2, capture_dir / "mode2_focus.ppm")

        # Mode 3: Console Fader Bank
        panel.press_button(1, virtual_ms=80)
        assert panel.wait_for(
            lambda n, led, bl, fb: header_hash(fb) not in mode_header_hashes,
            15.0,
            "Mode 3 (Console Fader Bank) header transition",
        )
        time.sleep(0.4)
        _, _, _, fb_mode3 = panel.snapshot()
        mode_header_hashes.add(header_hash(fb_mode3))
        h3 = hashlib.sha256(fb_mode3).hexdigest()
        assert h3 not in mode_full_hashes, "Mode 3 framebuffer duplicate"
        mode_full_hashes.add(h3)
        if capture_dir:
            save_rgb565_ppm(fb_mode3, capture_dir / "mode3_faders.ppm")

        # Mode 4: Settings -> move K1 to Backlight (row 2), turn K2 (-3 -> 70%)
        panel.press_button(1, virtual_ms=80)
        assert panel.wait_for(
            lambda n, led, bl, fb: header_hash(fb) not in mode_header_hashes,
            15.0,
            "Mode 4 (Settings) header transition",
        )
        time.sleep(0.4)
        _, _, _, fb_settings_initial = panel.snapshot()
        h_settings_initial = hashlib.sha256(fb_settings_initial).hexdigest()
        mode_header_hashes.add(header_hash(fb_settings_initial))

        panel.turn_encoder(1, 2)
        assert panel.wait_for(
            lambda n, led, bl, fb: hashlib.sha256(fb).hexdigest() != h_settings_initial,
            10.0,
            "Settings cursor moved to Backlight row",
        )
        panel.turn_encoder(2, -3)
        assert panel.wait_for(lambda n, led, bl, fb: bl == 70, 15.0, "TIM2_CH2 PWM backlight == 70%")
        time.sleep(0.4)
        _, _, _, fb_mode4 = panel.snapshot()
        h4 = hashlib.sha256(fb_mode4).hexdigest()
        assert h4 not in mode_full_hashes, "Mode 4 framebuffer duplicate"
        mode_full_hashes.add(h4)
        if capture_dir:
            save_rgb565_ppm(fb_mode4, capture_dir / "mode4_settings.ppm")
        print("[e2e] PASS 5/7: Settings Backlight adjusted real TIM2_CH2 PWM duty 100% -> 70%", flush=True)

        # Mode 5: Link Diagnostics
        panel.press_button(1, virtual_ms=80)
        assert panel.wait_for(
            lambda n, led, bl, fb: header_hash(fb) not in mode_header_hashes,
            15.0,
            "Mode 5 (Link Diagnostics) header transition",
        )
        time.sleep(0.4)
        _, _, _, fb_mode5 = panel.snapshot()
        mode_header_hashes.add(header_hash(fb_mode5))
        h5 = hashlib.sha256(fb_mode5).hexdigest()
        assert h5 not in mode_full_hashes, "Mode 5 framebuffer duplicate"
        mode_full_hashes.add(h5)
        if capture_dir:
            save_rgb565_ppm(fb_mode5, capture_dir / "mode5_diag.ppm")
        print(f"[e2e] PASS 6/7: All 5 application modes rendered distinct {LCD_W}x{LCD_H} RGB565 frames", flush=True)

        # 7. Long-press Encoder 1 (>= 700ms virtual time) -> Display Sleep (0% BL + all black), then wake
        panel.press_button(1, virtual_ms=900)
        assert panel.wait_for(
            lambda n, led, bl, fb: bl == 0 and fb == bytes(FRAME_BYTES),
            15.0,
            "Display Sleep (BL=0% + all-black framebuffer)",
        )
        time.sleep(0.3)
        panel.turn_encoder(1, 1)
        assert panel.wait_for(lambda n, led, bl, fb: bl == 70, 15.0, "Wake from Sleep (BL restored to 70%)")
        print("[e2e] PASS 7/7: Long-press Sleep (0% PWM + blackout) and Wake (70% PWM) verified!", flush=True)
        print("\nALL 7 FULL-ELF RENODE E2E CHECKS PASSED!", flush=True)
        passed = True
        return 0
    finally:
        if not passed:
            with srv_log_lock:
                if srv_logs:
                    print("\n--- Server log tail ---", file=sys.stderr)
                    for line in srv_logs[-40:]:
                        print(line, file=sys.stderr)
            with renode_log_lock:
                if renode_logs:
                    print("\n--- Renode log tail ---", file=sys.stderr)
                    for line in renode_logs[-40:]:
                        print(line, file=sys.stderr)
        relay.stop()
        if panel is not None:
            panel.close()
        for p in reversed(procs):
            if p.poll() is None:
                p.terminate()
                try:
                    p.wait(timeout=3.0)
                except subprocess.TimeoutExpired:
                    p.kill()


if __name__ == "__main__":
    raise SystemExit(main())
