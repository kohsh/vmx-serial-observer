#!/usr/bin/env python3
"""
Record a pixel-accurate, palette-optimized animated GIF (`docs/emulator_demo.gif`)
directly from the live STM32F411CE `client.elf` running real FreeRTOS in Renode
connected to `server --mock-mixer`.

Hardware control mapping (matching `src/client/boards/stm32f411ce_blackpill/board_config.c` and `KnobController.cpp`):
  - K1 (NAV, TIM4 + PB8):  Turn = Select / Page   |  Push = Cycle 5 Modes  |  Hold (>=700 ms) = Sleep
  - K2 (VOL, TIM3 + PB3):  Turn = Volume / Adjust |  Push = Mute / Apply
"""

from __future__ import annotations

import argparse
import hashlib
import math
import os
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
VENV_PYTHON = REPO_ROOT / "build/.media-venv" / ("Scripts/python.exe" if os.name == "nt" else "bin/python3")

try:
    from PIL import Image, ImageDraw, ImageFont
except ModuleNotFoundError:
    if VENV_PYTHON.is_file() and Path(sys.executable).resolve() != VENV_PYTHON.resolve():
        os.execv(str(VENV_PYTHON), [str(VENV_PYTHON), *sys.argv])
    print(
        "[emulator] ERROR: Pillow (`PIL`) is required to render docs/emulator_demo.gif.\n"
        "           Run via `python3 tools/media/refresh_media.py emulator` (auto-bootstraps build/.media-venv)\n"
        "           or install Pillow directly (`pip install pillow`).",
        file=sys.stderr,
    )
    raise SystemExit(1)

# Import the shared board_spec module without leaving __pycache__/ in the tree.
sys.dont_write_bytecode = True
sys.path.insert(0, str(REPO_ROOT / "tools/board"))
from board_spec import read_display_spec  # noqa: E402

# This recorder draws its enclosure (window, knobs, captions) for a 320x240
# panel; the board's spec.h must agree.
LCD_W = 320
LCD_H = 240
_BOARD_SPEC = read_display_spec(REPO_ROOT)
if (_BOARD_SPEC.width, _BOARD_SPEC.height) != (LCD_W, LCD_H):
    print(
        f"record_emulator_gif.py: the board panel is {_BOARD_SPEC.width}x{_BOARD_SPEC.height}, "
        f"but this recorder's enclosure is laid out for {LCD_W}x{LCD_H}.",
        file=sys.stderr,
    )
    raise SystemExit(1)
SCALE = 2
FRAME_BYTES = LCD_W * LCD_H * 2

WIN_W = 700
WIN_H = 682
LCD_X = (WIN_W - LCD_W * SCALE) // 2
LCD_Y = 36


def find_renode(repo: Path) -> str:
    portable = repo / ".renode-portable"
    candidates = [
        str(portable / "renode"),
        str(portable / "bin" / "renode"),
        str(portable / "bin" / "Renode.exe"),
        str(portable / "Renode.exe"),
        shutil.which("renode"),
        "/opt/homebrew/bin/renode",
        "/usr/local/bin/renode",
        "/Applications/Renode.app/Contents/MacOS/renode",
        r"C:\Program Files\Renode\bin\Renode.exe",
    ]
    for cand in candidates:
        if cand and Path(cand).is_file():
            return cand
    raise FileNotFoundError(
        "Renode not found. Install it via `python3 vmxdeck.py` (Prerequisites [p]) or add `renode` to PATH."
    )


def find_free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return int(s.getsockname()[1])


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


def rgb565_to_image(fb: bytes) -> Image.Image:
    rgb = bytearray(LCD_W * LCD_H * 3)
    for i in range(LCD_W * LCD_H):
        px = fb[i * 2] | (fb[i * 2 + 1] << 8)
        rgb[i * 3 + 0] = ((px >> 11) & 0x1F) * 255 // 31
        rgb[i * 3 + 1] = ((px >> 5) & 0x3F) * 255 // 63
        rgb[i * 3 + 2] = (px & 0x1F) * 255 // 31
    return Image.frombytes("RGB", (LCD_W, LCD_H), bytes(rgb))


