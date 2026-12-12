#!/usr/bin/env python3
"""
One-command launcher for full-ELF STM32F411CE emulation in Renode:
  server (real OS audio or --mock-mixer) <-> USART1 TCP bridge <-> Renode (client.elf) <-> client_front_panel_sim (SDL2)

Examples:
  python3 sim/run_emulator.py --mock-mixer
  python3 sim/run_emulator.py                     # live macOS CoreAudio / Windows WASAPI mixer
  python3 sim/run_emulator.py --no-server         # attach to an already-running server on 127.0.0.1:9000
"""

import argparse
import os
import shutil
import signal
import socket
import subprocess
import sys
import threading
import time
from pathlib import Path


def find_renode() -> str:
    candidates = [
        shutil.which("renode"),
        "/opt/homebrew/bin/renode",
        "/Applications/Renode.app/Contents/MacOS/renode",
    ]
    for c in candidates:
        if c and Path(c).exists():
            return c
    raise FileNotFoundError(
        "Renode binary not found. Install Renode (e.g. /Applications/Renode.app) or add `renode` to PATH."
    )


def wait_tcp(host: str, port: int, timeout_s: float = 15.0) -> bool:
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        try:
            with socket.create_connection((host, port), timeout=0.3):
                return True
        except OSError:
            time.sleep(0.1)
    return False


class TcpBridge:
    """Bidirectional TCP relay connecting Renode's USART1 socket to the VMX Deck server socket."""

    def __init__(self, server_host: str, server_port: int, uart_host: str, uart_port: int) -> None:
        self.server_host = server_host
        self.server_port = server_port
        self.uart_host = uart_host
        self.uart_port = uart_port
        self.stop_event = threading.Event()
        self.thread = threading.Thread(target=self._run, daemon=True)

    def start(self) -> None:
        self.thread.start()

    def stop(self) -> None:
        self.stop_event.set()

    def _pipe(self, src: socket.socket, dst: socket.socket) -> None:
        try:
            while not self.stop_event.is_set():
                data = src.recv(1024)
                if not data:
                    break
                dst.sendall(data)
        except OSError:
            pass

    def _run(self) -> None:
        while not self.stop_event.is_set():
            s_uart = None
            s_srv = None
            try:
                s_uart = socket.create_connection((self.uart_host, self.uart_port), timeout=1.0)
                s_uart.settimeout(None)
                s_uart.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                s_srv = socket.create_connection((self.server_host, self.server_port), timeout=1.0)
                s_srv.settimeout(None)
                s_srv.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)

                t1 = threading.Thread(target=self._pipe, args=(s_uart, s_srv), daemon=True)
                t2 = threading.Thread(target=self._pipe, args=(s_srv, s_uart), daemon=True)
                t1.start()
                t2.start()
                while t1.is_alive() and t2.is_alive() and not self.stop_event.is_set():
                    time.sleep(0.1)
            except OSError:
                time.sleep(0.25)
            finally:
                for sock in (s_uart, s_srv):
                    if sock is not None:
                        try:
                            sock.close()
                        except OSError:
                            pass


def main() -> int:
    repo_root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description="Launch STM32F411CE full-ELF Renode emulator + SDL2 front panel")
    parser.add_argument("--elf", default=str(repo_root / "build/firmware-debug/src/client/client.elf"))
    parser.add_argument("--server", default=str(repo_root / "build/host-debug/src/server/server"))
    parser.add_argument("--panel", default=str(repo_root / "build/host-debug/src/client_front_panel_sim/client_front_panel_sim"))
    parser.add_argument("--mock-mixer", action="store_true", help="Launch server with synthetic --mock-mixer")
    parser.add_argument("--no-server", action="store_true", help="Connect to an already-running server")
    parser.add_argument("--server-port", type=int, default=9000)
    parser.add_argument("--uart-port", type=int, default=9001)
    parser.add_argument("--panel-port", type=int, default=9100)
    args = parser.parse_args()

    renode_bin = find_renode()
    procs: list[subprocess.Popen] = []
    bridge = TcpBridge("127.0.0.1", args.server_port, "127.0.0.1", args.uart_port)

    def cleanup() -> None:
        bridge.stop()
        for p in reversed(procs):
            if p.poll() is None:
                p.terminate()
                try:
                    p.wait(timeout=3.0)
                except subprocess.TimeoutExpired:
                    p.kill()

    try:
        if not args.no_server:
            srv_cmd = [
                args.server,
                "--tcp", str(args.server_port),
                "--bind", "127.0.0.1",
                "--heartbeatTimeout", "15000",
            ]
            if args.mock_mixer:
                srv_cmd.append("--mock-mixer")
            print(f"[emu] Starting server: {' '.join(srv_cmd)}")
            procs.append(subprocess.Popen(srv_cmd, cwd=repo_root))
            if not wait_tcp("127.0.0.1", args.server_port, 10.0):
                print("[emu] ERROR: server did not start listening", file=sys.stderr)
                return 1

        resc_cmd = (
            f'$elf=@{args.elf}; $uartPort={args.uart_port}; '
            f'include @sim/renode/vmxdeck_client.resc'
        )
        renode_cmd = [renode_bin, "--disable-xwt", "--console", "-e", resc_cmd]
        print(f"[emu] Starting Renode with {args.elf}")
        procs.append(
            subprocess.Popen(
                renode_cmd,
                cwd=repo_root,
                stdin=subprocess.PIPE,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
        )

        if not wait_tcp("127.0.0.1", args.panel_port, 20.0):
            print("[emu] ERROR: Renode VmxDeckFrontPanel did not open port", args.panel_port, file=sys.stderr)
            return 1

        bridge.start()
        print(f"[emu] Launching SDL2 Virtual Front Panel (127.0.0.1:{args.panel_port})")
        panel_proc = subprocess.Popen(
            [args.panel, "--host", "127.0.0.1", "--port", str(args.panel_port)],
            cwd=repo_root,
        )
        procs.append(panel_proc)
        return panel_proc.wait()
    except KeyboardInterrupt:
        return 0
    finally:
        cleanup()


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    raise SystemExit(main())
