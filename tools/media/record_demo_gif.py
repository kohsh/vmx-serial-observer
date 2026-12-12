#!/usr/bin/env python3
"""
Record a split-pane tmux demo (host server top, interactive FTXUI server_test_client bottom)
as asciicast v2 and render it directly to docs/demo.gif via `agg`.
"""

from __future__ import annotations

import argparse
import codecs
import fcntl
import json
import os
import pty
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
COLS = 118
ROWS = 42


def find_tool(name: str) -> str:
    env_path = os.environ.get("PATH", "")
    extra = ["/opt/homebrew/bin", "/usr/local/bin"]
    search = os.pathsep.join([*extra, env_path])
    found = shutil.which(name, path=search)
    if not found:
        raise FileNotFoundError(
            f"`{name}` not found on PATH. Install it first "
            f"(macOS: `brew install {name}`, Linux: package manager / cargo install agg)."
        )
    return found


def find_free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return int(s.getsockname()[1])


def record_cast(server_bin: Path, client_bin: Path, cast_path: Path, tmux_bin: str) -> None:
    port = find_free_port()
    sock_name = f"vmxdeck_demo_{os.getpid()}"
    tmux = [tmux_bin, "-L", sock_name]

    # Start both panes cleanly after attach so terminal modes are completely initialized.
    server_cmd = f"sleep 0.15 && exec '{server_bin}' --mock-mixer --tcp {port} --peakSamplingPeriod 100"
    client_cmd = f"sleep 0.55 && exec '{client_bin}' --tcp 127.0.0.1:{port} --peakSamplingPeriod 100"

    subprocess.run(
        tmux + ["-f", "/dev/null", "new-session", "-d", "-x", str(COLS), "-y", str(ROWS), "-s", "demo", "sh", "-c", server_cmd],
        check=True,
    )
    subprocess.run(tmux + ["set-option", "-g", "status", "off"], check=True)
    subprocess.run(tmux + ["set-option", "-g", "pane-border-status", "top"], check=True)
    subprocess.run(
        tmux + ["set-option", "-g", "pane-border-format", " #[bold]#{pane_title}#[default] "],
        check=True,
    )
    subprocess.run(tmux + ["set-option", "-g", "pane-border-style", "fg=colour245"], check=True)
    subprocess.run(tmux + ["set-option", "-g", "pane-active-border-style", "fg=colour81"], check=True)
    subprocess.run(tmux + ["set-option", "-g", "default-terminal", "xterm-256color"], check=True)
    subprocess.run(
        tmux + ["select-pane", "-t", "demo:0.0", "-T", f"Host Server (tcp://127.0.0.1:{port} — live client-impression logs)"],
        check=True,
    )

    subprocess.run(
        tmux + ["split-window", "-v", "-t", "demo:0.0", "-l", "31", "sh", "-c", client_cmd],
        check=True,
    )
    subprocess.run(
        tmux + ["select-pane", "-t", "demo:0.1", "-T", "server_test_client (interactive FTXUI + live serial protocol)"],
        check=True,
    )
    subprocess.run(tmux + ["select-pane", "-t", "demo:0.1"], check=True)

    master_fd, slave_fd = pty.openpty()
    fcntl.ioctl(slave_fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))

    env = os.environ.copy()
    env["TERM"] = "xterm-256color"
    env["LANG"] = "en_US.UTF-8"
    env["LC_ALL"] = "en_US.UTF-8"

    attach = subprocess.Popen(
        tmux + ["attach-session", "-t", "demo"],
        stdin=slave_fd,
        stdout=slave_fd,
        stderr=slave_fd,
        env=env,
        close_fds=True,
    )
    os.close(slave_fd)

    decoder = codecs.getincrementaldecoder("utf-8")(errors="replace")
    events: list[list[object]] = []
    t0 = time.monotonic()

    def pump(duration_s: float) -> None:
        deadline = time.monotonic() + duration_s
        while time.monotonic() < deadline:
            remaining = max(0.0, deadline - time.monotonic())
            r, _, _ = select.select([master_fd], [], [], min(0.03, remaining))
            if r:
                try:
                    data = os.read(master_fd, 16384)
                    if not data:
                        break
                    text = decoder.decode(data, final=False)
                    if text:
                        events.append([round(time.monotonic() - t0, 4), "o", text])
                except OSError:
                    break

    def send_key(key: str, wait_after: float) -> None:
        subprocess.run(tmux + ["send-keys", "-t", "demo:0.1", key], check=True)
        pump(wait_after)

    try:
        # 1. Wait for server + client startup and initial dancing peak meters
        pump(2.1)

        # 2. Select Mock Speakers * and adjust volume up/down
        send_key("Down", 0.5)
        send_key("Right", 0.45)
        send_key("Right", 0.45)
        send_key("Left", 0.55)

        # 3. Select child session (Mock Music) and toggle mute -> unmute
        send_key("Down", 0.5)
        send_key("m", 0.9)
        send_key("m", 0.8)

        # 4. Simulate MCU reboot / resync (unsolicited CLIENT_HELLO -> epoch=2)
        send_key("h", 1.3)

        # 5. Drop TCP connection -> show server disconnect & client PAUSED -> reconnect (epoch=3)
        send_key("c", 1.3)
        send_key("c", 1.6)

        # 6. Cycle peak rate via SET_PEAK_PERIOD
        send_key("t", 1.1)
    finally:
        subprocess.run(tmux + ["kill-server"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            attach.wait(timeout=3.0)
        except subprocess.TimeoutExpired:
            attach.kill()
        os.close(master_fd)

    tail = decoder.decode(b"", final=True)
    if tail:
        events.append([round(time.monotonic() - t0, 4), "o", tail])

    header = {
        "version": 2,
        "width": COLS,
        "height": ROWS,
        "timestamp": int(time.time()),
        "env": {"TERM": "xterm-256color"},
    }
    with cast_path.open("w", encoding="utf-8") as f:
        f.write(json.dumps(header) + "\n")
        for ev in events:
            f.write(json.dumps(ev) + "\n")

    dur = events[-1][0] if events else 0.0
    print(f"[demo] Recorded {len(events)} events ({dur:.2f}s) -> {cast_path}")


def render_gif(cast_path: Path, gif_path: Path, agg_bin: str) -> None:
    gif_path.parent.mkdir(parents=True, exist_ok=True)
    cmd = [
        agg_bin,
        "--theme", "dracula",
        "--font-size", "14",
        "--fps-cap", "15",
        "--idle-time-limit", "2.0",
        str(cast_path),
        str(gif_path),
    ]
    subprocess.run(cmd, check=True)
    kb = gif_path.stat().st_size / 1024.0
    print(f"[demo] Rendered {gif_path} ({kb:.1f} KB)")


def main() -> int:
    parser = argparse.ArgumentParser(description="Record docs/demo.gif (server + FTXUI server_test_client split-pane demo).")
    parser.add_argument("--host-preset", default="host-debug", help="Host CMake preset directory under build/ (default: host-debug)")
    parser.add_argument("--output", default=str(REPO_ROOT / "docs/demo.gif"), help="Output GIF path")
    parser.add_argument("--keep-cast", default="", help="Optional path to preserve the intermediate asciicast v2 file")
    args = parser.parse_args()

    server_bin = REPO_ROOT / "build" / args.host_preset / "src/server/server"
    client_bin = REPO_ROOT / "build" / args.host_preset / "src/server_test_client/server_test_client"
    for label, path in (("server", server_bin), ("server_test_client", client_bin)):
        if not path.is_file():
            print(
                f"[demo] ERROR: `{label}` not found at {path}\n"
                f"       Build it first: cmake --preset {args.host_preset} && cmake --build --preset {args.host_preset} --parallel",
                file=sys.stderr,
            )
            return 1

    tmux_bin = find_tool("tmux")
    agg_bin = find_tool("agg")
    out_gif = Path(args.output).resolve()

    if args.keep_cast:
        cast_path = Path(args.keep_cast).resolve()
        cast_path.parent.mkdir(parents=True, exist_ok=True)
        record_cast(server_bin, client_bin, cast_path, tmux_bin)
        render_gif(cast_path, out_gif, agg_bin)
    else:
        with tempfile.TemporaryDirectory(prefix="vmxdeck_demo_") as tmp:
            cast_path = Path(tmp) / "demo.cast"
            record_cast(server_bin, client_bin, cast_path, tmux_bin)
            render_gif(cast_path, out_gif, agg_bin)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