def header_hash(fb: bytes) -> str:
    """Hash the top 28px mode header strip to detect deterministic mode transitions."""
    return hashlib.sha256(fb[: LCD_W * 28 * 2]).hexdigest()


def load_mono_font(size: int):
    for path in (
        "/System/Library/Fonts/Menlo.ttc",
        "/System/Library/Fonts/SFNSMono.ttf",
        "/Library/Fonts/Courier New.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
        r"C:\Windows\Fonts\consola.ttf",
        r"C:\Windows\Fonts\cour.ttf",
    ):
        if Path(path).exists():
            try:
                return ImageFont.truetype(path, size)
            except OSError:
                pass
    return ImageFont.load_default()


FONT_SM = load_mono_font(12)
FONT_MD = load_mono_font(14)
FONT_LG = load_mono_font(15)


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
        s1 = s2 = None
        deadline = time.monotonic() + 15.0
        while not self.stop_ev.is_set() and time.monotonic() < deadline:
            try:
                s1 = socket.create_connection(("127.0.0.1", self.uart_port), timeout=1.0)
                s2 = socket.create_connection(("127.0.0.1", self.srv_port), timeout=1.0)
                break
            except OSError:
                for s in (s1, s2):
                    if s:
                        try:
                            s.close()
                        except OSError:
                            pass
                s1 = s2 = None
                time.sleep(0.1)
        if not s1 or not s2:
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


