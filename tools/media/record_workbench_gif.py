#!/usr/bin/env python3
"""
Record a crisp asciicast v2 session of `vmxdeck.py --menu` and render docs/workbench_demo.gif via `agg`.

Menu row offsets are computed dynamically from `vmxdeck.build_workbench_items()`, so future menu
additions or reorderings never drift the cursor onto unintended actions.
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
import struct
import subprocess
import sys
import tempfile
import termios
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
COLS = 118
ROWS = 38


def find_agg() -> str:
    env_path = os.environ.get("PATH", "")
    search = os.pathsep.join(["/opt/homebrew/bin", "/usr/local/bin", env_path])
    found = shutil.which("agg", path=search)
    if not found:
        raise FileNotFoundError(
            "`agg` not found on PATH. Install it first "
            "(macOS: `brew install agg`, Linux: `cargo install --git https://github.com/asciinema/agg`)."
        )
    return found


def inspect_menu_layout() -> tuple[dict[str, int], dict[str, bool], dict[str, bool]]:
    """Query vmxdeck.py directly for current item indices and Debug/Release enabled states."""
    if str(REPO_ROOT) not in sys.path:
        sys.path.insert(0, str(REPO_ROOT))
    import vmxdeck  # noqa: PLC0415

    statuses = vmxdeck.check_all_prereqs()
    ws_dbg = vmxdeck.inspect_workspace("host-debug", "firmware-debug", statuses)
    ws_rel = vmxdeck.inspect_workspace("host-release", "firmware-release", statuses)
    items_dbg = vmxdeck.build_workbench_items(ws_dbg)
    items_rel = vmxdeck.build_workbench_items(ws_rel)

    idx_map = {it.key: idx for idx, it in enumerate(items_dbg)}
    dbg_enabled = {it.key: it.enabled for it in items_dbg}
    rel_enabled = {it.key: it.enabled for it in items_rel}
    return idx_map, dbg_enabled, rel_enabled


def record_cast(cast_path: Path) -> None:
    idx_map, dbg_enabled, rel_enabled = inspect_menu_layout()

    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))

    env = {
        **os.environ,
        "TERM": "xterm-256color",
        "COLUMNS": str(COLS),
        "LINES": str(ROWS),
        "PYTHONUNBUFFERED": "1",
    }
    proc = subprocess.Popen(
        [sys.executable, str(REPO_ROOT / "vmxdeck.py"), "--menu"],
        cwd=REPO_ROOT,
        stdin=slave,
        stdout=slave,
        stderr=slave,
        env=env,
    )
    os.close(slave)

    events: list[tuple[float, str]] = []
    t0: float | None = None
    utf8_dec = codecs.getincrementaldecoder("utf-8")("replace")
    cur_idx = 0

    def pump(duration: float) -> None:
        nonlocal t0
        end = time.monotonic() + duration
        while time.monotonic() < end:
            rem = max(0.01, min(0.04, end - time.monotonic()))
            r, _, _ = select.select([master], [], [], rem)
            if not r:
                continue
            try:
                data = os.read(master, 16384)
            except OSError:
                break
            if not data:
                break
            now = time.monotonic()
            if t0 is None:
                t0 = now
            text = utf8_dec.decode(data, final=False)
            if text:
                events.append((now - t0, text))

    def send(seq: bytes, wait_after: float) -> None:
        os.write(master, seq)
        pump(wait_after)

    def move_to(target_key: str, step_wait: float = 0.22) -> None:
        nonlocal cur_idx
        target_idx = idx_map[target_key]
        delta = target_idx - cur_idx
        key_seq = b"\x1b[B" if delta > 0 else b"\x1b[A"
        for _ in range(abs(delta)):
            send(key_seq, step_wait)
        cur_idx = target_idx

    try:
        # 1. Start on host-debug | firmware-debug workbench
        pump(1.4)

        # Navigate down through Doxygen Docs -> Renode Emulation
        move_to("docs_build_open", 0.24)
        pump(0.7)
        move_to("emu_mock", 0.24)
        pump(0.8)

        # 2. Press Tab -> live switch to host-release | firmware-release (shows grayed-out gating + Doxygen still ready!)
        send(b"\t", 1.6)

        # If emu_mock is disabled in Release, press Enter to showcase the "Target Not Built Yet" dialog safely
        if not rel_enabled.get("emu_mock", True):
            send(b"\r", 1.3)
            send(b"\x1b", 0.7)  # Esc back to workbench

        # Toggle Tab back to host-debug | firmware-debug
        send(b"\t", 0.9)

        # Showcase Flash Hardware + Firmware Debug Console (USART1 @ 115200)
        move_to("flash_hw", 0.22)
        pump(0.6)
        if "debug_uart" in idx_map:
            move_to("debug_uart", 0.22)
            pump(0.9)

        # 3. Press 'p' -> Prerequisites & Platform Auto-Installer
        send(b"p", 1.7)
        send(b"\x1b", 0.6)

        # 4. Press 'b' -> Build CMake Presets Multi-Select Checklist
        send(b"b", 1.0)
        send(b"\x1b[B", 0.24)
        send(b"\x1b[B", 0.24)
        send(b" ", 0.55)  # toggle host-release
        send(b"\x1b[B", 0.24)
        send(b" ", 0.65)  # toggle firmware-release
        send(b"\x1b", 0.6)

        # 5. Navigate to Paired Server + Client Configurator... and open live TUI form
        move_to("paired_custom", 0.22)
        pump(0.5)
        if dbg_enabled.get("paired_custom", False):
            send(b"\r", 1.0)       # Open Paired Configurator TUI Form
            send(b"\x1b[C", 0.75)  # Toggle TCP -> Bridged Serial PTY
            send(b"\x1b[B", 0.28)
            send(b"\x1b[C", 0.75)  # Toggle Mock Mixer -> Live OS Audio
            send(b"\x1b[B", 0.28)
            send(b"\x1b[C", 0.75)  # Toggle Interactive FTXUI -> Headless Scripted CLI
            send(b"\x1b", 1.0)     # Esc back to clean workbench
    finally:
        # Stop recording BEFORE sending 'q' so GIF never flashes blank on exit
        try:
            os.write(master, b"q")
        except OSError:
            pass
        try:
            proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            proc.kill()
        os.close(master)

    header = {
        "version": 2,
        "width": COLS,
        "height": ROWS,
        "timestamp": int(time.time()),
        "env": {"TERM": "xterm-256color", "SHELL": os.environ.get("SHELL", "/bin/sh")},
    }
    with cast_path.open("w", encoding="utf-8") as f:
        f.write(json.dumps(header) + "\n")
        for ts, txt in events:
            f.write(json.dumps([round(ts, 4), "o", txt]) + "\n")

    dur = events[-1][0] if events else 0.0
    print(f"[workbench] Recorded {len(events)} frames ({dur:.2f}s) -> {cast_path}")


def render_gif(cast_path: Path, gif_path: Path, agg_bin: str) -> None:
    gif_path.parent.mkdir(parents=True, exist_ok=True)
    cmd = [
        agg_bin,
        "--theme", "github-dark",
        "--cols", str(COLS),
        "--rows", str(ROWS),
        "--font-size", "15",
        "--line-height", "1.32",
        "--bold-is-bright",
        "--fps-cap", "20",
        "--last-frame-duration", "2",
        str(cast_path),
        str(gif_path),
    ]
    subprocess.run(cmd, check=True)
    kb = gif_path.stat().st_size / 1024.0
    print(f"[workbench] Rendered {gif_path} ({kb:.1f} KB)")


def main() -> int:
    parser = argparse.ArgumentParser(description="Record docs/workbench_demo.gif from live `vmxdeck.py --menu`.")
    parser.add_argument("--output", default=str(REPO_ROOT / "docs/workbench_demo.gif"), help="Output GIF path")
    parser.add_argument("--keep-cast", default="", help="Optional path to preserve the intermediate asciicast v2 file")
    args = parser.parse_args()

    agg_bin = find_agg()
    out_gif = Path(args.output).resolve()

    if args.keep_cast:
        cast_path = Path(args.keep_cast).resolve()
        cast_path.parent.mkdir(parents=True, exist_ok=True)
        record_cast(cast_path)
        render_gif(cast_path, out_gif, agg_bin)
    else:
        with tempfile.TemporaryDirectory(prefix="vmxdeck_workbench_") as tmp:
            cast_path = Path(tmp) / "workbench.cast"
            record_cast(cast_path)
            render_gif(cast_path, out_gif, agg_bin)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