class PanelRecorder:
    def __init__(self, host: str, port: int) -> None:
        self.sock = socket.create_connection((host, port), timeout=5.0)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.lock = threading.Lock()
        self.fb = bytes(FRAME_BYTES)
        self.led_on = False
        self.backlight_pct = 100
        self.frames_rx = 0
        self.stop_ev = threading.Event()
        self.rx_thread = threading.Thread(target=self._rx_loop, daemon=True)
        self.rx_thread.start()

        self.k1_angle = -math.pi / 2.0
        self.k2_angle = -math.pi / 2.0
        self.k1_pressed = False
        self.k2_pressed = False
        self.action_label = "BOOTING FREERTOS ELF"
        self.action_color = (56, 189, 248)
        self.gif_frames: list[Image.Image] = []
        self.gif_durations: list[int] = []

    def _rx_loop(self) -> None:
        try:
            while not self.stop_ev.is_set():
                hdr = recv_exact(self.sock, 8)
                if hdr[:2] != b"VF":
                    break
                led = hdr[2] != 0
                bl = hdr[3]
                data = recv_exact(self.sock, FRAME_BYTES)
                with self.lock:
                    self.led_on = led
                    self.backlight_pct = bl
                    self.fb = data
                    self.frames_rx += 1
        except OSError:
            pass

    def snapshot(self) -> tuple[int, bool, int, bytes]:
        with self.lock:
            return self.frames_rx, self.led_on, self.backlight_pct, self.fb

    def wait_for(self, predicate, timeout_s: float = 15.0) -> bool:
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            if predicate(*self.snapshot()):
                return True
            time.sleep(0.04)
        return False

    def turn_encoder(self, enc_id: int, detents: int) -> None:
        if enc_id == 1:
            self.k1_angle += detents * 0.35
        else:
            self.k2_angle += detents * 0.35
        self.sock.sendall(struct.pack("<BBbB", ord("E"), enc_id, detents, 0))

    def pulse_button(self, btn_id: int, virtual_ms: int = 80) -> None:
        """Send a deterministic virtual-time button pulse ('P') to Renode VmxDeckFrontPanel."""
        units_10ms = max(1, min(255, (virtual_ms + 9) // 10))
        self.sock.sendall(struct.pack("<BBBB", ord("P"), btn_id, units_10ms, 0))

    def _set_knob_visual(self, btn_id: int, pressed: bool) -> None:
        if btn_id == 1:
            self.k1_pressed = pressed
        else:
            self.k2_pressed = pressed

    def _draw_knob(
        self,
        draw: ImageDraw.ImageDraw,
        cx: int,
        cy: int,
        r: int,
        angle: float,
        pressed: bool,
        accent: tuple[int, int, int],
        title: str,
        subtitle: str,
    ) -> None:
        ring = (250, 204, 21) if pressed else accent
        cap = (51, 65, 85) if pressed else (22, 27, 34)
        draw.ellipse((cx - r - 5, cy - r - 5, cx + r + 5, cy + r + 5), fill=(30, 41, 59), outline=ring, width=3)
        draw.ellipse((cx - r + 4, cy - r + 4, cx + r - 4, cy + r - 4), fill=cap, outline=(71, 85, 105), width=2)

        ix0 = cx + int(round(math.cos(angle) * 10))
        iy0 = cy + int(round(math.sin(angle) * 10))
        ix1 = cx + int(round(math.cos(angle) * (r - 8)))
        iy1 = cy + int(round(math.sin(angle) * (r - 8)))
        draw.line((ix0, iy0, ix1, iy1), fill=ring, width=4)

        tb = draw.textbbox((0, 0), title, font=FONT_MD)
        draw.text((cx - (tb[2] - tb[0]) // 2, cy + r + 10), title, fill=(240, 246, 252), font=FONT_MD)
        sb = draw.textbbox((0, 0), subtitle, font=FONT_SM)
        draw.text((cx - (sb[2] - sb[0]) // 2, cy + r + 28), subtitle, fill=(139, 148, 158), font=FONT_SM)

    def render_composite(self) -> Image.Image:
        _, led_on, bl_pct, fb = self.snapshot()
        img = Image.new("RGB", (WIN_W, WIN_H), (13, 17, 23))
        draw = ImageDraw.Draw(img)

        # Top hardware bezel header
        draw.text((30, 10), "STM32F411CE + GMT020-02  (RENODE FULL-ELF · FreeRTOS V11.3.3)", fill=(139, 148, 158), font=FONT_SM)

        led_col = (56, 189, 248) if led_on else (30, 41, 59)
        draw.ellipse((492, 11, 504, 23), fill=led_col, outline=(71, 85, 105))
        draw.text((510, 10), "PC13", fill=(139, 148, 158), font=FONT_SM)
        draw.text((552, 10), f"BL:{bl_pct:3d}%", fill=(245, 158, 11), font=FONT_SM)
        draw.text((616, 10), "EMU:LIVE", fill=(52, 211, 153), font=FONT_SM)

        # LCD bezel & crisp 2x nearest-neighbor RGB565 viewport
        draw.rounded_rectangle(
            (LCD_X - 5, LCD_Y - 5, LCD_X + LCD_W * SCALE + 4, LCD_Y + LCD_H * SCALE + 4),
            radius=6,
            fill=(22, 27, 34),
            outline=(48, 54, 61),
            width=2,
        )
        lcd_img = rgb565_to_image(fb).resize((LCD_W * SCALE, LCD_H * SCALE), Image.Resampling.NEAREST)
        if bl_pct < 100:
            black = Image.new("RGB", lcd_img.size, (0, 0, 0))
            lcd_img = Image.blend(black, lcd_img, bl_pct / 100.0)
        img.paste(lcd_img, (LCD_X, LCD_Y))

        # Bottom hardware control deck (K1 = Nav/Mode/Sleep, K2 = Vol/Mute)
        self._draw_knob(draw, 130, 586, 40, self.k1_angle, self.k1_pressed, (52, 211, 153), "K1: NAV", "Turn: Select · Push: Mode")
        self._draw_knob(draw, 570, 586, 40, self.k2_angle, self.k2_pressed, (167, 139, 250), "K2: VOL", "Turn: Vol · Push: Mute")

        # Center live action pill
        pill_box = (232, 560, 468, 612)
        draw.rounded_rectangle(pill_box, radius=8, fill=(22, 27, 34), outline=self.action_color, width=2)
        draw.text((248, 568), "LIVE EMULATED INPUT", fill=(100, 116, 139), font=FONT_SM)
        ab = draw.textbbox((0, 0), self.action_label, font=FONT_LG)
        aw = ab[2] - ab[0]
        draw.text((350 - aw // 2, 586), self.action_label, fill=self.action_color, font=FONT_LG)

        return img

    def capture_for(self, duration_s: float, fps: float = 8.0) -> None:
        step = 1.0 / fps
        end = time.monotonic() + duration_s
        while time.monotonic() < end:
            t0 = time.monotonic()
            self.gif_frames.append(self.render_composite())
            self.gif_durations.append(int(round(step * 1000)))
            rem = step - (time.monotonic() - t0)
            if rem > 0:
                time.sleep(rem)

    def pulse_and_capture(
        self,
        btn_id: int,
        virtual_ms: int,
        visual_hold_s: float,
        post_s: float,
        label: str,
        color: tuple[int, int, int] = (250, 204, 21),
        wait_pred=None,
    ) -> None:
        self.action_label = label
        self.action_color = color
        self._set_knob_visual(btn_id, True)
        self.pulse_button(btn_id, virtual_ms=virtual_ms)
        self.capture_for(visual_hold_s)
        self._set_knob_visual(btn_id, False)
        if wait_pred is not None:
            self.wait_for(wait_pred, timeout_s=12.0)
        self.capture_for(post_s)

    def save_gif(self, out_path: Path) -> None:
        out_path.parent.mkdir(parents=True, exist_ok=True)
        print(f"[emulator] Quantizing {len(self.gif_frames)} frames -> {out_path}")
        # Build one shared 128-color adaptive palette across sampled frames for zero flicker & small size.
        sample_count = min(8, len(self.gif_frames))
        sample_strip = Image.new("RGB", (WIN_W, WIN_H * sample_count))
        stride = max(1, len(self.gif_frames) // sample_count)
        for idx in range(sample_count):
            frame = self.gif_frames[min(idx * stride, len(self.gif_frames) - 1)]
            sample_strip.paste(frame, (0, idx * WIN_H))
        palette_img = sample_strip.quantize(colors=128, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)

        quantized = [f.quantize(palette=palette_img, dither=Image.Dither.NONE) for f in self.gif_frames]
        quantized[0].save(
            out_path,
            save_all=True,
            append_images=quantized[1:],
            duration=self.gif_durations,
            loop=0,
            optimize=True,
        )
        print(f"[emulator] Saved {out_path} ({out_path.stat().st_size / 1024:.1f} KB)")

    def close(self) -> None:
        self.stop_ev.set()
        try:
            self.sock.close()
        except OSError:
            pass


def main() -> int:
    exe_suffix = ".exe" if os.name == "nt" else ""
    parser = argparse.ArgumentParser(description="Record docs/emulator_demo.gif from live Renode STM32F411CE client.elf.")
    parser.add_argument("--elf", default=str(REPO_ROOT / "build/firmware-debug/src/client/client.elf"), help="Path to client.elf")
    parser.add_argument("--server", default=str(REPO_ROOT / f"build/host-debug/src/server/server{exe_suffix}"), help="Path to host server binary")
    parser.add_argument("--output", default=str(REPO_ROOT / "docs/emulator_demo.gif"), help="Output GIF path")
    args = parser.parse_args()

    elf = Path(args.elf).resolve()
    server_bin = Path(args.server).resolve()
    out_gif = Path(args.output).resolve()

    if not elf.is_file():
        print(f"[emulator] ERROR: Firmware ELF not found: {elf}", file=sys.stderr)
        return 1
    if not server_bin.is_file():
        print(f"[emulator] ERROR: Host server binary not found: {server_bin}", file=sys.stderr)
        return 1

    renode_bin = find_renode(REPO_ROOT)
    srv_port = find_free_port()
    uart_port = find_free_port()
    panel_port = 9100

    procs: list[subprocess.Popen] = []
    relay = UartRelay(srv_port, uart_port)
    rec: PanelRecorder | None = None

    try:
        srv = subprocess.Popen(
            [
                str(server_bin),
                "--mock-mixer",
                "--tcp", str(srv_port),
                "--bind", "127.0.0.1",
                "--peakSamplingPeriod", "120",
                "--heartbeatTimeout", "15000",
            ],
            cwd=REPO_ROOT,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        procs.append(srv)
        if not wait_tcp("127.0.0.1", srv_port, 10.0):
            raise RuntimeError("Host server failed to bind TCP port")

        resc = f"$elf=@{elf.as_posix()}; $uartPort={uart_port}; include @sim/renode/vmxdeck_client.resc"
        renode = subprocess.Popen(
            [renode_bin, "--disable-xwt", "--console", "-e", resc],
            cwd=REPO_ROOT,
            stdin=subprocess.PIPE,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        procs.append(renode)
        if not wait_tcp("127.0.0.1", panel_port, 30.0):
            raise RuntimeError("Renode VmxDeckFrontPanel bridge failed to bind port 9100")

        rec = PanelRecorder("127.0.0.1", panel_port)
        if not rec.wait_for(
            lambda n, led, bl, fb: n >= 1 and bl == 100 and any(b != 0 for b in fb),
            timeout_s=20.0,
        ):
            raise RuntimeError("Timed out waiting for initial non-blank ST7789VW Waiting screen")
        # Give DisplayTask one tick to finish flushing all strips of the Waiting screen.
        time.sleep(0.25)
        wait_header = header_hash(rec.snapshot()[3])

        # 1. Boot / Waiting for Host (1.0s)
        rec.action_label = "BOOTED · WAITING HOST"
        rec.action_color = (245, 158, 11)
        rec.capture_for(1.0)

        # 2. Connect USART1 relay -> Synced Mixer List with live animated peaks
        relay.start()
        rec.action_label = "HANDSHAKE & SNAPSHOT"
        rec.action_color = (56, 189, 248)
        rec.wait_for(
            lambda n, led, bl, fb: led and header_hash(fb) != wait_header,
            timeout_s=15.0,
        )
        time.sleep(0.2)
        rec.capture_for(0.7)

        rec.action_label = "MODE 1: MIXER LIST"
        rec.action_color = (52, 211, 153)
        rec.capture_for(1.2)
        seen_headers = {header_hash(rec.snapshot()[3])}

        # 3. Turn K2 smoothly (+6 detents) -> Watch volume rise on Mock Speakers
        rec.action_label = "K2 TURN: VOLUME UP"
        rec.action_color = (167, 139, 250)
        for _ in range(6):
            rec.turn_encoder(2, 1)
            rec.capture_for(0.22)
        rec.capture_for(0.4)

        # 4. Push K2 -> Mute, then Unmute (PB3)
        rec.pulse_and_capture(2, 80, 0.35, 1.0, "K2 PUSH: MUTE ON", (239, 68, 68))
        rec.pulse_and_capture(2, 80, 0.35, 0.7, "K2 PUSH: UNMUTE", (52, 211, 153))

        # 5. Turn K1 down to Mock Music
        rec.action_label = "K1 TURN: SELECT APP"
        rec.action_color = (52, 211, 153)
        rec.turn_encoder(1, 1)
        rec.capture_for(0.35)
        rec.turn_encoder(1, 1)
        rec.capture_for(0.55)

        # 6. Mode 2: Focus Big VU (K1 push -> PB8)
        rec.pulse_and_capture(
            1, 80, 0.35, 1.4, "K1 PUSH: FOCUS VU", (56, 189, 248),
            wait_pred=lambda n, led, bl, fb: header_hash(fb) not in seen_headers,
        )
        seen_headers.add(header_hash(rec.snapshot()[3]))

        # 7. Mode 3: Console Fader Bank + slide fader with K2
        rec.pulse_and_capture(
            1, 80, 0.35, 0.9, "K1 PUSH: FADER BANK", (56, 189, 248),
            wait_pred=lambda n, led, bl, fb: header_hash(fb) not in seen_headers,
        )
        seen_headers.add(header_hash(rec.snapshot()[3]))

        rec.action_label = "K2 TURN: SLIDE FADER"
        rec.action_color = (167, 139, 250)
        for _ in range(5):
            rec.turn_encoder(2, -2)
            rec.capture_for(0.22)
        rec.capture_for(0.5)

        # 8. Mode 4: Settings + live TIM2_CH2 PWM Backlight dimming (100% -> 50% -> 100%)
        rec.pulse_and_capture(
            1, 80, 0.35, 0.7, "K1 PUSH: SETTINGS", (245, 158, 11),
            wait_pred=lambda n, led, bl, fb: header_hash(fb) not in seen_headers,
        )
        seen_headers.add(header_hash(rec.snapshot()[3]))

        rec.action_label = "K1: BACKLIGHT PWM"
        rec.action_color = (52, 211, 153)
        rec.turn_encoder(1, 1)
        rec.capture_for(0.3)
        rec.turn_encoder(1, 1)
        rec.capture_for(0.4)

        rec.action_label = "K2: DIM PWM -> 50%"
        rec.action_color = (245, 158, 11)
        for _ in range(5):
            rec.turn_encoder(2, -1)
            rec.capture_for(0.26)
        rec.wait_for(lambda n, led, bl, fb: bl <= 50, timeout_s=8.0)
        rec.capture_for(0.5)

        rec.action_label = "K2: RESTORE 100%"
        rec.action_color = (245, 158, 11)
        for _ in range(5):
            rec.turn_encoder(2, 1)
            rec.capture_for(0.22)
        rec.wait_for(lambda n, led, bl, fb: bl == 100, timeout_s=8.0)
        rec.capture_for(0.6)

        # 9. Mode 5: Link Diagnostics (Page 1 -> Page 2 FreeRTOS Heap/Stacks)
        rec.pulse_and_capture(
            1, 80, 0.35, 1.3, "K1 PUSH: LINK DIAG", (56, 189, 248),
            wait_pred=lambda n, led, bl, fb: header_hash(fb) not in seen_headers,
        )
        seen_headers.add(header_hash(rec.snapshot()[3]))

        rec.action_label = "K1: RTOS HEAP / STACK"
        rec.action_color = (52, 211, 153)
        rec.turn_encoder(1, 1)
        rec.capture_for(1.8)

        # 10. Hold K1 (>= 700 ms virtual time) -> Sleep (0% PWM blackout), then Wake!
        rec.pulse_and_capture(
            1, 900, 0.75, 0.85, "HOLD K1: SLEEP (0%)", (239, 68, 68),
            wait_pred=lambda n, led, bl, fb: bl == 0,
        )

        rec.action_label = "TURN K1: WAKE LCD"
        rec.action_color = (52, 211, 153)
        rec.turn_encoder(1, -1)
        rec.wait_for(lambda n, led, bl, fb: bl == 100, timeout_s=8.0)
        rec.capture_for(1.0)

        rec.save_gif(out_gif)
        return 0
    finally:
        relay.stop()
        if rec is not None:
            rec.close()
        for p in reversed(procs):
            if p.poll() is None:
                p.terminate()
                try:
                    p.wait(timeout=3.0)
                except subprocess.TimeoutExpired:
                    p.kill()


if __name__ == "__main__":
    raise SystemExit(main())
