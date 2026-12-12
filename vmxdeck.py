#!/usr/bin/env python3
"""
VMX Deck (vmxdeck.py) — All-in-One Bootstrap, Unified Build & Keyboard TUI Workbench.

Features:
  - Cross-platform prerequisite check & auto-installer (macOS, Linux, Windows)
  - Unified keyboard-driven TUI Workbench combining Build, Docs, Tests, and Launch recipes
  - Unavailable launch options clearly grayed out with exact missing build/tool badges
    (pressing Enter on a grayed-out item offers one-keystroke build-or-install on demand)
  - Independent Doxygen HTML generation & viewing (zero dependency on C/C++ builds)
  - Desktop & web mixer apps: the macOS menu bar app, the Windows tray app,
    and the phone/tablet web mixer (WebAssembly client served by `server --web`)
  - TUI multi-select checklists (presets & prereqs) and interactive keyboard forms
    (CTest filters, paired TCP/Serial PTY configurator, standalone server/client)
  - Automatic graceful fallback to plain numbered prompts when not attached to a TTY

Zero third-party Python dependencies (pure Python 3.9+ standard library).
"""

from __future__ import annotations

import argparse
import glob
import os
import platform
import re
import shutil
import signal
import socket
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import urllib.request
import webbrowser
import zipfile
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Optional

REPO_ROOT = Path(__file__).resolve().parent
RENODE_VERSION = "1.17.1"
RENODE_PORTABLE_DIR = REPO_ROOT / ".renode-portable"
OPENOCD_VERSION = "0.12.0-7"
OPENOCD_PORTABLE_DIR = REPO_ROOT / ".openocd-portable"

IS_MACOS = sys.platform == "darwin"
IS_LINUX = sys.platform.startswith("linux")
IS_WINDOWS = os.name == "nt"
ARCH = platform.machine().lower()

HOST_PRESETS = ["host-debug", "host-release", "host-asan", "host-tsan"]
FIRMWARE_PRESETS = ["firmware-debug", "firmware-release"]

# The desktop app SDK preset of this platform (none on Linux), and the
# artifacts that show the app and web builds are done.
APP_PRESET = "macos-app" if IS_MACOS else ("windows-app" if IS_WINDOWS else "")
WEB_WASM = REPO_ROOT / "build" / "web" / "src" / "web_client" / "vmxdeck_web_client.wasm"
MACOS_APP_BUNDLE = REPO_ROOT / "build" / "macos-app" / "VMX Deck.app"
WINDOWS_APP_DIR = REPO_ROOT / "build" / "windows-app" / "VmxDeckMixer"
WINDOWS_APP_EXE = WINDOWS_APP_DIR / "VmxDeckMixer.exe"


# ==============================================================================
# Terminal Styling, Raw Keyboard Input & TUI Primitives
# ==============================================================================

class Style:
    enabled: bool = True
    tui_enabled: bool = True

    RESET   = "\033[0m"
    BOLD    = "\033[1m"
    DIM     = "\033[2m"
    REVERSE = "\033[7m"
    RED     = "\033[31m"
    GREEN   = "\033[32m"
    YELLOW  = "\033[33m"
    BLUE    = "\033[34m"
    PURPLE  = "\033[35m"
    CYAN    = "\033[36m"
    GRAY    = "\033[90m"
    BG_SEL  = "\033[48;5;24m"
    BG_DIM  = "\033[48;5;236m"
    FG_WHT  = "\033[97m"

    @classmethod
    def init(cls, no_color: bool = False, plain: bool = False) -> None:
        is_tty = sys.stdin.isatty() and sys.stdout.isatty()
        cls.tui_enabled = is_tty and not plain
        if no_color or not sys.stdout.isatty() or os.environ.get("NO_COLOR"):
            cls.enabled = False
            return
        if IS_WINDOWS:
            try:
                import ctypes
                kernel32 = ctypes.windll.kernel32  # type: ignore[attr-defined]
                handle = kernel32.GetStdHandle(-11)
                mode = ctypes.c_uint32()
                if kernel32.GetConsoleMode(handle, ctypes.byref(mode)):
                    kernel32.SetConsoleMode(handle, mode.value | 0x0004)
            except Exception:
                cls.enabled = False

    @classmethod
    def wrap(cls, code: str, text: str) -> str:
        if not cls.enabled:
            return text
        return f"{code}{text}{cls.RESET}"


ANSI_RE = re.compile(r"\x1b\[[0-9;?]*[a-zA-Z]")


def visible_len(text: str) -> int:
    return len(ANSI_RE.sub("", text))


def clip_plain(text: str, max_w: int) -> str:
    if max_w <= 0:
        return ""
    if len(text) <= max_w:
        return text
    if max_w <= 1:
        return text[:max_w]
    return text[: max_w - 1] + "…"


def c_bold(t: str) -> str:   return Style.wrap(Style.BOLD, t)
def c_dim(t: str) -> str:    return Style.wrap(Style.DIM, t)
def c_gray(t: str) -> str:   return Style.wrap(Style.GRAY, t)
def c_red(t: str) -> str:    return Style.wrap(Style.RED + Style.BOLD, t)
def c_green(t: str) -> str:  return Style.wrap(Style.GREEN + Style.BOLD, t)
def c_yellow(t: str) -> str: return Style.wrap(Style.YELLOW + Style.BOLD, t)
def c_cyan(t: str) -> str:   return Style.wrap(Style.CYAN + Style.BOLD, t)
def c_purple(t: str) -> str: return Style.wrap(Style.PURPLE + Style.BOLD, t)


def term_size() -> tuple[int, int]:
    sz = shutil.get_terminal_size((100, 32))
    return max(60, sz.columns), max(18, sz.lines)


class TuiScreen:
    """Context manager for clean alternate-screen + raw-keyboard mode with guaranteed restore."""

    def __init__(self) -> None:
        self._active = False
        self._old_termios = None

    def __enter__(self) -> "TuiScreen":
        if Style.tui_enabled:
            if not IS_WINDOWS:
                import termios
                import tty
                fd = sys.stdin.fileno()
                self._old_termios = termios.tcgetattr(fd)
                tty.setraw(fd)
            sys.stdout.write("\033[?1049h\033[?25l\033[2J\033[H")
            sys.stdout.flush()
            self._active = True
        return self

    def suspend_raw(self) -> None:
        """Temporarily restore cooked terminal mode for inline line editing."""
        if not IS_WINDOWS and self._old_termios is not None:
            import termios
            termios.tcsetattr(sys.stdin.fileno(), termios.TCSADRAIN, self._old_termios)

    def resume_raw(self) -> None:
        """Re-enter raw keyboard mode after inline line editing."""
        if not IS_WINDOWS and self._old_termios is not None:
            import tty
            tty.setraw(sys.stdin.fileno())

    def clear_home(self) -> None:
        if self._active:
            sys.stdout.write("\033[H\033[2J")
            sys.stdout.flush()

    def render(self, lines: list[str]) -> None:
        if self._active:
            buf = ["\033[H"]
            for line in lines:
                buf.append(line + "\033[K\r\n")
            buf.append("\033[J")
            sys.stdout.write("".join(buf))
            sys.stdout.flush()
        else:
            print("\n".join(lines))

    def __exit__(self, *_: object) -> None:
        if self._active:
            sys.stdout.write("\033[?25h\033[?1049l")
            sys.stdout.flush()
            self._active = False
        if not IS_WINDOWS and self._old_termios is not None:
            import termios
            termios.tcsetattr(sys.stdin.fileno(), termios.TCSADRAIN, self._old_termios)
            self._old_termios = None


def _parse_escape_seq(seq: bytes) -> str:
    """Decode CSI (\x1b[...) and SS3 (\x1bO...) terminal key sequences."""
    if not seq:
        return "ESC"
    # Application cursor mode (SS3): \x1bOA..D, \x1bOH, \x1bOF
    if seq.startswith(b"O") and len(seq) >= 2:
        code = seq[1:2]
        return {b"A": "UP", b"B": "DOWN", b"C": "RIGHT", b"D": "LEFT", b"H": "HOME", b"F": "END"}.get(code, "")
    # Standard CSI: \x1b[A..D, \x1b[1;...A..D, \x1b[5~, \x1b[6~
    if seq.startswith(b"[") and len(seq) >= 2:
        last = seq[-1:]
        if last == b"A":
            return "UP"
        if last == b"B":
            return "DOWN"
        if last == b"C":
            return "RIGHT"
        if last == b"D":
            return "LEFT"
        if last == b"H":
            return "HOME"
        if last == b"F":
            return "END"
        if seq == b"[5~":
            return "PGUP"
        if seq == b"[6~":
            return "PGDN"
    return ""


def read_key(already_raw: bool = True) -> str:
    """Cross-platform single keypress reader supporting CSI and SS3 arrow sequences."""
    if IS_WINDOWS:
        import msvcrt
        ch = msvcrt.getwch()
        if ch in ("\x00", "\xe0"):
            code = msvcrt.getwch()
            return {"H": "UP", "P": "DOWN", "K": "LEFT", "M": "RIGHT", "I": "PGUP", "Q": "PGDN"}.get(code, "")
        if ch == "\x03":
            return "CTRL_C"
        if ch in ("\r", "\n"):
            return "ENTER"
        if ch == "\x1b":
            return "ESC"
        if ch == "\t":
            return "TAB"
        if ch == " ":
            return "SPACE"
        return ch

    import select
    import termios
    import tty

    fd = sys.stdin.fileno()
    old = None
    if not already_raw:
        old = termios.tcgetattr(fd)
        tty.setraw(fd)
    try:
        b = os.read(fd, 1)
        if not b:
            return "ESC"
        if b == b"\x03":
            return "CTRL_C"
        if b in (b"\r", b"\n"):
            return "ENTER"
        if b == b"\t":
            return "TAB"
        if b == b" ":
            return "SPACE"
        if b == b"\x1b":
            # Wait up to 80 ms for the start of an escape sequence (CSI '[' or SS3 'O')
            if not select.select([fd], [], [], 0.08)[0]:
                return "ESC"
            first = os.read(fd, 1)
            seq = bytearray(first)
            if first in (b"[", b"O"):
                # Read parameter/final bytes until an ASCII letter or '~' (0x40..0x7E)
                deadline = time.monotonic() + 0.08
                while len(seq) < 12:
                    rem = deadline - time.monotonic()
                    if rem <= 0 or not select.select([fd], [], [], rem)[0]:
                        break
                    nxt = os.read(fd, 1)
                    if not nxt:
                        break
                    seq.extend(nxt)
                    if 0x40 <= nxt[0] <= 0x7E:
                        break
            return _parse_escape_seq(bytes(seq))
        return b.decode("utf-8", errors="ignore")
    finally:
        if old is not None:
            termios.tcsetattr(fd, termios.TCSADRAIN, old)


def pause_after_command() -> None:
    """Wait for a single key press (or Enter in plain mode) after running a command."""
    if not sys.stdin.isatty():
        return
    if Style.tui_enabled:
        print()
        sys.stdout.write(c_cyan("  Press any key to return to the workbench..."))
        sys.stdout.flush()
        try:
            read_key(already_raw=False)
        except Exception:
            pass
        print()
    else:
        try:
            input(c_dim("\nPress Enter to return to the menu..."))
        except (EOFError, KeyboardInterrupt):
            print()


def tui_confirm(
    title: str,
    body_lines: list[str],
    yes_label: str = "Yes",
    no_label: str = "Cancel",
    default_yes: bool = True,
    auto_yes: bool = False,
) -> bool:
    if auto_yes:
        return True
    if not Style.tui_enabled:
        print(f"\n=== {title} ===")
        for line in body_lines:
            print(f"  {line}")
        hint = "Y/n" if default_yes else "y/N"
        try:
            ans = input(f"? {yes_label}? [{hint}]: ").strip().lower()
        except (EOFError, KeyboardInterrupt):
            return False
        if not ans:
            return default_yes
        return ans in ("y", "yes")

    selected_yes = default_yes
    with TuiScreen() as scr:
        while True:
            w, _ = term_size()
            box_w = min(w - 4, 76)
            yes_btn = (
                Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, f"  {yes_label}  ")
                if selected_yes
                else Style.wrap(Style.DIM, f"[ {yes_label} ]")
            )
            no_btn = (
                Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, f"  {no_label}  ")
                if not selected_yes
                else Style.wrap(Style.DIM, f"[ {no_label} ]")
            )
            lines = [
                "",
                "  " + c_cyan("=" * box_w),
                "  " + c_bold(f"  {title}"),
                "  " + c_cyan("=" * box_w),
                "",
            ]
            for bl in body_lines:
                lines.append("    " + clip_plain(bl, box_w - 4))
            lines += [
                "",
                f"    {yes_btn}      {no_btn}",
                "",
                "  " + c_dim("  ←/→ or Tab: switch  |  Enter: confirm  |  y/n  |  Esc: cancel"),
            ]
            scr.render(lines)
            k = read_key()
            if k in ("LEFT", "RIGHT", "TAB", "h", "l"):
                selected_yes = not selected_yes
            elif k in ("y", "Y"):
                return True
            elif k in ("n", "N", "ESC", "CTRL_C", "q"):
                return False
            elif k == "ENTER":
                return selected_yes


@dataclass
class CheckItem:
    key: str
    label: str
    detail: str
    checked: bool = False
    disabled: bool = False
    locked_ok: bool = False
    status_badge: str = ""


def tui_multiselect(
    title: str,
    subtitle: str,
    items: list[CheckItem],
    confirm_label: str = "Run Selected",
) -> Optional[list[str]]:
    """Interactive checkbox checklist with arrow keys, Space toggle, 'a' toggle all, Enter confirm."""
    if not Style.tui_enabled:
        print(f"\n=== {title} ===")
        print(f"  {subtitle}")
        for idx, it in enumerate(items, 1):
            mark = "✓" if it.locked_ok else ("x" if it.checked else " ")
            tag = f" {it.status_badge}" if it.status_badge else ""
            print(f"  [{idx}] [{mark}] {it.label}{tag} — {it.detail}")
        try:
            raw = input("Enter numbers to select (comma-separated), Enter for defaults, or 'c' to cancel: ").strip()
        except (EOFError, KeyboardInterrupt):
            return None
        if raw.lower() in ("c", "q"):
            return None
        if not raw:
            return [it.key for it in items if it.checked and not it.disabled and not it.locked_ok]
        chosen: list[str] = []
        for tok in raw.split(","):
            if tok.strip().isdigit():
                i = int(tok.strip()) - 1
                if 0 <= i < len(items) and not items[i].disabled and not items[i].locked_ok:
                    chosen.append(items[i].key)
        return chosen

    cur = 0
    for i, it in enumerate(items):
        if not it.disabled and not it.locked_ok:
            cur = i
            break

    with TuiScreen() as scr:
        while True:
            w, h = term_size()
            box_w = min(w - 2, 108)
            selected_count = sum(1 for it in items if it.checked and not it.disabled and not it.locked_ok)
            lines = [
                " " + c_cyan("=" * box_w),
                "  " + c_bold(title),
                "  " + c_dim(clip_plain(subtitle, box_w - 2)),
                " " + c_cyan("=" * box_w),
                "",
            ]
            label_col_w = min(44, max((len(it.label) for it in items), default=24) + 2)
            badge_col_w = min(15, max((len(it.status_badge) for it in items), default=8) + 1)

            for idx, it in enumerate(items):
                is_cur = idx == cur
                if it.locked_ok:
                    box = " ✓ "
                elif it.disabled:
                    box = " - "
                else:
                    box = "[x]" if it.checked else "[ ]"

                lbl_pad = clip_plain(it.label, label_col_w).ljust(label_col_w)
                bdg_pad = it.status_badge.ljust(badge_col_w)
                prefix_plain = f"  {box} {bdg_pad} {lbl_pad} "
                max_detail = max(12, box_w - len(prefix_plain) - 1)
                det = clip_plain(it.detail, max_detail)
                plain_row = f"{prefix_plain}{det}"
                padded = plain_row + " " * max(0, box_w - len(plain_row))

                if is_cur:
                    if it.disabled:
                        row = Style.wrap(Style.BG_DIM + Style.GRAY, padded)
                    else:
                        row = Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, padded)
                elif it.locked_ok:
                    row = f"  {c_green(box)} {c_green(bdg_pad)} {lbl_pad} {c_dim(det)}"
                elif it.disabled:
                    row = c_gray(plain_row)
                else:
                    box_col = c_green(box) if it.checked else c_dim(box)
                    if "MISS" in it.status_badge:
                        bdg_col = c_red(bdg_pad)
                    elif "OPT" in it.status_badge:
                        bdg_col = c_yellow(bdg_pad)
                    elif "built" in it.status_badge and "not" not in it.status_badge:
                        bdg_col = c_green(bdg_pad)
                    else:
                        bdg_col = c_dim(bdg_pad)
                    row = f"  {box_col} {bdg_col} {c_bold(lbl_pad)} {c_dim(det)}"
                lines.append(" " + row)

            lines += [
                "",
                " " + c_cyan("-" * box_w),
                f"  Selected: {c_green(str(selected_count))}  "
                + c_dim(f"↑/↓ (k↑ j↓): move | Space: toggle | a: all | Enter: {confirm_label} | Esc: back"),
            ]
            scr.render(lines[:h])

            k = read_key()
            if k in ("UP", "k"):
                cur = (cur - 1) % len(items)
            elif k in ("DOWN", "j"):
                cur = (cur + 1) % len(items)
            elif k == "SPACE":
                if not items[cur].disabled and not items[cur].locked_ok:
                    items[cur].checked = not items[cur].checked
            elif k in ("a", "A"):
                toggleable = [it for it in items if not it.disabled and not it.locked_ok]
                if toggleable:
                    all_on = all(it.checked for it in toggleable)
                    for it in toggleable:
                        it.checked = not all_on
            elif k == "ENTER":
                return [it.key for it in items if it.checked and not it.disabled and not it.locked_ok]
            elif k in ("ESC", "q", "CTRL_C"):
                return None


@dataclass
class FormField:
    key: str
    label: str
    value: str
    choices: list[str] = field(default_factory=list)  # non-empty => cycle with Left/Right/Space; empty => text edit
    help_text: str = ""


def tui_form(
    title: str,
    subtitle: str,
    fields: list[FormField],
    submit_label: str = "Launch",
) -> Optional[dict[str, str]]:
    """Interactive keyboard form with toggleable choice pills, inline text edit, and Launch button."""
    if not Style.tui_enabled:
        print(f"\n=== {title} ===")
        result: dict[str, str] = {}
        for f in fields:
            hint = f" ({'/'.join(f.choices)})" if f.choices else ""
            try:
                ans = input(f"? {f.label}{hint} [{f.value}]: ").strip()
            except (EOFError, KeyboardInterrupt):
                return None
            result[f.key] = ans if ans else f.value
        return result

    cur = 0
    submit_idx = len(fields)

    with TuiScreen() as scr:
        while True:
            w, h = term_size()
            box_w = min(w - 2, 92)
            lines = [
                " " + c_cyan("=" * box_w),
                "  " + c_bold(title),
                "  " + c_dim(clip_plain(subtitle, box_w - 2)),
                " " + c_cyan("=" * box_w),
                "",
            ]
            for idx, f in enumerate(fields):
                is_cur = idx == cur
                if f.choices:
                    val_disp = f"< {f.value} >"
                else:
                    val_disp = f"[ {f.value or '(empty)'} ]  (Enter to edit)"
                plain_row = f"  {f.label:<30} {val_disp}"
                padded = plain_row + " " * max(0, box_w - len(plain_row))
                if is_cur:
                    lines.append(" " + Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, padded))
                else:
                    lines.append(f"   {f.label:<30} {c_cyan(val_disp) if f.choices else c_bold(val_disp)}")

            lines.append("")
            submit_txt = f"  ▶ {submit_label}  "
            if cur == submit_idx:
                lines.append("   " + Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, submit_txt))
            else:
                lines.append("   " + c_green(f"[ ▶ {submit_label} ]"))

            active_help = fields[cur].help_text if cur < len(fields) else f"Press Enter to {submit_label.lower()} with the settings above."
            lines += [
                "",
                " " + c_cyan("-" * box_w),
                "  " + c_dim(clip_plain(active_help, box_w - 2)),
                "  " + c_dim("↑/↓ (k↑ j↓): field  |  ←/→/Space: toggle option  |  Enter: edit / launch  |  Esc: back"),
            ]
            scr.render(lines[:h])

            k = read_key()
            if k in ("UP", "k"):
                cur = (cur - 1) % (len(fields) + 1)
            elif k in ("DOWN", "j", "TAB"):
                cur = (cur + 1) % (len(fields) + 1)
            elif k in ("LEFT", "RIGHT", "SPACE", "h", "l") and cur < len(fields) and fields[cur].choices:
                ch = fields[cur].choices
                pos = ch.index(fields[cur].value) if fields[cur].value in ch else 0
                delta = -1 if k in ("LEFT", "h") else 1
                fields[cur].value = ch[(pos + delta) % len(ch)]
            elif k == "ENTER":
                if cur == submit_idx:
                    return {f.key: f.value for f in fields}
                f = fields[cur]
                if f.choices:
                    pos = f.choices.index(f.value) if f.value in f.choices else 0
                    f.value = f.choices[(pos + 1) % len(f.choices)]
                else:
                    # Temporarily restore cooked mode + visible cursor for clean native line editing
                    scr.suspend_raw()
                    sys.stdout.write("\033[?25h\r\n")
                    sys.stdout.flush()
                    try:
                        new_val = input(f"  Edit {f.label} [{f.value}] (type '-' to clear): ").strip()
                        if new_val == "-":
                            f.value = ""
                        elif new_val:
                            f.value = new_val
                    except (EOFError, KeyboardInterrupt):
                        pass
                    sys.stdout.write("\033[?25l")
                    sys.stdout.flush()
                    scr.resume_raw()
            elif k in ("ESC", "q", "CTRL_C"):
                return None


# ==============================================================================
# Environment & Prerequisite Discovery
# ==============================================================================

@dataclass
class PrereqStatus:
    key: str
    name: str
    category: str  # "core", "firmware", "emulation", "optional"
    found: bool
    path: str = ""
    version: str = ""
    note: str = ""


def cmd_version(cmd: list[str], env: Optional[dict[str, str]] = None) -> str:
    try:
        res = subprocess.run(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=5,
            env=env,
        )
        for line in res.stdout.splitlines():
            line = line.strip()
            if line:
                return line[:72]
    except Exception:
        pass
    return ""


def find_brew_prefix() -> Optional[str]:
    if not IS_MACOS:
        return None
    for candidate in ("/opt/homebrew", "/usr/local"):
        if (Path(candidate) / "bin" / "brew").exists():
            return candidate
    brew = shutil.which("brew")
    if brew:
        try:
            return subprocess.check_output([brew, "--prefix"], text=True, timeout=5).strip()
        except Exception:
            pass
    return None


def find_arm_toolchain() -> tuple[Optional[str], Optional[str]]:
    gcc = shutil.which("arm-none-eabi-gcc")
    if gcc:
        p = Path(gcc).resolve()
        root = str(p.parent.parent) if p.parent.name == "bin" else None
        return str(p), root

    search_globs: list[str] = []
    if IS_MACOS:
        search_globs += [
            "/Applications/ArmGNUToolchain/*/arm-none-eabi/bin/arm-none-eabi-gcc",
            "/opt/homebrew/bin/arm-none-eabi-gcc",
            "/usr/local/bin/arm-none-eabi-gcc",
        ]
    elif IS_WINDOWS:
        search_globs += [
            r"C:\Program Files (x86)\Arm GNU Toolchain *\*\bin\arm-none-eabi-gcc.exe",
            r"C:\Program Files\Arm GNU Toolchain *\*\bin\arm-none-eabi-gcc.exe",
            r"C:\Program Files (x86)\Arm GNU Toolchain *\bin\arm-none-eabi-gcc.exe",
            r"C:\Program Files\Arm GNU Toolchain *\bin\arm-none-eabi-gcc.exe",
            r"C:\Program Files (x86)\GNU Arm Embedded Toolchain\*\bin\arm-none-eabi-gcc.exe",
        ]
    else:
        search_globs += [
            "/usr/bin/arm-none-eabi-gcc",
            "/opt/arm-gnu-toolchain*/bin/arm-none-eabi-gcc",
        ]

    for pattern in search_globs:
        matches = sorted(glob.glob(pattern), reverse=True)
        if matches:
            p = Path(matches[0])
            root = str(p.parent.parent) if p.parent.name == "bin" else None
            return str(p), root

    # Also check toolchains already fetched by CMake FetchContent under build/.
    exe_name = "arm-none-eabi-gcc.exe" if IS_WINDOWS else "arm-none-eabi-gcc"
    for fetched in sorted(
        glob.glob(str(REPO_ROOT / "build" / "firmware-*" / "_deps" / "arm_gnu_toolchain-src" / "bin" / exe_name)),
        reverse=True,
    ):
        p = Path(fetched)
        return str(p), str(p.parent.parent)
    return None, None


def find_renode() -> Optional[str]:
    candidates: list[Optional[str]] = [
        shutil.which("renode"),
        str(RENODE_PORTABLE_DIR / ("Renode.exe" if IS_WINDOWS else "renode")),
        str(RENODE_PORTABLE_DIR / "bin" / "Renode.exe") if IS_WINDOWS else None,
    ]
    if IS_MACOS:
        candidates += [
            "/opt/homebrew/bin/renode",
            "/usr/local/bin/renode",
            "/Applications/Renode.app/Contents/MacOS/renode",
        ]
    elif IS_WINDOWS:
        candidates += [r"C:\Program Files\Renode\bin\Renode.exe"]
    for c in candidates:
        if c and Path(c).is_file():
            return c
    return None


def find_llvm_tool(tool_name: str, search_path: Optional[str] = None) -> Optional[str]:
    """Locate a modern LLVM tool (clang-format / clang-tidy), preferring Homebrew LLVM on macOS."""
    exe = f"{tool_name}.exe" if IS_WINDOWS else tool_name
    if IS_MACOS:
        for cand in (
            f"/opt/homebrew/opt/llvm/bin/{exe}",
            f"/usr/local/opt/llvm/bin/{exe}",
            f"/opt/homebrew/bin/{exe}",
            f"/usr/local/bin/{exe}",
        ):
            if Path(cand).is_file():
                return cand
    p = shutil.which(tool_name, path=search_path)
    if p:
        return p
    if IS_WINDOWS:
        local = os.environ.get("LOCALAPPDATA", "")
        prog_data = os.environ.get("ProgramData", "")
        candidates = [
            rf"C:\Program Files\LLVM\bin\{exe}",
            rf"C:\Program Files (x86)\LLVM\bin\{exe}",
        ]
        if local:
            candidates.append(str(Path(local) / "Programs/LLVM/bin" / exe))
        if prog_data:
            candidates.append(str(Path(prog_data) / "chocolatey/bin" / exe))
        for cand in candidates:
            if Path(cand).is_file():
                return cand
    return None


def find_doxygen(search_path: Optional[str] = None) -> Optional[str]:
    p = shutil.which("doxygen", path=search_path)
    if p:
        return p
    if IS_MACOS:
        for cand in ("/opt/homebrew/bin/doxygen", "/usr/local/bin/doxygen"):
            if Path(cand).is_file():
                return cand
    elif IS_WINDOWS:
        local = os.environ.get("LOCALAPPDATA", "")
        prog_data = os.environ.get("ProgramData", "")
        candidates = [
            r"C:\Program Files\doxygen\bin\doxygen.exe",
            r"C:\Program Files (x86)\doxygen\bin\doxygen.exe",
        ]
        if local:
            candidates.append(str(Path(local) / "Programs/doxygen/bin/doxygen.exe"))
        if prog_data:
            candidates.append(str(Path(prog_data) / "chocolatey/bin/doxygen.exe"))
        for cand in candidates:
            if Path(cand).is_file():
                return cand
    return None


def find_graphviz_dot(search_path: Optional[str] = None) -> Optional[str]:
    p = shutil.which("dot", path=search_path)
    if p:
        return p
    if IS_MACOS:
        for cand in ("/opt/homebrew/bin/dot", "/usr/local/bin/dot"):
            if Path(cand).is_file():
                return cand
    elif IS_WINDOWS:
        local = os.environ.get("LOCALAPPDATA", "")
        prog_data = os.environ.get("ProgramData", "")
        candidates = [
            r"C:\Program Files\Graphviz\bin\dot.exe",
            r"C:\Program Files (x86)\Graphviz\bin\dot.exe",
        ]
        if local:
            candidates.append(str(Path(local) / "Programs/Graphviz/bin/dot.exe"))
        if prog_data:
            candidates.append(str(Path(prog_data) / "chocolatey/bin/dot.exe"))
        for cand in candidates:
            if Path(cand).is_file():
                return cand
        for pattern in (
            r"C:\Program Files\Graphviz*\bin\dot.exe",
            r"C:\Program Files (x86)\Graphviz*\bin\dot.exe",
        ):
            matches = sorted(glob.glob(pattern), reverse=True)
            if matches:
                return matches[0]
    return None


def get_windows_registry_path() -> list[str]:
    """Read Machine + User PATH entries from the Windows Registry (picks up freshly installed tools)."""
    if not IS_WINDOWS:
        return []
    import winreg
    dirs: list[str] = []
    seen: set[str] = set()
    reg_locations = (
        (winreg.HKEY_LOCAL_MACHINE, r"SYSTEM\CurrentControlSet\Control\Session Manager\Environment"),
        (winreg.HKEY_CURRENT_USER, r"Environment"),
    )
    for hive, subkey in reg_locations:
        try:
            with winreg.OpenKey(hive, subkey) as key:
                val, _ = winreg.QueryValueEx(key, "Path")
                for raw in str(val).split(os.pathsep):
                    expanded = os.path.expandvars(raw.strip())
                    if expanded and expanded.lower() not in seen and Path(expanded).is_dir():
                        seen.add(expanded.lower())
                        dirs.append(expanded)
        except OSError:
            pass
    return dirs


def find_flash_tools(search_path: Optional[str] = None) -> dict[str, str]:
    """Discover installed STM32 flashing backends (OpenOCD, probe-rs, pyocd, dfu-util)."""
    env_path = search_path if search_path is not None else os.environ.get("PATH", "")
    if IS_MACOS:
        prefix = find_brew_prefix()
        if prefix:
            env_path = f"{prefix}/bin{os.pathsep}{env_path}"
    elif IS_WINDOWS:
        extra: list[str] = [
            str(OPENOCD_PORTABLE_DIR / "bin"),
            r"C:\Program Files\OpenOCD\bin",
            r"C:\Program Files (x86)\OpenOCD\bin",
        ]
        local = os.environ.get("LOCALAPPDATA")
        if local:
            extra.append(str(Path(local) / "Microsoft/WinGet/Links"))
        env_path = os.pathsep.join([*[d for d in extra if Path(d).is_dir()], env_path])
    found: dict[str, str] = {}
    for tool in ("openocd", "probe-rs", "pyocd", "dfu-util"):
        p = shutil.which(tool, path=env_path)
        if p:
            found[tool] = p
    return found


def find_arm_objcopy() -> Optional[str]:
    objcopy = shutil.which("arm-none-eabi-objcopy")
    if objcopy:
        return objcopy
    arm_gcc, _ = find_arm_toolchain()
    if arm_gcc:
        cand = Path(arm_gcc).parent / ("arm-none-eabi-objcopy.exe" if IS_WINDOWS else "arm-none-eabi-objcopy")
        if cand.is_file():
            return str(cand)
    return None


def find_cxx_compiler() -> tuple[Optional[str], str]:
    for cand in ("clang++", "g++", "c++", "cl"):
        p = shutil.which(cand)
        if p:
            ver = cmd_version([p, "--version"]) if cand != "cl" else "MSVC cl.exe"
            return p, ver
    if IS_WINDOWS:
        vswhere = Path(r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe")
        if vswhere.exists():
            try:
                out = subprocess.check_output(
                    [str(vswhere), "-latest", "-property", "displayName"], text=True, timeout=5
                ).strip()
                if out:
                    return str(vswhere), out
            except Exception:
                pass
    return None, ""


def find_emscripten(search_path: Optional[str] = None) -> Optional[str]:
    """Locate emcc: on PATH (Homebrew, distro packages) or in an emsdk install ($EMSDK)."""
    emcc = shutil.which("emcc", path=search_path)
    if emcc:
        return emcc
    emsdk = os.environ.get("EMSDK")
    if emsdk:
        cand = Path(emsdk) / "upstream" / "emscripten" / ("emcc.bat" if IS_WINDOWS else "emcc")
        if cand.is_file():
            return str(cand)
    return None


def detect_linux_pkg_manager() -> Optional[str]:
    if not IS_LINUX:
        return None
    for mgr in ("apt-get", "dnf", "pacman"):
        if shutil.which(mgr):
            return mgr
    return None


def check_all_prereqs() -> list[PrereqStatus]:
    results: list[PrereqStatus] = []
    search_path = build_child_env().get("PATH", "")

    git_p = shutil.which("git", path=search_path)
    results.append(PrereqStatus(
        "git", "Git", "core", bool(git_p),
        path=git_p or "", version=cmd_version([git_p, "--version"]) if git_p else "",
    ))

    cmake_p = shutil.which("cmake", path=search_path)
    cmake_ver = cmd_version([cmake_p, "--version"]) if cmake_p else ""
    cmake_ok = bool(cmake_p)
    cmake_note = ""
    if cmake_ver:
        m = re.search(r"(\d+)\.(\d+)", cmake_ver)
        if m and (int(m.group(1)), int(m.group(2))) < (3, 21):
            cmake_ok = False
            cmake_note = "Need CMake >= 3.21"
    results.append(PrereqStatus(
        "cmake", "CMake (>= 3.21)", "core", cmake_ok,
        path=cmake_p or "", version=cmake_ver, note=cmake_note,
    ))

    cxx_p, cxx_ver = find_cxx_compiler()
    results.append(PrereqStatus(
        "cxx", "C++20 Compiler", "core", bool(cxx_p),
        path=cxx_p or "", version=cxx_ver,
    ))

    arm_gcc, arm_root = find_arm_toolchain()
    results.append(PrereqStatus(
        "arm_gcc", "Arm GNU Toolchain (arm-none-eabi-gcc)", "optional", bool(arm_gcc),
        path=arm_gcc or "",
        version=cmd_version([arm_gcc, "--version"]) if arm_gcc else "",
        note=(
            f"STM32_TOOLCHAIN_PATH={arm_root}"
            if (arm_root and not shutil.which("arm-none-eabi-gcc"))
            else ("" if arm_gcc else "Auto-fetched by CMake FetchContent if not installed")
        ),
    ))

    renode_p = find_renode()
    results.append(PrereqStatus(
        "renode", f"Renode (v{RENODE_VERSION} STM32 emulator)", "emulation", bool(renode_p),
        path=renode_p or "",
        version=cmd_version([renode_p, "--version"]) if renode_p else "",
    ))

    dox_p = find_doxygen(search_path)
    dot_p = find_graphviz_dot(search_path)
    results.append(PrereqStatus(
        "docs", "Doxygen + Graphviz (HTML docs)", "optional", bool(dox_p and dot_p),
        path=dox_p or "",
        version=(f"doxygen {cmd_version([dox_p, '--version'])}" if dox_p else "missing doxygen")
                + (", graphviz OK" if dot_p else ", missing dot"),
    ))

    flash_tools = find_flash_tools(search_path)
    results.append(PrereqStatus(
        "flash", "SWD Flasher (OpenOCD for WeAct Mini Debugger)", "optional", bool(flash_tools),
        path=next(iter(flash_tools.values()), ""),
        version=", ".join(sorted(flash_tools.keys())) if flash_tools else "",
        note="" if flash_tools else "Optional (install openocd/probe-rs/pyocd/dfu-util to flash hardware)",
    ))

    cf_p = find_llvm_tool("clang-format", search_path)
    ct_p = find_llvm_tool("clang-tidy", search_path)
    results.append(PrereqStatus(
        "llvm", "LLVM Code Quality (clang-format + clang-tidy)", "optional", bool(cf_p and ct_p),
        path=ct_p or cf_p or "",
        version=(cmd_version([cf_p, "--version"]) if cf_p else "missing clang-format")
                + (", clang-tidy OK" if ct_p else ", missing clang-tidy"),
        note="" if (cf_p and ct_p) else "Optional (install LLVM for `vmxdeck.py --run format` / `--run lint`)",
    ))

    emcc_p = find_emscripten(search_path)
    node_p = shutil.which("node", path=search_path)
    results.append(PrereqStatus(
        "web", "Emscripten + Node (web mixer .wasm)", "optional", bool(emcc_p and node_p),
        path=emcc_p or node_p or "",
        version=(cmd_version([emcc_p, "--version"]) if emcc_p else "missing emcc")
                + (f", node {cmd_version([node_p, '--version'])}" if node_p else ", missing node"),
        note="" if (emcc_p and node_p) else "Optional (the `web` preset, `--run web-test` and `--run web-mixer`)",
    ))

    if IS_MACOS:
        swift_p = shutil.which("swift", path=search_path)
        results.append(PrereqStatus(
            "swift", "Swift 6 (macOS menu bar app)", "optional", bool(swift_p),
            path=swift_p or "",
            version=cmd_version([swift_p, "--version"]) if swift_p else "",
            note="" if swift_p else "Optional (comes with the Xcode Command Line Tools; `--run macos-app`)",
        ))

    if IS_WINDOWS:
        dotnet_p = shutil.which("dotnet", path=search_path)
        sdks = cmd_version([dotnet_p, "--list-sdks"]) if dotnet_p else ""
        has_net10 = bool(re.search(r"^1[0-9]\.", sdks, re.MULTILINE))
        results.append(PrereqStatus(
            "dotnet", ".NET 10 SDK (Windows tray app)", "optional", has_net10,
            path=dotnet_p or "",
            version=cmd_version([dotnet_p, "--version"]) if dotnet_p else "",
            note="" if has_net10 else "Optional (`--run windows-app`; the bridge also needs VS's C++/CLI component)",
        ))
    return results


def print_prereq_table(statuses: list[PrereqStatus]) -> None:
    print()
    print(f"  {'STATUS':<8} {'PREREQUISITE':<40} {'DETAILS'}")
    print(f"  {'-'*6:<8} {'-'*38:<40} {'-'*36}")
    for s in statuses:
        if s.found:
            badge = c_green("[OK]  ")
        elif s.category == "optional":
            badge = c_yellow("[OPT] ")
        else:
            badge = c_red("[MISS]")
        detail = s.version or s.path or s.note or "not installed"
        if s.found and s.note:
            detail = f"{detail} ({s.note})"
        print(f"  {badge}   {s.name:<40} {c_dim(detail)}")


def build_child_env() -> dict[str, str]:
    env = os.environ.copy()
    extra_paths: list[str] = []
    if RENODE_PORTABLE_DIR.exists():
        extra_paths.append(str(RENODE_PORTABLE_DIR))
        if (RENODE_PORTABLE_DIR / "bin").exists():
            extra_paths.append(str(RENODE_PORTABLE_DIR / "bin"))
    if IS_MACOS:
        prefix = find_brew_prefix()
        if prefix:
            extra_paths.append(str(Path(prefix) / "bin"))
    if IS_WINDOWS:
        openocd_bin = OPENOCD_PORTABLE_DIR / "bin"
        if openocd_bin.is_dir():
            extra_paths.append(str(openocd_bin))
        local = os.environ.get("LOCALAPPDATA")
        if local:
            wg_links = Path(local) / "Microsoft/WinGet/Links"
            if wg_links.is_dir():
                extra_paths.append(str(wg_links))
        for reg_dir in get_windows_registry_path():
            extra_paths.append(reg_dir)
    arm_gcc, _ = find_arm_toolchain()
    if arm_gcc:
        extra_paths.append(str(Path(arm_gcc).parent))
    dox_p = find_doxygen()
    if dox_p:
        extra_paths.append(str(Path(dox_p).parent))
    dot_p = find_graphviz_dot()
    if dot_p:
        extra_paths.append(str(Path(dot_p).parent))
    for llvm_tool in ("clang-tidy", "clang-format"):
        lt_p = find_llvm_tool(llvm_tool)
        if lt_p:
            extra_paths.append(str(Path(lt_p).parent))
    if extra_paths:
        sep = os.pathsep
        existing = env.get("PATH", "")
        existing_lower = {p.lower() for p in existing.split(sep) if p}
        deduped: list[str] = []
        for p in extra_paths:
            if p and p.lower() not in existing_lower:
                existing_lower.add(p.lower())
                deduped.append(p)
        if deduped:
            env["PATH"] = sep.join(deduped) + (sep + existing if existing else "")
    return env


def run_cmd_live(cmd: list[str], cwd: Path = REPO_ROOT, env: Optional[dict[str, str]] = None) -> int:
    print(c_dim(f"  $ {' '.join(cmd)}"))
    return subprocess.run(cmd, cwd=cwd, env=env).returncode


# ==============================================================================
# Platform Prerequisite Installer
# ==============================================================================

def download_file(url: str, dst: Path, label: str) -> None:
    print(f"  Downloading {c_bold(label)}...")
    print(f"  {c_dim(url)}")

    def reporthook(blocks: int, block_size: int, total_size: int) -> None:
        if total_size > 0:
            done = min(blocks * block_size, total_size)
            pct = int(done * 100 / total_size)
            sys.stdout.write(f"\r  Progress: {pct:3d}% ({done / (1024*1024):.1f} / {total_size / (1024*1024):.1f} MB)")
            sys.stdout.flush()

    urllib.request.urlretrieve(url, dst, reporthook=reporthook)
    print()


def install_renode_portable() -> bool:
    if IS_LINUX:
        asset = (
            f"renode-{RENODE_VERSION}.linux-arm64-portable.tar.gz"
            if ARCH in ("aarch64", "arm64")
            else f"renode-{RENODE_VERSION}.linux-portable.tar.gz"
        )
        url = f"https://github.com/renode/renode/releases/download/v{RENODE_VERSION}/{asset}"
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / asset
            download_file(url, archive, asset)
            if RENODE_PORTABLE_DIR.exists():
                shutil.rmtree(RENODE_PORTABLE_DIR)
            RENODE_PORTABLE_DIR.mkdir(parents=True, exist_ok=True)
            print(f"  Extracting into {RENODE_PORTABLE_DIR}...")
            with tarfile.open(archive, "r:gz") as tf:
                for m in tf.getmembers():
                    parts = Path(m.name).parts
                    if len(parts) <= 1:
                        continue
                    m.name = str(Path(*parts[1:]))
                    tf.extract(m, RENODE_PORTABLE_DIR)
        renode_bin = RENODE_PORTABLE_DIR / "renode"
        if renode_bin.exists():
            renode_bin.chmod(renode_bin.stat().st_mode | 0o111)
            print(c_green(f"  Installed portable Renode to {renode_bin}"))
            return True
        return False

    if IS_WINDOWS:
        asset = f"renode-{RENODE_VERSION}.windows-portable.zip"
        url = f"https://github.com/renode/renode/releases/download/v{RENODE_VERSION}/{asset}"
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / asset
            download_file(url, archive, asset)
            if RENODE_PORTABLE_DIR.exists():
                shutil.rmtree(RENODE_PORTABLE_DIR)
            RENODE_PORTABLE_DIR.mkdir(parents=True, exist_ok=True)
            print(f"  Extracting into {RENODE_PORTABLE_DIR}...")
            with zipfile.ZipFile(archive, "r") as zf:
                zf.extractall(RENODE_PORTABLE_DIR)
            children = list(RENODE_PORTABLE_DIR.iterdir())
            if len(children) == 1 and children[0].is_dir():
                nested = children[0]
                for item in nested.iterdir():
                    shutil.move(str(item), str(RENODE_PORTABLE_DIR / item.name))
                nested.rmdir()
        print(c_green(f"  Installed portable Renode to {RENODE_PORTABLE_DIR}"))
        return True

    if IS_MACOS:
        if ARCH in ("arm64", "aarch64"):
            asset = f"renode-{RENODE_VERSION}.osx-arm64-portable.dmg"
            url = f"https://github.com/renode/renode/releases/download/v{RENODE_VERSION}/{asset}"
            with tempfile.TemporaryDirectory() as tmp:
                dmg = Path(tmp) / asset
                mount_pt = Path(tmp) / "mnt"
                mount_pt.mkdir()
                download_file(url, dmg, asset)
                print("  Mounting DMG and copying Renode.app to /Applications...")
                subprocess.run(["hdiutil", "attach", str(dmg), "-mountpoint", str(mount_pt), "-nobrowse", "-quiet"], check=True)
                try:
                    src_app = mount_pt / "Renode.app"
                    dst_app = Path("/Applications/Renode.app")
                    if src_app.exists():
                        if dst_app.exists():
                            shutil.rmtree(dst_app)
                        shutil.copytree(src_app, dst_app, symlinks=True)
                        print(c_green("  Installed /Applications/Renode.app"))
                        return True
                finally:
                    subprocess.run(["hdiutil", "detach", str(mount_pt), "-quiet"], check=False)
        brew = shutil.which("brew")
        if brew:
            subprocess.run([brew, "install", "--cask", "renode"], check=False)
            return find_renode() is not None
    return False


def install_openocd_portable_windows() -> bool:
    """Download and extract xPack OpenOCD into .openocd-portable/ on Windows."""
    if not IS_WINDOWS:
        return False
    asset = f"xpack-openocd-{OPENOCD_VERSION}-win32-x64.zip"
    url = f"https://github.com/xpack-dev-tools/openocd-xpack/releases/download/v{OPENOCD_VERSION}/{asset}"
    with tempfile.TemporaryDirectory() as tmp:
        archive = Path(tmp) / asset
        try:
            download_file(url, archive, asset)
        except Exception as exc:
            print(c_red(f"  Failed to download {asset}: {exc}"))
            return False
        if OPENOCD_PORTABLE_DIR.exists():
            shutil.rmtree(OPENOCD_PORTABLE_DIR)
        OPENOCD_PORTABLE_DIR.mkdir(parents=True, exist_ok=True)
        print(f"  Extracting into {OPENOCD_PORTABLE_DIR}...")
        with zipfile.ZipFile(archive, "r") as zf:
            zf.extractall(OPENOCD_PORTABLE_DIR)
        children = list(OPENOCD_PORTABLE_DIR.iterdir())
        if len(children) == 1 and children[0].is_dir():
            nested = children[0]
            for item in nested.iterdir():
                shutil.move(str(item), str(OPENOCD_PORTABLE_DIR / item.name))
            nested.rmdir()
    exe = OPENOCD_PORTABLE_DIR / "bin/openocd.exe"
    if exe.is_file():
        print(c_green(f"  Installed portable OpenOCD {OPENOCD_VERSION} to {exe}"))
        return True
    print(c_red(f"  Extracted {asset}, but bin/openocd.exe was not found under {OPENOCD_PORTABLE_DIR}"))
    return False


def install_prereq_keys(keys: set[str]) -> None:
    if not keys:
        return
    print(c_bold(f"\nInstalling prerequisites for {platform.system()} ({ARCH}): {', '.join(sorted(keys))}"))

    if IS_MACOS:
        if "cxx" in keys or "swift" in keys:
            print(c_yellow("  Triggering Xcode Command Line Tools installer..."))
            run_cmd_live(["xcode-select", "--install"])
        brew = shutil.which("brew")
        if not brew:
            print(c_yellow("  Homebrew not found. Installing Homebrew..."))
            run_cmd_live(["/bin/bash", "-c", "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"])
            prefix = find_brew_prefix()
            brew = str(Path(prefix) / "bin" / "brew") if prefix else shutil.which("brew")
        if brew:
            formulae: list[str] = []
            casks: list[str] = []
            if "git" in keys:     formulae.append("git")
            if "cmake" in keys:   formulae.append("cmake")
            if "docs" in keys:    formulae += ["doxygen", "graphviz"]
            if "flash" in keys:   formulae.append("open-ocd")
            if "llvm" in keys:    formulae.append("llvm")
            if "web" in keys:     formulae += ["emscripten", "node"]
            if "arm_gcc" in keys: casks.append("gcc-arm-embedded")
            if formulae:
                run_cmd_live([brew, "install", *formulae])
            if casks:
                rc = run_cmd_live([brew, "install", "--cask", *casks])
                if rc != 0 and "arm_gcc" in keys:
                    run_cmd_live([brew, "install", "arm-none-eabi-gcc"])
        if "renode" in keys:
            install_renode_portable()

    elif IS_LINUX:
        mgr = detect_linux_pkg_manager()
        pkgs: list[str] = []
        if mgr == "apt-get":
            if "git" in keys:     pkgs.append("git")
            if "cmake" in keys:   pkgs.append("cmake")
            if "cxx" in keys:     pkgs.append("build-essential")
            if "arm_gcc" in keys: pkgs += ["gcc-arm-none-eabi", "libnewlib-arm-none-eabi"]
            if "docs" in keys:    pkgs += ["doxygen", "graphviz"]
            if "flash" in keys:   pkgs.append("openocd")
            if "llvm" in keys:    pkgs += ["clang-format", "clang-tidy"]
            if "web" in keys:     pkgs.append("nodejs")
            if pkgs:
                run_cmd_live(["sudo", "apt-get", "update"])
                run_cmd_live(["sudo", "apt-get", "install", "-y", *pkgs])
        elif mgr == "dnf":
            if "git" in keys:     pkgs.append("git")
            if "cmake" in keys:   pkgs.append("cmake")
            if "cxx" in keys:     pkgs += ["gcc-c++", "make"]
            if "arm_gcc" in keys: pkgs += ["arm-none-eabi-gcc-cs", "arm-none-eabi-newlib"]
            if "docs" in keys:    pkgs += ["doxygen", "graphviz"]
            if "flash" in keys:   pkgs.append("openocd")
            if "llvm" in keys:    pkgs.append("clang-tools-extra")
            if pkgs:
                run_cmd_live(["sudo", "dnf", "install", "-y", *pkgs])
        elif mgr == "pacman":
            if "git" in keys:     pkgs.append("git")
            if "cmake" in keys:   pkgs.append("cmake")
            if "cxx" in keys:     pkgs.append("base-devel")
            if "arm_gcc" in keys: pkgs += ["arm-none-eabi-gcc", "arm-none-eabi-newlib"]
            if "docs" in keys:    pkgs += ["doxygen", "graphviz"]
            if "flash" in keys:   pkgs.append("openocd")
            if "llvm" in keys:    pkgs.append("clang")
            if pkgs:
                run_cmd_live(["sudo", "pacman", "-S", "--needed", "--noconfirm", *pkgs])
        else:
            print(c_yellow("  Unrecognized Linux package manager; install system packages manually."))
        if "web" in keys:
            print(c_yellow("  Emscripten: install emsdk (https://emscripten.org/docs/getting_started/downloads.html),"))
            print(c_yellow("  then `./emsdk install 7.0.5 && ./emsdk activate 7.0.5` and export EMSDK (CI uses 7.0.5)."))
        if "renode" in keys:
            install_renode_portable()

    elif IS_WINDOWS:
        winget = shutil.which("winget")
        choco = shutil.which("choco")
        if winget:
            wg_map = {
                "git": "Git.Git",
                "cmake": "Kitware.CMake",
                "arm_gcc": "Arm.GnuArmEmbeddedToolchain",
                "cxx": "Microsoft.VisualStudio.2022.BuildTools",
                "llvm": "LLVM.LLVM",
                "dotnet": "Microsoft.DotNet.SDK.10",
                "web": "OpenJS.NodeJS.LTS",
            }
            for k, pkg_id in wg_map.items():
                if k in keys:
                    run_cmd_live([winget, "install", "--id", pkg_id, "-e", "--accept-source-agreements", "--accept-package-agreements"])
            if "docs" in keys:
                if not find_doxygen():
                    run_cmd_live([winget, "install", "--id", "DimitriVanHeesch.Doxygen", "-e", "--accept-source-agreements", "--accept-package-agreements"])
                if not find_graphviz_dot():
                    run_cmd_live([winget, "install", "--id", "Graphviz.Graphviz", "-e", "--accept-source-agreements", "--accept-package-agreements"])
            if "flash" in keys:
                if not install_openocd_portable_windows():
                    rc = run_cmd_live([sys.executable, "-m", "pip", "install", "--user", "pyocd"])
                    if rc != 0:
                        print(c_yellow("  Tip (Windows SWD Flasher): install OpenOCD via `choco install openocd` or `pip install pyocd` or `cargo install probe-rs-tools`."))
        elif choco:
            choco_map = {"git": "git", "cmake": "cmake", "arm_gcc": "gcc-arm-embedded", "flash": "openocd", "llvm": "llvm"}
            for k, pkg in choco_map.items():
                if k in keys:
                    run_cmd_live([choco, "install", "-y", pkg])
            if "docs" in keys:
                if not find_doxygen():
                    run_cmd_live([choco, "install", "-y", "doxygen.install"])
                if not find_graphviz_dot():
                    run_cmd_live([choco, "install", "-y", "graphviz"])
        else:
            print(c_yellow("  Neither winget nor choco found; install CMake / Arm GNU Toolchain manually."))
            if "flash" in keys:
                install_openocd_portable_windows()
        if "web" in keys:
            print(c_yellow("  Emscripten: install emsdk (https://emscripten.org/docs/getting_started/downloads.html),"))
            print(c_yellow("  then `emsdk install 7.0.5`, `emsdk activate 7.0.5` and set EMSDK (CI uses 7.0.5)."))
        if "renode" in keys:
            install_renode_portable()


def interactive_prereq_manager(statuses: list[PrereqStatus], auto_yes: bool = False) -> list[PrereqStatus]:
    if auto_yes:
        missing = {s.key for s in statuses if not s.found and s.category != "optional"}
        if missing:
            install_prereq_keys(missing)
            return check_all_prereqs()
        return statuses

    items: list[CheckItem] = []
    for s in statuses:
        badge = "[OK]" if s.found else ("[OPT]" if s.category == "optional" else "[MISS]")
        det = s.version or s.path or s.note or "not installed"
        items.append(CheckItem(
            key=s.key,
            label=s.name,
            detail=det,
            checked=(not s.found and s.category != "optional"),
            disabled=False,
            locked_ok=s.found,
            status_badge=badge,
        ))

    selected = tui_multiselect(
        "Prerequisites & Platform Auto-Installer",
        f"Platform: {platform.system()} ({ARCH}) — ✓ [OK] tools are already installed. Toggle [MISS]/[OPT] items with Space.",
        items,
        confirm_label="Install Selected",
    )
    if selected:
        install_prereq_keys(set(selected))
        pause_after_command()
        return check_all_prereqs()
    return statuses


# ==============================================================================
# CMake Build Engine & Live Artifact State
# ==============================================================================

def find_built_binary(preset: str, rel_dir: str, name: str) -> Optional[Path]:
    base = REPO_ROOT / "build" / preset / rel_dir
    exe_names = [f"{name}.exe", name] if IS_WINDOWS else [name]
    for d in (base, base / "Debug", base / "Release", base / "RelWithDebInfo"):
        for en in exe_names:
            cand = d / en
            if cand.is_file():
                return cand
    return None


@dataclass
class WorkspaceState:
    host_preset: str
    fw_preset: str
    prereqs: dict[str, PrereqStatus]
    server_bin: Optional[Path]
    test_client_bin: Optional[Path]
    unit_tests_bin: Optional[Path]
    front_panel_bin: Optional[Path]
    client_elf: Optional[Path]
    ctest_ready: bool
    docs_html: Optional[Path]

    @property
    def has_cmake(self) -> bool:    return self.prereqs["cmake"].found
    @property
    def has_cxx(self) -> bool:      return self.prereqs["cxx"].found
    @property
    def has_arm(self) -> bool:      return self.prereqs["arm_gcc"].found
    @property
    def has_renode(self) -> bool:   return self.prereqs["renode"].found
    @property
    def has_docs_tools(self) -> bool: return self.prereqs["docs"].found
    @property
    def has_flash_tool(self) -> bool: return self.prereqs["flash"].found
    @property
    def has_llvm_tools(self) -> bool: return self.prereqs["llvm"].found
    @property
    def has_web_tools(self) -> bool: return self._found("web")
    @property
    def has_swift(self) -> bool:    return self._found("swift")
    @property
    def has_dotnet(self) -> bool:   return self._found("dotnet")
    @property
    def web_wasm_built(self) -> bool: return WEB_WASM.is_file()

    def _found(self, key: str) -> bool:
        status = self.prereqs.get(key)
        return bool(status and status.found)


def inspect_workspace(host_preset: str, fw_preset: str, statuses: list[PrereqStatus]) -> WorkspaceState:
    pmap = {s.key: s for s in statuses}
    docs_idx = REPO_ROOT / "build/docs/html/index.html"
    unit_bin = find_built_binary(host_preset, "tests", "vmxdeck_unit_tests")
    ctest_file = REPO_ROOT / "build" / host_preset / "CTestTestfile.cmake"
    return WorkspaceState(
        host_preset=host_preset,
        fw_preset=fw_preset,
        prereqs=pmap,
        server_bin=find_built_binary(host_preset, "src/server", "server"),
        test_client_bin=find_built_binary(host_preset, "src/server_test_client", "server_test_client"),
        unit_tests_bin=unit_bin,
        front_panel_bin=find_built_binary(host_preset, "src/client_front_panel_sim", "client_front_panel_sim"),
        client_elf=find_built_binary(fw_preset, "src/client", "client.elf"),
        ctest_ready=bool(unit_bin and ctest_file.is_file()),
        docs_html=docs_idx if docs_idx.is_file() else None,
    )


def configure_and_build_preset(preset: str) -> bool:
    print(f"\n{c_cyan('--- Building CMake Preset: ' + preset + ' ---')}")
    env = build_child_env()
    cfg_cmd = ["cmake", "--preset", preset]

    if preset.startswith("host-") and IS_MACOS:
        prefix = find_brew_prefix()
        if prefix:
            cfg_cmd.append(f"-DCMAKE_PREFIX_PATH={prefix}")

    if run_cmd_live(cfg_cmd, env=env) != 0:
        print(c_red(f"  Configure failed for {preset}"))
        return False

    if run_cmd_live(["cmake", "--build", "--preset", preset, "--parallel"], env=env) != 0:
        print(c_red(f"  Build failed for {preset}"))
        return False

    print(c_green(f"  Successfully built {preset}!"))
    return True


def resolve_build_bundle(bundle: str) -> list[str]:
    if bundle == "standard":
        return ["host-debug", "firmware-debug"]
    if bundle == "all":
        return ["host-debug", "host-release", "firmware-debug", "firmware-release"]
    if bundle == "everything":
        presets = ["host-debug", "host-release", "firmware-debug", "firmware-release"]
        if not IS_WINDOWS:
            presets += ["host-asan", "host-tsan"]
        return presets
    if bundle == "host":
        return ["host-debug"]
    if bundle == "firmware":
        return ["firmware-debug"]
    if bundle == "apps":
        return ["web"] + ([APP_PRESET] if APP_PRESET else [])
    return [p.strip() for p in bundle.split(",") if p.strip()]


def interactive_build_checklist(ws: WorkspaceState) -> bool:
    preset_meta = [
        ("host-debug",       "Host Debug (server, server_test_client, vmxdeck_unit_tests, SDL2 GUI)",     bool(find_built_binary("host-debug", "src/server", "server")),       ws.has_cmake and ws.has_cxx),
        ("firmware-debug",   "STM32F411CE Debug ELF (FreeRTOS + vmxdeck_client_core -> client.elf)",      bool(find_built_binary("firmware-debug", "src/client", "client.elf")), ws.has_cmake),
        ("host-release",     "Host Release (-O3 optimized server, test client, unit tests)",          bool(find_built_binary("host-release", "src/server", "server")),     ws.has_cmake and ws.has_cxx),
        ("firmware-release", "STM32F411CE Release ELF (-Os size-optimized client.elf)",               bool(find_built_binary("firmware-release", "src/client", "client.elf")), ws.has_cmake),
    ]
    if not IS_WINDOWS:
        preset_meta += [
            ("host-asan", "Host ASan + UBSan (memory & undefined-behavior sanitizer build)", bool(find_built_binary("host-asan", "tests", "vmxdeck_unit_tests")), ws.has_cmake and ws.has_cxx),
            ("host-tsan", "Host TSan (thread/data-race sanitizer build)",                    bool(find_built_binary("host-tsan", "tests", "vmxdeck_unit_tests")), ws.has_cmake and ws.has_cxx),
        ]
    preset_meta.append(
        ("web", "Web client .wasm + wasm unit tests (Emscripten; host presets also build the .wasm they embed)", ws.web_wasm_built, ws.has_cmake and ws.has_web_tools),
    )
    if IS_MACOS:
        preset_meta.append(
            ("macos-app", "macOS menu bar app (app SDK, SwiftPM, signed VMX Deck.app)", MACOS_APP_BUNDLE.is_dir(), ws.has_cmake and ws.has_cxx and ws.has_swift),
        )
    if IS_WINDOWS:
        preset_meta.append(
            ("windows-app", "Windows tray app (VmxDeckBridge.dll, dotnet publish of VMX Deck)", WINDOWS_APP_EXE.is_file(), ws.has_cmake and ws.has_cxx and ws.has_dotnet),
        )

    items: list[CheckItem] = []
    for preset, desc, built, can_build in preset_meta:
        badge = "[built]" if built else ("[no toolchain]" if not can_build else "[not built]")
        default_chk = (preset in (ws.host_preset, ws.fw_preset)) and can_build
        items.append(CheckItem(
            key=preset,
            label=preset,
            detail=desc,
            checked=default_chk,
            disabled=not can_build,
            status_badge=badge,
        ))

    selected = tui_multiselect(
        "Build CMake Presets",
        "Toggle presets with Space, press Enter to configure & compile selected presets.",
        items,
        confirm_label="Build Selected",
    )
    if not selected:
        return False

    all_ok = True
    for p in selected:
        if not configure_and_build_preset(p):
            all_ok = False
    pause_after_command()
    return all_ok


# ==============================================================================
# Runtime Helpers (TCP, Serial Port Discovery, Pure-Python POSIX PTY Bridge)
# ==============================================================================

def find_free_tcp_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return int(s.getsockname()[1])


def wait_tcp(host: str, port: int, timeout_s: float = 10.0) -> bool:
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        try:
            with socket.create_connection((host, port), timeout=0.25):
                return True
        except OSError:
            time.sleep(0.08)
    return False


def list_serial_ports() -> list[str]:
    if IS_MACOS:
        return sorted(glob.glob("/dev/cu.usb*") + glob.glob("/dev/cu.SLAB*") + glob.glob("/dev/cu.wch*"))
    if IS_LINUX:
        return sorted(glob.glob("/dev/ttyUSB*") + glob.glob("/dev/ttyACM*"))
    if IS_WINDOWS:
        return [f"COM{i}" for i in range(1, 13)]
    return []


class PosixPtyBridge:
    """Pure-Python bidirectional POSIX PTY pair (no external `socat` required)."""

    def __init__(self) -> None:
        if IS_WINDOWS:
            raise RuntimeError("POSIX PTY bridge is only supported on macOS and Linux.")
        import pty
        import termios
        import tty

        self.master_a, self.slave_a = pty.openpty()
        self.master_b, self.slave_b = pty.openpty()
        for fd in (self.slave_a, self.slave_b):
            tty.setraw(fd, termios.TCSANOW)
        self.path_a = os.ttyname(self.slave_a)
        self.path_b = os.ttyname(self.slave_b)
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._pump, daemon=True)

    def start(self) -> None:
        self._thread.start()

    def _pump(self) -> None:
        import select
        while not self._stop.is_set():
            try:
                r, _, _ = select.select([self.master_a, self.master_b], [], [], 0.05)
            except OSError:
                break
            for fd in r:
                try:
                    data = os.read(fd, 4096)
                except OSError:
                    continue
                if not data:
                    continue
                dst = self.master_b if fd == self.master_a else self.master_a
                try:
                    os.write(dst, data)
                except OSError:
                    pass

    def close(self) -> None:
        self._stop.set()
        if self._thread.is_alive():
            self._thread.join(timeout=1.0)
        for fd in (self.master_a, self.slave_a, self.master_b, self.slave_b):
            try:
                os.close(fd)
            except OSError:
                pass


# ==============================================================================
# Recipes
# ==============================================================================

def recipe_renode_gui(host_preset: str, fw_preset: str, mode: str, server_port: str = "9000") -> int:
    elf = find_built_binary(fw_preset, "src/client", "client.elf")
    panel = find_built_binary(host_preset, "src/client_front_panel_sim", "client_front_panel_sim")
    if not elf or not panel:
        print(c_red("  Missing client.elf or client_front_panel_sim."))
        return 1

    cmd = [sys.executable, str(REPO_ROOT / "sim/run_emulator.py"), "--elf", str(elf), "--panel", str(panel)]
    if mode == "attach":
        cmd += ["--no-server", "--server-port", server_port]
    else:
        srv = find_built_binary(host_preset, "src/server", "server")
        if not srv:
            print(c_red("  Missing server binary."))
            return 1
        cmd += ["--server", str(srv)]
        if mode == "mock":
            cmd.append("--mock-mixer")

    print(c_cyan("\n  Controls inside Virtual Front-Panel Window:"))
    print("    K1 (Nav/Mute)  : W/S or Up/Down or Hover+Wheel/Drag  |  M / Space / Click = Mute")
    print("    K2 (Vol/Mode)  : A/D or Left/Right or Hover+Wheel    |  Tab / Enter / Click = Mode")
    print("    Sleep / Wake   : Hold K2 (>=700ms) or Right-Click K2 or press L")
    print("    Screenshot     : F12 (saves 320x240 RGB565 BMP)      |  Q / Esc = Quit\n")
    return run_cmd_live(cmd, env=build_child_env())


def recipe_renode_e2e(host_preset: str, fw_preset: str, capture_dir: str = "") -> int:
    elf = find_built_binary(fw_preset, "src/client", "client.elf")
    srv = find_built_binary(host_preset, "src/server", "server")
    if not elf or not srv:
        print(c_red("  Missing client.elf or server binary."))
        return 1
    cmd = [sys.executable, str(REPO_ROOT / "sim/renode/run_e2e.py"), "--elf", str(elf), "--server", str(srv)]
    if capture_dir:
        cmd += ["--capture-dir", capture_dir]
    return run_cmd_live(cmd, env=build_child_env())


def recipe_paired_tcp(host_preset: str, mock_mixer: bool, headless: bool = False) -> int:
    srv = find_built_binary(host_preset, "src/server", "server")
    cli = find_built_binary(host_preset, "src/server_test_client", "server_test_client")
    if not srv or not cli:
        print(c_red("  Missing server or server_test_client binary."))
        return 1

    port = find_free_tcp_port()
    srv_log_path = Path(tempfile.gettempdir()) / f"vmxdeck_server_{port}.log"
    srv_cmd = [str(srv), "--tcp", str(port), "--bind", "127.0.0.1"]
    if mock_mixer:
        srv_cmd.append("--mock-mixer")

    mixer_lbl = "Synthetic --mock-mixer" if mock_mixer else "Live OS Audio Mixer"
    print(f"\n  Starting paired {c_bold('server')} ({mixer_lbl}) on 127.0.0.1:{port}")
    print(f"  Server log file: {c_dim(str(srv_log_path))}")

    with open(srv_log_path, "w", encoding="utf-8") as log_f:
        srv_proc = subprocess.Popen(srv_cmd, cwd=REPO_ROOT, stdout=log_f, stderr=subprocess.STDOUT)
        try:
            if not wait_tcp("127.0.0.1", port, 8.0):
                print(c_red("  ERROR: server failed to listen! Log output:"))
                log_f.flush()
                print(srv_log_path.read_text(encoding="utf-8", errors="replace"))
                return 1

            cli_cmd = [str(cli), "--tcp", f"127.0.0.1:{port}"]
            if headless:
                cli_cmd.append("--headless")
                print(c_cyan("  Headless commands: list | stats | snapshot | ping | set-dev-vol <h> <0..1> | set-dev-mute <h> <0|1> | quit"))
            else:
                print(c_cyan("  Launching interactive FTXUI server_test_client (press 'q' or Esc to exit)..."))
            return subprocess.run(cli_cmd, cwd=REPO_ROOT).returncode
        finally:
            if srv_proc.poll() is None:
                srv_proc.terminate()
                try:
                    srv_proc.wait(timeout=3.0)
                except subprocess.TimeoutExpired:
                    srv_proc.kill()
            print(c_dim(f"  Paired server stopped. Full log saved at {srv_log_path}"))


def recipe_paired_serial_pty(host_preset: str, mock_mixer: bool, headless: bool = False, baud: int = 115200) -> int:
    if IS_WINDOWS:
        print(c_yellow("  POSIX PTY serial pairing is supported on macOS/Linux. On Windows, use com0com with Standalone mode."))
        return 1
    srv = find_built_binary(host_preset, "src/server", "server")
    cli = find_built_binary(host_preset, "src/server_test_client", "server_test_client")
    if not srv or not cli:
        print(c_red("  Missing server or server_test_client binary."))
        return 1

    bridge = PosixPtyBridge()
    bridge.start()
    srv_log_path = Path(tempfile.gettempdir()) / f"vmxdeck_server_pty_{os.getpid()}.log"
    srv_cmd = [str(srv), "--serial", bridge.path_a, "--baud", str(baud)]
    if mock_mixer:
        srv_cmd.append("--mock-mixer")

    print(f"\n  Created pure-Python POSIX PTY bridge: {c_bold(bridge.path_a)} <-> {c_bold(bridge.path_b)} @ {baud} baud")
    print(f"  Server log file: {c_dim(str(srv_log_path))}")

    with open(srv_log_path, "w", encoding="utf-8") as log_f:
        srv_proc = subprocess.Popen(srv_cmd, cwd=REPO_ROOT, stdout=log_f, stderr=subprocess.STDOUT)
        try:
            time.sleep(0.35)
            cli_cmd = [str(cli), "--serial", bridge.path_b, "--baud", str(baud)]
            if headless:
                cli_cmd.append("--headless")
                print(c_cyan("  Headless commands: list | stats | snapshot | ping | quit"))
            else:
                print(c_cyan("  Launching interactive FTXUI server_test_client over virtual serial link..."))
            return subprocess.run(cli_cmd, cwd=REPO_ROOT).returncode
        finally:
            if srv_proc.poll() is None:
                srv_proc.terminate()
                try:
                    srv_proc.wait(timeout=3.0)
                except subprocess.TimeoutExpired:
                    srv_proc.kill()
            bridge.close()
            print(c_dim(f"  PTY bridge & server closed. Full log saved at {srv_log_path}"))


def recipe_ctest(preset: str, label: str = "") -> int:
    cmd = ["ctest", "--preset", preset, "--output-on-failure"]
    if label in ("unit", "integration"):
        cmd += ["-L", label]
    return run_cmd_live(cmd, env=build_child_env())


def recipe_web_test() -> int:
    """Build the web preset (Emscripten) and run the wasm unit tests under Node."""
    if not configure_and_build_preset("web"):
        return 1
    return run_cmd_live(["ctest", "--preset", "web"], env=build_child_env())


def recipe_web_mixer(host_preset: str, mock_mixer: bool = True, port: str = "8080", bind: str = "0.0.0.0") -> int:
    """Serve the web mixer page from `server --web`, building the host (and with it the .wasm) first."""
    # A host build compiles the web client's .wasm itself when Emscripten is
    # found (VMXDECK_BUILD_WEB_CLIENT, src/web_assets/CMakeLists.txt).
    if not find_emscripten():
        print(c_yellow("  Emscripten not found: the page will say how to add the .wasm (Prerequisites [p])."))
    if not configure_and_build_preset(host_preset):
        return 1
    srv = find_built_binary(host_preset, "src/server", "server")
    if not srv:
        print(c_red(f"  server not found in build/{host_preset}."))
        return 1
    cmd = [str(srv), "--web", port, "--web-bind", bind]
    if mock_mixer:
        cmd.append("--mock-mixer")
    print(c_cyan(f"\n  Web mixer on port {port} ({'this host only' if bind.startswith('127.') else 'the local network'}):"))
    print(f"    http://127.0.0.1:{port}/")
    if not bind.startswith("127."):
        for addr in local_ipv4_addresses():
            print(f"    http://{addr}:{port}/")
    print(c_dim("  Ctrl-C to stop."))
    try:
        return run_cmd_live(cmd)
    except KeyboardInterrupt:
        return 0


def local_ipv4_addresses() -> list[str]:
    """This host's non-loopback IPv4 addresses (for the URLs a phone opens)."""
    addrs: set[str] = set()
    try:
        for info in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            addrs.add(str(info[4][0]))
    except OSError:
        pass
    try:
        # The address of the default route, without sending anything.
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.connect(("192.0.2.1", 9))
            addrs.add(sock.getsockname()[0])
    except OSError:
        pass
    return sorted(a for a in addrs if not a.startswith("127."))


def recipe_macos_app(open_app: bool = False) -> int:
    """Build build/macos-app/VMX Deck.app through the macos-app preset (and open it)."""
    if sys.platform != "darwin":
        print(c_red("  The macOS app builds only on macOS."))
        return 1
    if not configure_and_build_preset("macos-app"):
        return 1
    if open_app:
        return run_cmd_live(["open", str(MACOS_APP_BUNDLE)])
    return 0


def windows_app_check() -> bool:
    if not IS_WINDOWS:
        print(c_red("  The Windows app builds only on Windows (CI builds it: ci-windows-app.yml)."))
        return False
    if not shutil.which("dotnet"):
        print(c_red("  `dotnet` not found: install the .NET 10 SDK (Prerequisites [p])."))
        return False
    return True


def recipe_windows_app(open_app: bool = False, mock_mixer: bool = False) -> int:
    """Build the windows-app preset (VmxDeckBridge.dll, then VMX Deck into build/windows-app/VmxDeckMixer), and optionally run it."""
    if not windows_app_check():
        return 1
    if not open_app or not WINDOWS_APP_EXE.is_file():
        if not configure_and_build_preset("windows-app"):
            return 1
        print(c_green(f"  Built {WINDOWS_APP_EXE}"))
    if open_app:
        args = [str(WINDOWS_APP_EXE)] + (["--mock"] if mock_mixer else [])
        subprocess.Popen(args, cwd=WINDOWS_APP_DIR)
        print(c_green("  VMX Deck started: look for its icon in the notification area."))
    return 0


def recipe_windows_test() -> int:
    """Build the windows-app preset, then run its tests with CTest (C# suites and snapshot smoke tests)."""
    if not windows_app_check():
        return 1
    if not configure_and_build_preset("windows-app"):
        return 1
    return run_cmd_live(["ctest", "--preset", "windows-app"], env=build_child_env())


def recipe_macos_test() -> int:
    """Build the macos-app preset, then run its tests (the Swift suites) with CTest."""
    if sys.platform != "darwin":
        print(c_red("  The macOS app builds only on macOS."))
        return 1
    if not configure_and_build_preset("macos-app"):
        return 1
    return run_cmd_live(["ctest", "--preset", "macos-app"], env=build_child_env())


def recipe_flash_firmware(
    fw_preset: str,
    probe: str = "weact-openocd",
    speed_khz: str = "1000",
    verify_mode: str = "verify-reset",
) -> int:
    """Flash STM32F411CE client.elf onto physical Black Pill hardware."""
    elf = find_built_binary(fw_preset, "src/client", "client.elf")
    if not elf:
        print(c_red(f"  Firmware ELF not found for preset `{fw_preset}`. Build `{fw_preset}` first."))
        return 1

    env = build_child_env()
    tools = find_flash_tools(env.get("PATH"))

    print(c_cyan("\n  STM32F411CE Black Pill Two-Cable Development & Flashing Guide:"))
    if probe in ("auto-openocd", "weact-openocd", "probe-rs", "pyocd"):
        print("    Cable 1 (Prod)  : Black Pill USB-C -> Host (5V power + production VMX Deck CDC link)")
        print("    Cable 2 (Debug) : WeAct Mini Debugger -> SWDIO(PA13), SWCLK(PA14), GND(GND)")
        print("                      *** LEAVE 3V3 UNPLUGGED when Black Pill USB-C is connected! ***")
        print("    Debug Console   : Debugger TX -> PA10 (USART1_RX), RX -> PA9 (USART1_TX) @ 115200 8N1")
        print("                      (USART1 is debug-log only; view via `python3 vmxdeck.py --run debug-uart`)")
    elif probe == "stlink-openocd":
        print("    Probe  : ST-Link V2/V3 SWD")
        print("    SWD    : SWDIO -> PA13  |  SWCLK -> PA14  |  GND -> GND  (leave 3V3 unplugged if USB-C powered)")
    elif probe == "dfu-util":
        print("    Mode   : STM32 Built-in USB-C DFU Bootloader")
        print("    Steps  : Hold BOOT0 -> Tap NRST -> Release BOOT0 (board enumerates as STM32 BOOTLOADER)")
    print(f"    Image  : {elf} ({elf.stat().st_size / 1024.0:.1f} KB)\n")

    if probe in ("auto-openocd", "weact-openocd", "stlink-openocd"):
        openocd = tools.get("openocd")
        if not openocd and IS_WINDOWS:
            print(c_yellow("  `openocd` not found; installing portable xPack OpenOCD for Windows..."))
            if install_openocd_portable_windows():
                env = build_child_env()
                tools = find_flash_tools(env.get("PATH"))
                openocd = tools.get("openocd")
        if not openocd:
            if probe == "auto-openocd" and tools.get("probe-rs"):
                print(c_yellow("  `openocd` not found; falling back to `probe-rs`."))
                return recipe_flash_firmware(fw_preset, probe="probe-rs", speed_khz=speed_khz, verify_mode=verify_mode)
            print(c_red("  `openocd` not found. Install via Prerequisites [p] (macOS: `brew install open-ocd`, Linux: `sudo apt install openocd`)."))
            return 1

        # Resolve ST-Link (swd / hla_swd) vs CMSIS-DAP (swd)
        # Note: OpenOCD 0.12+ dev (e.g. xPack 0.12.0-7) uses `swd` (dapdirect) for interface/stlink.cfg,
        # while older OpenOCD 0.12 builds require `hla_swd`. Probe both cleanly.
        resolved = probe
        resolved_transport: Optional[str] = None
        if probe == "auto-openocd":
            resolved = "weact-openocd"
            resolved_transport = "swd"
            for cand, cfg, tr, label in (
                ("stlink-openocd", "interface/stlink.cfg", "swd", "ST-Link V2/V2-1/V3 (swd)"),
                ("stlink-openocd", "interface/stlink.cfg", "hla_swd", "ST-Link V2/V2-1/V3 (hla_swd)"),
                ("weact-openocd", "interface/cmsis-dap.cfg", "swd", "CMSIS-DAP / DAPLink (swd)"),
            ):
                try:
                    chk = subprocess.run(
                        [openocd, "-f", cfg, "-c", f"transport select {tr}", "-f", "target/stm32f4x.cfg", "-c", "init; exit"],
                        capture_output=True, text=True, timeout=8, env=env,
                    )
                except subprocess.TimeoutExpired:
                    continue
                if chk.returncode == 0:
                    resolved = cand
                    resolved_transport = tr
                    print(c_green(f"  Auto-detected SWD probe: {label}\n"))
                    break
        elif probe == "stlink-openocd":
            resolved_transport = "swd"
            for tr in ("swd", "hla_swd"):
                try:
                    chk = subprocess.run(
                        [openocd, "-f", "interface/stlink.cfg", "-c", f"transport select {tr}", "-c", "exit"],
                        capture_output=True, text=True, timeout=5, env=env,
                    )
                except subprocess.TimeoutExpired:
                    continue
                if chk.returncode == 0:
                    resolved_transport = tr
                    break
        else:
            resolved_transport = "swd"

        iface_cfg = "interface/cmsis-dap.cfg" if resolved == "weact-openocd" else "interface/stlink.cfg"
        transport = resolved_transport or "swd"
        elf_posix = elf.as_posix()  # OpenOCD prefers forward slashes even on Windows
        if verify_mode == "erase-flash-reset":
            prog_cmd = f"init; reset halt; stm32f2x mass_erase 0; program {{{elf_posix}}} verify reset exit"
        elif verify_mode == "verify-only":
            prog_cmd = f"program {{{elf_posix}}} verify exit"
        else:
            prog_cmd = f"program {{{elf_posix}}} verify reset exit"

        cmd = [
            openocd,
            "-f", iface_cfg,
            "-c", f"transport select {transport}",
            "-c", f"adapter speed {speed_khz}",
            "-f", "target/stm32f4x.cfg",
            "-c", prog_cmd,
        ]
        rc = run_cmd_live(cmd, env=env)
        if rc == 0:
            print(c_green("\n  Flash + verify succeeded! STM32F411CE has been reset and is running client.elf."))
        else:
            print(c_yellow("\n  Flashing failed. Common checks:"))
            print("    - Verify SWDIO (PA13), SWCLK (PA14), and GND wiring to the debug probe")
            print("    - WeAct Mini Debugger ships in ST-Link V2-1 (hla_swd) or CMSIS-DAP (swd) variants")
            print("    - If firmware is in sleep/WFI or SWD pins locked, hold NRST while starting flash or try SWD speed 480 kHz")
            if IS_LINUX:
                print("    - On Linux, ensure ST-Link / CMSIS-DAP udev rules are installed (see README.md)")
        return rc

    if probe == "probe-rs":
        prs = tools.get("probe-rs")
        if not prs:
            print(c_red("  `probe-rs` not found. Install via `cargo install probe-rs-tools` or choose OpenOCD."))
            return 1
        rc = run_cmd_live([prs, "download", "--chip", "STM32F411CEUx", "--speed", speed_khz, str(elf)], env=env)
        if rc == 0 and verify_mode != "verify-only":
            rc = run_cmd_live([prs, "reset", "--chip", "STM32F411CEUx"], env=env)
        return rc

    if probe == "pyocd":
        pyocd = tools.get("pyocd")
        if not pyocd:
            print(c_red("  `pyocd` not found. Install via `pip install pyocd` or choose OpenOCD."))
            return 1
        cmd = [pyocd, "flash", "-t", "stm32f411ceux", "-f", f"{speed_khz}k"]
        if verify_mode == "erase-flash-reset":
            cmd += ["-e", "chip"]
        cmd.append(str(elf))
        return run_cmd_live(cmd, env=env)

    if probe == "dfu-util":
        dfu = tools.get("dfu-util")
        objcopy = find_arm_objcopy()
        if not dfu:
            print(c_red("  `dfu-util` not found (macOS: `brew install dfu-util`, Linux: `sudo apt install dfu-util`)."))
            return 1
        if not objcopy:
            print(c_red("  `arm-none-eabi-objcopy` not found; required to convert client.elf -> client.bin for DFU."))
            return 1
        bin_path = elf.with_suffix(".bin")
        if run_cmd_live([objcopy, "-O", "binary", str(elf), str(bin_path)], env=env) != 0:
            return 1
        return run_cmd_live([dfu, "-a", "0", "-s", "0x08000000:leave", "-D", str(bin_path)], env=env)

    print(c_red(f"  Unknown probe backend: {probe}"))
    return 1


def find_debug_uart_port(host_preset: str) -> Optional[str]:
    """Auto-detect the WeAct Mini Debugger (ST-Link / CMSIS-DAP) CDC UART port for debug logs."""
    srv = find_built_binary(host_preset, "src/server", "server")
    if srv:
        try:
            out = subprocess.check_output([str(srv), "--list-ports"], text=True, timeout=5)
            for line in out.splitlines():
                low = line.lower()
                if any(tok in low for tok in ("stlink", "st-link", "cmsis-dap", "0483:37")):
                    return line.split()[0]
        except Exception:
            pass
    ports = list_serial_ports()
    return ports[0] if ports else None


def recipe_debug_uart(host_preset: str, port: str = "", baud: int = 115200) -> int:
    """Attach a zero-dependency 115200 8N1 console to the Mini Debugger debug UART (USART1)."""
    target = port or find_debug_uart_port(host_preset) or ""
    if not target:
        print(c_red("  No Mini Debugger / serial debug UART port detected."))
        print(c_dim("  Connect WeAct Mini Debugger (TX->PA10, RX->PA9, GND->GND; leave 3V3 unplugged when USB-C powered)."))
        return 1

    print(c_cyan(f"\n  STM32F411CE Firmware Debug Console (USART1 @ {baud} 8N1)"))
    print(f"    Port   : {c_bold(target)}")
    print("    Policy : Dedicated debug console (production VMX Deck link runs exclusively on Black Pill USB-C)")
    print("    Exit   : Press Ctrl-C to disconnect\n")

    if IS_WINDOWS:
        ps = (
            f"$p = New-Object System.IO.Ports.SerialPort '{target}',{baud},'None',8,'One';"
            "$p.ReadTimeout = 200; $p.Open();"
            "try { while ($true) { try { [Console]::Write($p.ReadExisting()) } catch {} Start-Sleep -Milliseconds 20 } }"
            "finally { $p.Close() }"
        )
        try:
            return subprocess.run(["powershell", "-NoProfile", "-Command", ps]).returncode
        except KeyboardInterrupt:
            print()
            return 0

    import select
    import termios

    baud_const = getattr(termios, f"B{baud}", termios.B115200)
    try:
        fd = os.open(target, os.O_RDONLY | os.O_NOCTTY | os.O_NONBLOCK)
    except OSError as exc:
        print(c_red(f"  Failed to open {target}: {exc}"))
        return 1

    try:
        attrs = termios.tcgetattr(fd)
        attrs[0] = 0
        attrs[1] = 0
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        attrs[3] = 0
        attrs[4] = baud_const
        attrs[5] = baud_const
        termios.tcsetattr(fd, termios.TCSANOW, attrs)
        while True:
            r, _, _ = select.select([fd], [], [], 0.2)
            if r:
                data = os.read(fd, 1024)
                if not data:
                    break
                sys.stdout.write(data.decode("utf-8", errors="replace"))
                sys.stdout.flush()
    except KeyboardInterrupt:
        print()
        return 0
    finally:
        os.close(fd)
    return 0


def recipe_doxygen(open_browser: bool = False) -> int:
    """Build strict Doxygen HTML documentation — completely independent of C/C++ CMake builds."""
    env = build_child_env()
    dox = shutil.which("doxygen", path=env.get("PATH"))
    dot = shutil.which("dot", path=env.get("PATH"))
    if not dox or not dot:
        print(c_red("  Doxygen and/or Graphviz (dot) not found."))
        return 1

    docs_dir = REPO_ROOT / "build/docs"
    if docs_dir.exists():
        shutil.rmtree(docs_dir)
    docs_dir.mkdir(parents=True, exist_ok=True)

    doc_topics = [
        (
            "docs/build_architecture.md",
            "build_architecture.dox",
            "build_architecture",
            "Build Architecture",
            "Unified CMake dual-toolchain architecture, target dependencies, and include visibility walls across host C++20 and STM32F411CE C11 firmware.",
        ),
        (
            "docs/testing_strategy.md",
            "testing_strategy.dox",
            "testing_strategy",
            "Testing Strategy",
            "Five-tier verification strategy from portable C11 unit tests up to full-ELF STM32F411CE FreeRTOS emulation in Renode.",
        ),
    ]
    for src_rel, dst_name, group_id, title, brief in doc_topics:
        md_lines = (REPO_ROOT / src_rel).read_text(encoding="utf-8").splitlines(keepends=True)
        body = "".join(md_lines[1:] if md_lines and md_lines[0].startswith("# ") else md_lines).lstrip()
        (docs_dir / dst_name).write_text(
            "/**\n"
            f"@defgroup {group_id} {title}\n"
            f"@brief {brief}\n\n"
            + body
            + "\n*/\n",
            encoding="utf-8",
        )

    rc = run_cmd_live([dox, "Doxyfile"], env=env)
    if rc == 0:
        index_html = docs_dir / "html/index.html"
        print(c_green(f"  Doxygen HTML built cleanly (0 warnings): {index_html}"))
        if open_browser:
            webbrowser.open(index_html.as_uri())
            print(c_dim("  Opened in your default browser."))
    return rc


def recipe_media_check() -> int:
    """Check whether UI/CLI source files have changed since README GIFs were last captured."""
    return run_cmd_live([sys.executable, str(REPO_ROOT / "tools/media/refresh_media.py"), "--check"])


def recipe_media_refresh() -> int:
    """Re-capture all README demo GIFs from live top-of-tree binaries and update docs/.media-manifest.json."""
    return run_cmd_live([sys.executable, str(REPO_ROOT / "tools/media/refresh_media.py"), "--all"], env=build_child_env())


def collect_project_c_cpp_files() -> list[Path]:
    """Return sorted C/C++ project source & header paths under src/ and tests/, honoring .clang-format-ignore."""
    import fnmatch

    ignore_patterns: list[str] = []
    ignore_file = REPO_ROOT / ".clang-format-ignore"
    if ignore_file.is_file():
        for raw in ignore_file.read_text(encoding="utf-8").splitlines():
            line = raw.strip()
            if line and not line.startswith("#"):
                ignore_patterns.append(line)

    exts = {".c", ".h", ".cpp", ".hpp", ".mm"}
    files: list[Path] = []
    for root_name in ("src", "tests"):
        root_dir = REPO_ROOT / root_name
        if not root_dir.is_dir():
            continue
        for p in sorted(root_dir.rglob("*")):
            if not p.is_file() or p.suffix not in exts:
                continue
            rel = p.relative_to(REPO_ROOT).as_posix()
            if any(fnmatch.fnmatch(rel, pat) for pat in ignore_patterns):
                continue
            files.append(p)
    return files


def recipe_format(check_only: bool = False) -> int:
    """Run canonical formatter (clang-format + source signature layout) across tracked C/C++ files."""
    env = build_child_env()
    cf = find_llvm_tool("clang-format", env.get("PATH"))
    if not cf:
        print(c_red("  clang-format not found. Run `python3 vmxdeck.py` -> Prerequisites Installer -> LLVM Code Quality."))
        return 1

    files = collect_project_c_cpp_files()
    if not files:
        print(c_yellow("  No C/C++ files found to format."))
        return 0

    formatter = REPO_ROOT / "tools/format/format_code.py"
    cmd = [sys.executable, str(formatter), "--clang-format", cf]
    if check_only:
        print(c_cyan(f"\nChecking formatting of {len(files)} C/C++ files with {cf}..."))
        cmd.append("--check")
    else:
        print(c_cyan(f"\nFormatting {len(files)} C/C++ files in-place with {cf}..."))

    rc = subprocess.run(cmd, cwd=REPO_ROOT, env=env).returncode
    if rc == 0:
        msg = "All C/C++ files match style rules." if check_only else f"Formatted {len(files)} C/C++ files."
        print(c_green(f"  {msg}"))
    elif check_only:
        print(c_yellow("  Formatting differences detected. Run `python3 vmxdeck.py --run format` to auto-fix."))
    return rc


def recipe_lint(host_preset: str) -> int:
    """Run clang-tidy against host C++20 and portable C11 translation units using compile_commands.json."""
    import json

    env = build_child_env()
    ct = find_llvm_tool("clang-tidy", env.get("PATH"))
    if not ct:
        print(c_red("  clang-tidy not found. Run `python3 vmxdeck.py` -> Prerequisites Installer -> LLVM Code Quality."))
        return 1

    build_dir = REPO_ROOT / "build" / host_preset
    compdb = build_dir / "compile_commands.json"
    if not compdb.is_file():
        print(c_yellow(f"  {compdb.relative_to(REPO_ROOT)} not found; configuring `{host_preset}` first..."))
        cfg_cmd = ["cmake", "--preset", host_preset]
        if IS_MACOS:
            prefix = find_brew_prefix()
            if prefix:
                cfg_cmd.append(f"-DCMAKE_PREFIX_PATH={prefix}")
        if run_cmd_live(cfg_cmd, env=env) != 0 or not compdb.is_file():
            print(c_red(f"  Failed to generate {compdb}."))
            return 1

    entries = json.loads(compdb.read_text(encoding="utf-8"))
    src_root = (REPO_ROOT / "src").resolve()
    tests_root = (REPO_ROOT / "tests").resolve()
    targets: list[Path] = []
    seen: set[Path] = set()
    for entry in entries:
        fpath = Path(entry.get("file", "")).resolve()
        if fpath in seen or not fpath.is_file():
            continue
        if fpath.suffix not in {".c", ".cpp"}:
            continue
        if src_root in fpath.parents or tests_root in fpath.parents:
            seen.add(fpath)
            targets.append(fpath)

    targets.sort()
    # VMXDECK_LINT_SHARD="K/N" lints every Nth file from the Kth, so CI can split
    # the work across N jobs (together they cover every file).
    shard = os.environ.get("VMXDECK_LINT_SHARD", "").strip()
    if shard:
        try:
            k, n = (int(x) for x in shard.split("/"))
            if not 1 <= k <= n:
                raise ValueError
        except ValueError:
            print(c_red(f"  VMXDECK_LINT_SHARD must be K/N with 1 <= K <= N, not {shard!r}."))
            return 1
        targets = targets[k - 1::n]
        print(c_dim(f"  Shard {k}/{n}."))
    print(c_cyan(f"\nLinting {len(targets)} C/C++ translation units with {ct} (compile_commands: {host_preset})..."))
    # One clang-tidy per core; each file's output is printed whole, in order.
    from concurrent.futures import ThreadPoolExecutor

    def tidy(fpath: Path) -> subprocess.CompletedProcess:
        return subprocess.run([ct, "-p", str(build_dir), str(fpath)], cwd=REPO_ROOT, env=env,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")

    overall_rc = 0
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 1) as pool:
        for idx, (fpath, result) in enumerate(zip(targets, pool.map(tidy, targets)), 1):
            rel = fpath.relative_to(REPO_ROOT).as_posix()
            print(c_dim(f"  [{idx:02d}/{len(targets):02d}] clang-tidy {rel}"))
            if result.stdout.strip():
                print(result.stdout.rstrip(), flush=True)
            if result.returncode != 0:
                overall_rc = result.returncode
    if overall_rc == 0:
        print(c_green(f"  clang-tidy passed cleanly on all {len(targets)} translation units."))
    return overall_rc


# ==============================================================================
# Unified Workbench Menu (Stages 2 & 3 Combined with Live Availability Gating)
# ==============================================================================

@dataclass
class WorkbenchItem:
    key: str
    section: str
    label: str
    description: str
    enabled: bool = True
    missing_presets: list[str] = field(default_factory=list)
    missing_tools: list[str] = field(default_factory=list)
    badge: str = ""
    kind: str = "run"  # "build", "docs", "run"


def build_workbench_items(ws: WorkspaceState) -> list[WorkbenchItem]:
    hp = ws.host_preset
    fp = ws.fw_preset

    def gate(
        need_server: bool = False,
        need_test_client: bool = False,
        need_panel: bool = False,
        need_ctest: bool = False,
        need_elf: bool = False,
        need_renode: bool = False,
        need_flash_tool: bool = False,
        need_docs_tools: bool = False,
        need_docs_html: bool = False,
        need_llvm_tools: bool = False,
        need_web_tools: bool = False,
        need_swift: bool = False,
        need_dotnet: bool = False,
    ) -> tuple[bool, list[str], list[str], str]:
        m_presets: list[str] = []
        m_tools: list[str] = []
        reasons: list[str] = []

        if need_renode and not ws.has_renode:
            m_tools.append("renode")
            reasons.append("Renode")
        if need_flash_tool and not ws.has_flash_tool:
            m_tools.append("flash")
            reasons.append("OpenOCD/SWD flasher")
        if need_docs_tools and not ws.has_docs_tools:
            m_tools.append("docs")
            reasons.append("Doxygen+Graphviz")
        if need_llvm_tools and not ws.has_llvm_tools:
            m_tools.append("llvm")
            reasons.append("LLVM (clang-format + clang-tidy)")
        if need_web_tools and not ws.has_web_tools:
            m_tools.append("web")
            reasons.append("Emscripten + Node")
        if need_swift and not ws.has_swift:
            m_tools.append("swift")
            reasons.append("Swift")
        if need_dotnet and not ws.has_dotnet:
            m_tools.append("dotnet")
            reasons.append(".NET 10 SDK")

        need_host_build = (
            (need_server and not ws.server_bin)
            or (need_test_client and not ws.test_client_bin)
            or (need_panel and not ws.front_panel_bin)
            or (need_ctest and not ws.ctest_ready)
        )
        if need_host_build:
            m_presets.append(hp)
            reasons.append(hp)

        if need_elf and not ws.client_elf:
            m_presets.append(fp)
            reasons.append(fp)

        if need_docs_html and not ws.docs_html:
            reasons.append("build docs first")

        if reasons:
            return False, m_presets, m_tools, f"needs: {', '.join(reasons)}"
        return True, [], [], "ready"

    both_built = bool(ws.server_bin and ws.test_client_bin and ws.unit_tests_bin and ws.client_elf)
    items: list[WorkbenchItem] = [
        # --- Build & Setup ---
        WorkbenchItem(
            key="build_standard",
            section="BUILD & SETUP",
            label=f"Build Active Full Stack ({hp} + {fp})",
            description="Configure & compile active host and STM32F411CE firmware CMake presets in parallel.",
            enabled=ws.has_cmake and ws.has_cxx,
            missing_tools=[] if (ws.has_cmake and ws.has_cxx) else ["cmake", "cxx"],
            badge="rebuild" if both_built else "recommended",
            kind="build",
        ),
        WorkbenchItem(
            key="build_checklist",
            section="BUILD & SETUP",
            label="Build CMake Presets Checklist...  [b]",
            description="Interactive checkbox picker for host, sanitizer, firmware, web (.wasm) and desktop app SDK presets.",
            enabled=ws.has_cmake,
            missing_tools=[] if ws.has_cmake else ["cmake"],
            badge="multi-select",
            kind="build",
        ),
        WorkbenchItem(
            key="prereqs",
            section="BUILD & SETUP",
            label="Prerequisites & Platform Installer...  [p]",
            description="Inspect all toolchain prerequisites and pull down missing dependencies for macOS, Linux, or Windows.",
            enabled=True,
            badge="all ok" if all(s.found for s in ws.prereqs.values()) else "missing items",
            kind="build",
        ),
    ]

    # --- Documentation (Independent of C/C++ builds!) ---
    ok, mp, mt, bdg = gate(need_docs_tools=True)
    items.append(WorkbenchItem(
        key="docs_build_open",
        section="DOCUMENTATION (INDEPENDENT OF APP BUILDS)",
        label="Build & View Doxygen HTML Docs",
        description="Generates strict Doxygen HTML (all 13 module topics + Graphviz diagrams) and opens it — no C++ build needed.",
        enabled=ok, missing_presets=mp, missing_tools=mt,
        badge="ready (built)" if (ok and ws.docs_html) else bdg,
        kind="docs",
    ))
    ok, mp, mt, bdg = gate(need_docs_html=True)
    items.append(WorkbenchItem(
        key="docs_open_only",
        section="DOCUMENTATION (INDEPENDENT OF APP BUILDS)",
        label="Open Existing Doxygen HTML in Browser",
        description="Opens build/docs/html/index.html directly in your default web browser without regenerating.",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg, kind="docs",
    ))

    # --- Code Quality (Format & Lint) ---
    ok, mp, mt, bdg = gate(need_llvm_tools=True)
    items.append(WorkbenchItem(
        key="format_check",
        section="CODE QUALITY (CLANG-FORMAT & CLANG-TIDY)",
        label="Check C/C++ Formatting  (clang-format --dry-run)",
        description="Verifies all C11 and C++20 sources & headers conform to .clang-format without modifying files.",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg, kind="docs",
    ))
    items.append(WorkbenchItem(
        key="format_apply",
        section="CODE QUALITY (CLANG-FORMAT & CLANG-TIDY)",
        label="Auto-Format C/C++ Sources In-Place  (clang-format -i)",
        description="Formats all project C11 and C++20 sources & headers according to .clang-format.",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg, kind="docs",
    ))
    items.append(WorkbenchItem(
        key="lint_run",
        section="CODE QUALITY (CLANG-FORMAT & CLANG-TIDY)",
        label=f"Run clang-tidy Linter  ({hp})",
        description="Runs strict clang-tidy checks & C11/C++20 naming rules across host & portable C11 libraries.",
        enabled=ok and ws.has_cmake, missing_presets=mp, missing_tools=mt, badge=bdg, kind="docs",
    ))

    # --- Full-ELF Renode Emulation ---
    ok, mp, mt, bdg = gate(need_server=True, need_panel=True, need_elf=True, need_renode=True)
    items.append(WorkbenchItem(
        key="emu_mock",
        section="STM32F411CE EMULATION (RENODE) & HARDWARE FLASHING",
        label="Renode Emulator + SDL2 Front Panel  (Mock Mixer)",
        description="Runs exact ARM Cortex-M4F client.elf + FreeRTOS in Renode bridged to server --mock-mixer + virtual knobs.",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))
    items.append(WorkbenchItem(
        key="emu_live",
        section="STM32F411CE EMULATION (RENODE) & HARDWARE FLASHING",
        label="Renode Emulator + SDL2 Front Panel  (Live OS Audio)",
        description="Control your real macOS CoreAudio or Windows WASAPI audio mixer live from the emulated STM32!",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))
    ok, mp, mt, bdg = gate(need_panel=True, need_elf=True, need_renode=True)
    items.append(WorkbenchItem(
        key="emu_attach",
        section="STM32F411CE EMULATION (RENODE) & HARDWARE FLASHING",
        label="Renode Emulator + SDL2 Front Panel  (Attach to Server...)",
        description="Connect emulated STM32 USART1 to an already-running host server on a custom localhost TCP port.",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))
    ok, mp, mt, bdg = gate(need_server=True, need_elf=True, need_renode=True)
    items.append(WorkbenchItem(
        key="renode_e2e",
        section="STM32F411CE EMULATION (RENODE) & HARDWARE FLASHING",
        label="Headless 7-Check Full-ELF Renode E2E Suite",
        description="Boots client.elf against server --mock-mixer and verifies all 7 HIL checks (no SDL2 required).",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))
    ok, mp, mt, bdg = gate(need_elf=True, need_flash_tool=True)
    items.append(WorkbenchItem(
        key="flash_hw",
        section="STM32F411CE EMULATION (RENODE) & HARDWARE FLASHING",
        label="Flash Firmware to Hardware...  (WeAct Mini Debugger / SWD / DFU)",
        description="Two-cable dev setup: Black Pill USB-C (power + production link) + Mini Debugger SWD (leave 3V3 unplugged).",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))
    items.append(WorkbenchItem(
        key="debug_uart",
        section="STM32F411CE EMULATION (RENODE) & HARDWARE FLASHING",
        label="Firmware Debug Console...  (Mini Debugger USART1 @ 115200)",
        description="Attach to the Mini Debugger CDC UART (PA9/PA10) for live STM32F411CE debug logs alongside native USB-C.",
        enabled=True,
        badge="ready",
    ))

    # --- Desktop & Web Mixer Apps ---
    app_section = "DESKTOP & WEB MIXER APPS"
    ok, mp, mt, bdg = gate(need_web_tools=True)
    items.append(WorkbenchItem(
        key="web_mixer_mock",
        section=app_section,
        label="Web Mixer for a Phone or Tablet  (Mock Mixer, port 8080)",
        description="Builds the .wasm and the host if needed, then serves the touch mixer page on the local network with server --web.",
        enabled=ok and ws.has_cmake and ws.has_cxx, missing_presets=mp, missing_tools=mt,
        badge=("ready (.wasm built)" if ws.web_wasm_built else "builds .wasm") if ok else bdg,
    ))
    items.append(WorkbenchItem(
        key="web_mixer_custom",
        section=app_section,
        label="Web Mixer...  (Mixer, Port & Reach)",
        description="Interactive form: mock or live OS audio, port, and local network vs this host only.",
        enabled=ok and ws.has_cmake and ws.has_cxx, missing_presets=mp, missing_tools=mt,
        badge="options" if ok else bdg,
    ))
    items.append(WorkbenchItem(
        key="web_test",
        section=app_section,
        label="WebAssembly Unit Tests  (web preset under Node)",
        description="Builds wire_protocol and client_core with Emscripten and runs their tests and the web client smoke test in Node.",
        enabled=ok and ws.has_cmake, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))
    if IS_MACOS:
        ok, mp, mt, bdg = gate(need_swift=True)
        items.append(WorkbenchItem(
            key="macos_app_open",
            section=app_section,
            label="Build & Open the macOS Menu Bar App  (VMX Deck.app)",
            description="Builds the app SDK and the Swift package, bundles and signs build/macos-app/VMX Deck.app, then opens it.",
            enabled=ok and ws.has_cmake, missing_presets=mp, missing_tools=mt,
            badge=("rebuild" if MACOS_APP_BUNDLE.is_dir() else "ready") if ok else bdg,
        ))
        items.append(WorkbenchItem(
            key="macos_test",
            section=app_section,
            label="Run the macOS App's Swift Tests",
            description="Builds the macos-app preset, then runs the VmxDeckKit swift-testing suites on the mock mixer.",
            enabled=ok and ws.has_cmake, missing_presets=mp, missing_tools=mt, badge=bdg,
        ))
    if IS_WINDOWS:
        ok, mp, mt, bdg = gate(need_dotnet=True)
        items.append(WorkbenchItem(
            key="windows_app_open",
            section=app_section,
            label="Build & Run the Windows Tray App  (VmxDeckMixer.exe)",
            description="Builds the C++/CLI bridge, publishes the WinUI 3 app into build/windows-app/VmxDeckMixer, then starts it in the tray.",
            enabled=ok and ws.has_cmake, missing_presets=mp, missing_tools=mt,
            badge=("rebuild" if WINDOWS_APP_EXE.is_file() else "ready") if ok else bdg,
        ))
        items.append(WorkbenchItem(
            key="windows_test",
            section=app_section,
            label="Run the Windows App's C# Tests",
            description="Builds the bridge, then runs VmxDeckBridge.Tests and VmxDeckKit.Tests (xUnit) on the mock mixer.",
            enabled=ok and ws.has_cmake, missing_presets=mp, missing_tools=mt, badge=bdg,
        ))

    # --- Paired Server + Test Client ---
    ok, mp, mt, bdg = gate(need_server=True, need_test_client=True)
    items.append(WorkbenchItem(
        key="paired_tcp_mock",
        section="PAIRED HOST SERVER + TEST CLIENT",
        label="Paired Server (Mock Mixer) + FTXUI TUI  [TCP]",
        description="Spawns server --mock-mixer in background, connects interactive FTXUI server_test_client, tears down cleanly.",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))
    items.append(WorkbenchItem(
        key="paired_tcp_live",
        section="PAIRED HOST SERVER + TEST CLIENT",
        label="Paired Server (Live OS Audio) + FTXUI TUI  [TCP]",
        description="Spawns server against live OS audio (CoreAudio/WASAPI) paired with interactive FTXUI server_test_client.",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))
    items.append(WorkbenchItem(
        key="paired_custom",
        section="PAIRED HOST SERVER + TEST CLIENT",
        label="Paired Server + Client Configurator...  (TCP / Serial PTY / Headless)",
        description="Interactive TUI form to pick TCP vs pure-Python Bridged Serial PTY, Mock vs Live mixer, and TUI vs Headless.",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))

    # --- Standalone & Tests ---
    ok, mp, mt, bdg = gate(need_server=True)
    items.append(WorkbenchItem(
        key="standalone_server",
        section="STANDALONE TOOLS & AUTOMATED TESTS",
        label="Standalone Host Server...  (TCP or Physical Serial)",
        description="Interactive form to launch server for physical STM32 Black Pill hardware (auto-lists COM / /dev/cu.* ports).",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))
    ok, mp, mt, bdg = gate(need_test_client=True)
    items.append(WorkbenchItem(
        key="standalone_client",
        section="STANDALONE TOOLS & AUTOMATED TESTS",
        label="Standalone Server Test Client...  (TUI or Headless)",
        description="Interactive form to connect server_test_client to any TCP endpoint or serial port.",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))
    ok, mp, mt, bdg = gate(need_ctest=True)
    items.append(WorkbenchItem(
        key="ctest_quick",
        section="STANDALONE TOOLS & AUTOMATED TESTS",
        label=f"Run Host CTest Suite ({hp})",
        description="Runs all GoogleTest unit tests + two-process integration tests for the active host preset.",
        enabled=ok, missing_presets=mp, missing_tools=mt, badge=bdg,
    ))
    items.append(WorkbenchItem(
        key="ctest_custom",
        section="STANDALONE TOOLS & AUTOMATED TESTS",
        label="Run CTest Suite with Options...  (Preset & Label Filter)",
        description="Interactive TUI form to select any host preset (Debug/Release/ASan/TSan) and All/Unit/Integration filter.",
        enabled=ws.has_cmake and ws.has_cxx,
        missing_tools=[] if (ws.has_cmake and ws.has_cxx) else ["cmake", "cxx"],
        badge="options",
    ))

    return items


def execute_workbench_action(item: WorkbenchItem, ws: WorkspaceState, statuses: list[PrereqStatus]) -> tuple[list[PrereqStatus], bool]:
    """Execute the chosen item (offering build/install on demand if grayed out). Returns (statuses, should_refresh)."""
    hp, fp = ws.host_preset, ws.fw_preset

    # Handle clicking a grayed-out item cleanly!
    if not item.enabled:
        if item.missing_tools:
            if tui_confirm(
                "Missing Prerequisite Tool(s)",
                [
                    f"'{item.label}' requires: {', '.join(item.missing_tools)}",
                    "",
                    "Open the Prerequisites & Platform Auto-Installer now?",
                ],
                yes_label="Open Installer",
                no_label="Back",
            ):
                statuses = interactive_prereq_manager(statuses)
            return statuses, True

        if item.missing_presets:
            if tui_confirm(
                "Target Not Built Yet",
                [
                    f"'{item.label}' requires built artifacts from: {', '.join(item.missing_presets)}",
                    "",
                    "Configure & build the missing preset(s) now and then launch?",
                ],
                yes_label="Build & Launch",
                no_label="Back",
            ):
                for p in item.missing_presets:
                    if not configure_and_build_preset(p):
                        pause_after_command()
                        return statuses, True
                ws = inspect_workspace(hp, fp, statuses)
                # Fall through to execute the action now that targets are built!
            else:
                return statuses, False
        elif item.key == "docs_open_only":
            if tui_confirm(
                "Doxygen HTML Not Generated Yet",
                ["build/docs/html/index.html does not exist yet.", "", "Generate Doxygen HTML now and open it?"],
                yes_label="Build & Open Docs",
                no_label="Back",
            ):
                recipe_doxygen(open_browser=True)
                pause_after_command()
            return statuses, True
        else:
            return statuses, False

    # Dispatch active action
    k = item.key
    if k == "build_standard":
        for p in (hp, fp):
            configure_and_build_preset(p)
        pause_after_command()
    elif k == "build_checklist":
        interactive_build_checklist(ws)
    elif k == "prereqs":
        statuses = interactive_prereq_manager(statuses)
    elif k == "docs_build_open":
        rc = recipe_doxygen(open_browser=False)
        if rc == 0 and (REPO_ROOT / "build/docs/html/index.html").is_file():
            if tui_confirm("Doxygen HTML Built (0 Warnings)", ["Open build/docs/html/index.html in your browser?"], yes_label="Open Browser", no_label="Done"):
                webbrowser.open((REPO_ROOT / "build/docs/html/index.html").as_uri())
        else:
            pause_after_command()
    elif k == "docs_open_only":
        webbrowser.open((REPO_ROOT / "build/docs/html/index.html").as_uri())
    elif k == "format_check":
        recipe_format(check_only=True)
        pause_after_command()
    elif k == "format_apply":
        recipe_format(check_only=False)
        pause_after_command()
    elif k == "lint_run":
        recipe_lint(hp)
        pause_after_command()
    elif k == "emu_mock":
        recipe_renode_gui(hp, fp, "mock")
        pause_after_command()
    elif k == "emu_live":
        recipe_renode_gui(hp, fp, "live")
        pause_after_command()
    elif k == "emu_attach":
        form = tui_form(
            "Renode Attach Configuration",
            "Connect emulated STM32 USART1 to an already-running host server.",
            [FormField("port", "Server TCP Port (127.0.0.1)", "9000", help_text="TCP port where `server` is listening.")],
            submit_label="Launch Renode",
        )
        if form:
            recipe_renode_gui(hp, fp, "attach", server_port=form["port"])
            pause_after_command()
    elif k == "renode_e2e":
        form = tui_form(
            "Headless Full-ELF Renode E2E",
            "Runs all 7 automated hardware-in-the-loop assertions against client.elf.",
            [FormField("capture_dir", "Optional PPM Capture Dir", "", help_text="Leave empty to skip dumping 5-mode PPM frames.")],
            submit_label="Run E2E Suite",
        )
        if form:
            recipe_renode_e2e(hp, fp, capture_dir=form["capture_dir"])
            pause_after_command()
    elif k == "flash_hw":
        probe_choices = [
            "Auto-Detect Probe (ST-Link / CMSIS-DAP OpenOCD)",
            "ST-Link V2/V2-1/V3 (OpenOCD hla_swd)",
            "WeAct Mini Debugger (CMSIS-DAP / OpenOCD)",
            "CMSIS-DAP / SWD (probe-rs)",
            "CMSIS-DAP / SWD (pyocd)",
            "USB-C DFU Bootloader (dfu-util)",
        ]
        probe_map = {
            probe_choices[0]: "auto-openocd",
            probe_choices[1]: "stlink-openocd",
            probe_choices[2]: "weact-openocd",
            probe_choices[3]: "probe-rs",
            probe_choices[4]: "pyocd",
            probe_choices[5]: "dfu-util",
        }
        verify_choices = [
            "Verify + Reset (Recommended)",
            "Full Chip Erase + Flash + Reset",
            "Verify Only (Leave Halted)",
        ]
        verify_map = {
            verify_choices[0]: "verify-reset",
            verify_choices[1]: "erase-flash-reset",
            verify_choices[2]: "verify-only",
        }
        form = tui_form(
            "Flash STM32F411CE Firmware to Physical Hardware",
            "WeAct Studio Mini Debugger: connect SWDIO->PA13, SWCLK->PA14, GND->GND, 3V3->3V3 (if not USB-powered).",
            [
                FormField("preset", "Firmware Preset", fp, choices=FIRMWARE_PRESETS, help_text="Select firmware-debug or size-optimized firmware-release ELF."),
                FormField("probe", "Debug Probe / Method", probe_choices[0], choices=probe_choices, help_text="WeAct Studio Mini Debugger uses standard ARM CMSIS-DAP over USB."),
                FormField("speed", "SWD Clock (kHz)", "1000", choices=["1000", "2000", "4000", "480"], help_text="1000 kHz is safe for jumper wires; drop to 480 kHz if unreliable."),
                FormField("verify", "Flash Action", verify_choices[0], choices=verify_choices, help_text="Program, verify flash contents, and reset MCU into FreeRTOS."),
            ],
            submit_label="Flash STM32F411CE",
        )
        if form:
            sel_fp = form["preset"]
            if not find_built_binary(sel_fp, "src/client", "client.elf"):
                if not configure_and_build_preset(sel_fp):
                    pause_after_command()
                    return statuses, True
            recipe_flash_firmware(
                sel_fp,
                probe=probe_map[form["probe"]],
                speed_khz=form["speed"],
                verify_mode=verify_map[form["verify"]],
            )
            pause_after_command()
    elif k == "debug_uart":
        detected = find_debug_uart_port(hp) or ""
        ports = ([detected] if detected else []) + [p for p in list_serial_ports() if p != detected]
        default_port = ports[0] if ports else ("COM4" if IS_WINDOWS else "/dev/cu.usbmodem1102")
        form = tui_form(
            "Firmware Debug Console (Mini Debugger USART1)",
            "Two-cable dev setup: USART1 (PA9/PA10) is dedicated to debug logs; Black Pill USB-C runs production VMX Deck traffic.",
            [
                FormField("port", "Debugger Serial Port", default_port, choices=ports if len(ports) > 1 else [], help_text="Auto-selects ST-Link / CMSIS-DAP debugger CDC UART."),
                FormField("baud", "Baud Rate", "115200", choices=["115200", "230400", "460800"]),
            ],
            submit_label="Open Debug Console",
        )
        if form:
            recipe_debug_uart(hp, port=form["port"], baud=int(form["baud"]))
            pause_after_command()
    elif k == "paired_tcp_mock":
        recipe_paired_tcp(hp, mock_mixer=True, headless=False)
        pause_after_command()
    elif k == "web_mixer_mock":
        recipe_web_mixer(hp, mock_mixer=True)
        pause_after_command()
    elif k == "web_mixer_custom":
        form = tui_form(
            "Web Mixer (server --web)",
            "Serves the touch mixer page and its WebSocket clients. Anyone who can reach the port can change volumes.",
            [
                FormField("mixer", "Audio Backend", "Synthetic --mock-mixer", choices=["Synthetic --mock-mixer", "Live OS Audio"], help_text="Synthetic animated audio or real macOS CoreAudio / Windows WASAPI."),
                FormField("port", "HTTP Port", "8080", help_text="Port the page is served on (0 picks a free one)."),
                FormField("reach", "Reachable From", "Local network (0.0.0.0)", choices=["Local network (0.0.0.0)", "This host only (127.0.0.1)"], help_text="Local network lets a phone on the same Wi-Fi open it."),
            ],
            submit_label="Start Web Mixer",
        )
        if form:
            bind = "127.0.0.1" if form["reach"].startswith("This host") else "0.0.0.0"
            recipe_web_mixer(hp, mock_mixer=form["mixer"].startswith("Synthetic"), port=form["port"], bind=bind)
            pause_after_command()
    elif k == "web_test":
        recipe_web_test()
        pause_after_command()
    elif k == "macos_app_open":
        recipe_macos_app(open_app=True)
        pause_after_command()
    elif k == "macos_test":
        recipe_macos_test()
        pause_after_command()
    elif k == "windows_app_open":
        recipe_windows_app(open_app=True)
        pause_after_command()
    elif k == "windows_test":
        recipe_windows_test()
        pause_after_command()
    elif k == "paired_tcp_live":
        recipe_paired_tcp(hp, mock_mixer=False, headless=False)
        pause_after_command()
    elif k == "paired_custom":
        transports = ["TCP (localhost)", "Bridged Serial PTY"] if not IS_WINDOWS else ["TCP (localhost)"]
        form = tui_form(
            "Paired Host Server + Test Client Configurator",
            "Automatically manages the background `server` lifecycle and pairs it with `server_test_client`.",
            [
                FormField("transport", "Transport", transports[0], choices=transports, help_text="TCP loopback or zero-dependency pure-Python POSIX PTY pair."),
                FormField("mixer", "Audio Backend", "Synthetic --mock-mixer", choices=["Synthetic --mock-mixer", "Live OS Audio"], help_text="Use synthetic animated audio or real macOS CoreAudio / Windows WASAPI."),
                FormField("ui", "Client Mode", "Interactive FTXUI TUI", choices=["Interactive FTXUI TUI", "Headless Scripted CLI"], help_text="Full terminal mixer TUI or line-oriented stdin/stdout scripting."),
                FormField("baud", "Serial Baud (PTY only)", "115200", choices=["115200", "230400", "460800", "921600"], help_text="Baud rate passed to SerialTransport when using Bridged Serial PTY."),
            ],
            submit_label="Launch Paired Session",
        )
        if form:
            mock = form["mixer"].startswith("Synthetic")
            headless = form["ui"].startswith("Headless")
            if form["transport"].startswith("Bridged"):
                recipe_paired_serial_pty(hp, mock_mixer=mock, headless=headless, baud=int(form["baud"]))
            else:
                recipe_paired_tcp(hp, mock_mixer=mock, headless=headless)
            pause_after_command()
    elif k == "standalone_server":
        ports = ["auto"] + list_serial_ports()
        form = tui_form(
            "Standalone Host Server",
            "Run `server` directly for physical STM32 USB-C / serial hardware or TCP clients (Ctrl-C to stop).",
            [
                FormField("transport", "Transport", "Auto-Detect USB-C / Serial", choices=["Auto-Detect USB-C / Serial", "Serial (Manual Port)", "TCP", "Auto-Detect Serial + TCP"], help_text="Auto-detect Black Pill USB-C CDC, open an explicit serial port, listen on TCP, or serve serial and TCP together."),
                FormField("tcp_port", "TCP Port (TCP mode)", "9000", help_text="TCP listen port on 127.0.0.1."),
                FormField("serial", "Serial Device (Manual Serial)", ports[0], choices=ports if len(ports) > 1 else [], help_text="Use 'auto' or pick a specific serial device path."),
                FormField("baud", "Baud Rate (Serial mode)", "115200", choices=["115200", "230400", "460800", "921600"]),
                FormField("max_clients", "Max TCP Clients", "8", choices=["8", "1", "2", "4", "16"], help_text="Most TCP clients served at once (--max-clients)."),
                FormField("web", "Web Mixer (--web)", "Off", choices=["Off", "Local network :8080", "This host only :8080"], help_text="Also serve the phone/tablet mixer page (needs the web preset built before the host)."),
                FormField("mixer", "Audio Backend", "Synthetic --mock-mixer" if IS_LINUX else "Live OS Audio", choices=["Live OS Audio", "Synthetic --mock-mixer"]),
                FormField("log", "Log Verbosity", "Normal", choices=["Normal", "Verbose (-v)", "Quiet (-q)"]),
            ],
            submit_label="Start Server",
        )
        if form:
            srv = find_built_binary(hp, "src/server", "server")
            if srv:
                cmd = [str(srv)]
                transport = form["transport"]
                if transport.startswith("Auto-Detect"):
                    cmd += ["--serial", "auto", "--baud", form["baud"]]
                elif transport.startswith("Serial"):
                    cmd += ["--serial", form["serial"], "--baud", form["baud"]]
                if transport == "TCP" or transport.endswith("+ TCP"):
                    cmd += ["--tcp", form["tcp_port"], "--bind", "127.0.0.1", "--max-clients", form["max_clients"]]
                if not form["web"].startswith("Off"):
                    cmd += ["--web", "8080", "--web-bind", "127.0.0.1" if form["web"].startswith("This host") else "0.0.0.0"]
                if form["mixer"].startswith("Synthetic"):
                    cmd.append("--mock-mixer")
                if form["log"].startswith("Verbose"):
                    cmd.append("-v")
                elif form["log"].startswith("Quiet"):
                    cmd.append("-q")
                try:
                    run_cmd_live(cmd)
                except KeyboardInterrupt:
                    pass
                pause_after_command()
    elif k == "standalone_client":
        ports = list_serial_ports()
        default_port = ports[0] if ports else ("COM4" if IS_WINDOWS else "/dev/cu.usbserial-0002")
        form = tui_form(
            "Standalone Server Test Client",
            "Connect `server_test_client` directly to an existing server over TCP or Serial.",
            [
                FormField("transport", "Transport", "TCP", choices=["TCP", "Serial"]),
                FormField("endpoint", "TCP Endpoint (host:port)", "127.0.0.1:9000"),
                FormField("serial", "Serial Device (Serial mode)", default_port, choices=ports if len(ports) > 1 else []),
                FormField("baud", "Baud Rate (Serial mode)", "115200", choices=["115200", "230400", "460800", "921600"]),
                FormField("ui", "Client Mode", "Interactive FTXUI TUI", choices=["Interactive FTXUI TUI", "Headless Scripted CLI"]),
                FormField("peaks", "Log Peak Batches", "No", choices=["No", "Yes (--log-peaks)"]),
            ],
            submit_label="Launch Test Client",
        )
        if form:
            cli = find_built_binary(hp, "src/server_test_client", "server_test_client")
            if cli:
                cmd = [str(cli)]
                if form["transport"] == "Serial":
                    cmd += ["--serial", form["serial"], "--baud", form["baud"]]
                else:
                    cmd += ["--tcp", form["endpoint"]]
                if form["ui"].startswith("Headless"):
                    cmd.append("--headless")
                if form["peaks"].startswith("Yes"):
                    cmd.append("--log-peaks")
                run_cmd_live(cmd)
                pause_after_command()
    elif k == "ctest_quick":
        recipe_ctest(hp)
        pause_after_command()
    elif k == "ctest_custom":
        avail = [p for p in HOST_PRESETS if not (IS_WINDOWS and ("asan" in p or "tsan" in p))]
        form = tui_form(
            "CTest Suite Options",
            "Select which host preset and test label tier to run.",
            [
                FormField("preset", "Host CMake Preset", hp, choices=avail, help_text="Preset will be built automatically if not yet configured."),
                FormField("scope", "Test Label Filter", "All Tests", choices=["All Tests", "Unit Only (-L unit)", "Integration Only (-L integration)"]),
            ],
            submit_label="Run CTest",
        )
        if form:
            preset = form["preset"]
            if not (REPO_ROOT / "build" / preset / "CTestTestfile.cmake").is_file():
                if not configure_and_build_preset(preset):
                    pause_after_command()
                    return statuses, True
            lbl = "unit" if form["scope"].startswith("Unit") else ("integration" if form["scope"].startswith("Integration") else "")
            recipe_ctest(preset, label=lbl)
            pause_after_command()

    return statuses, True


def render_status_strip(ws: WorkspaceState) -> tuple[str, str]:
    def pill(label: str, ok: bool, opt: bool = False) -> str:
        if ok:
            return c_green(f"● {label}")
        return c_yellow(f"○ {label}") if opt else c_gray(f"○ {label}")

    tools_line = "  Tools:     " + "  ".join([
        pill("CMake", ws.has_cmake),
        pill("C++20", ws.has_cxx),
        pill("ArmGCC", ws.has_arm, opt=True),
        pill("Renode", ws.has_renode),
        pill("SWD", ws.has_flash_tool, opt=True),
        pill("Doxygen", ws.has_docs_tools, opt=True),
    ])
    art_line = "  Artifacts: " + "  ".join([
        pill("server", bool(ws.server_bin)),
        pill("test_client", bool(ws.test_client_bin)),
        pill("unit_tests", bool(ws.unit_tests_bin)),
        pill("front_panel", bool(ws.front_panel_bin)),
        pill("client.elf", bool(ws.client_elf)),
        pill("docs", bool(ws.docs_html), opt=True),
    ])
    return tools_line, art_line


def run_plain_workbench(host_preset: str, fw_preset: str, statuses: list[PrereqStatus]) -> int:
    """Graceful numbered-menu fallback when stdin/stdout is not a TTY or --plain is passed."""
    while True:
        ws = inspect_workspace(host_preset, fw_preset, statuses)
        items = build_workbench_items(ws)
        print()
        print("=" * 78)
        print(f"  VMX Deck — Unified Workbench  [host={host_preset} | fw={fw_preset}]")
        print("=" * 78)
        t_line, a_line = render_status_strip(ws)
        print(t_line)
        print(a_line)
        last_sec = ""
        for idx, it in enumerate(items, 1):
            if it.section != last_sec:
                print(f"\n  {it.section}")
                last_sec = it.section
            mark = "●" if it.enabled else "○"
            tag = f" [{it.badge}]" if it.badge else ""
            print(f"   [{idx:2d}] {mark} {it.label}{tag}")
        print("\n   [ t] Toggle Debug/Release preset   [ 0] Exit")
        try:
            ans = input("\n? Select option [0]: ").strip().lower()
        except (EOFError, KeyboardInterrupt):
            return 0
        if ans in ("", "0", "q", "quit", "exit"):
            return 0
        if ans == "t":
            host_preset, fw_preset = (
                ("host-release", "firmware-release")
                if host_preset == "host-debug"
                else ("host-debug", "firmware-debug")
            )
            continue
        if ans.isdigit():
            i = int(ans) - 1
            if 0 <= i < len(items):
                statuses, _ = execute_workbench_action(items[i], ws, statuses)


def run_tui_workbench(host_preset: str, fw_preset: str, statuses: list[PrereqStatus]) -> int:
    if not Style.tui_enabled:
        return run_plain_workbench(host_preset, fw_preset, statuses)

    cur = 0
    while True:
        ws = inspect_workspace(host_preset, fw_preset, statuses)
        items = build_workbench_items(ws)
        cur = max(0, min(cur, len(items) - 1))

        chosen_item: Optional[WorkbenchItem] = None
        action_shortcut: Optional[str] = None
        scroll_top = 0

        with TuiScreen() as scr:
            while True:
                w, h = term_size()
                box_w = min(w - 2, 108)
                t_line, a_line = render_status_strip(ws)

                header = [
                    " " + c_cyan("=" * box_w),
                    "  " + c_bold("VMX Deck — Unified Build & Launch Workbench")
                    + "   " + c_dim(f"[{host_preset} | {fw_preset}]  ({platform.system()} {ARCH})"),
                    " " + c_cyan("-" * box_w),
                    t_line,
                    a_line,
                    " " + c_cyan("=" * box_w),
                ]

                # Build display rows (section headers + selectable items)
                display_rows: list[tuple[Optional[int], str]] = []
                last_sec = ""
                cur_row_idx = 0
                for idx, it in enumerate(items):
                    if it.section != last_sec:
                        if last_sec:
                            display_rows.append((None, ""))
                        display_rows.append((None, "  " + c_purple(it.section)))
                        last_sec = it.section
                    if idx == cur:
                        cur_row_idx = len(display_rows)

                    badge_txt = f"[{it.badge}]" if it.badge else ""
                    if it.enabled:
                        icon = "◆" if it.kind in ("build", "docs") else "●"
                    else:
                        icon = "○"

                    left_plain = f"    {icon} {it.label}"
                    pad_len = max(2, box_w - len(left_plain) - len(badge_txt) - 2)
                    full_plain = f"{left_plain}{' ' * pad_len}{badge_txt}"
                    if len(full_plain) > box_w:
                        full_plain = clip_plain(full_plain, box_w)

                    if idx == cur:
                        if it.enabled:
                            row_str = " " + Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, full_plain.ljust(box_w))
                        else:
                            row_str = " " + Style.wrap(Style.BG_DIM + Style.GRAY + Style.BOLD, full_plain.ljust(box_w))
                    else:
                        if not it.enabled:
                            row_str = " " + c_gray(full_plain)
                        else:
                            ic_col = c_cyan(icon) if it.kind in ("build", "docs") else c_green(icon)
                            bdg_col = (
                                c_yellow(badge_txt) if it.badge in ("recommended", "missing items")
                                else (c_green(badge_txt) if it.badge.startswith("ready") else c_dim(badge_txt))
                            )
                            row_str = f"     {ic_col} {it.label}{' ' * pad_len}{bdg_col}"

                    display_rows.append((idx, row_str))

                sel_item = items[cur]
                if sel_item.enabled:
                    raw_desc = f"  {sel_item.label} — {sel_item.description}"
                    desc_clipped = clip_plain(raw_desc, box_w)
                    sep_idx = desc_clipped.find(" — ")
                    if sep_idx != -1:
                        desc_line = c_bold(desc_clipped[:sep_idx]) + c_dim(desc_clipped[sep_idx:])
                    else:
                        desc_line = c_bold(desc_clipped)
                else:
                    raw_desc = f"  Grayed out ({sel_item.badge}) — press Enter to build/install missing requirement(s) now."
                    desc_clipped = clip_plain(raw_desc, box_w)
                    sep_idx = desc_clipped.find(" — ")
                    if sep_idx != -1:
                        desc_line = c_yellow(desc_clipped[:sep_idx]) + c_dim(desc_clipped[sep_idx:])
                    else:
                        desc_line = c_yellow(desc_clipped)

                footer = [
                    " " + c_cyan("-" * box_w),
                    desc_line,
                    "  " + c_dim("↑/↓ (k↑ j↓): move | Enter: run | Tab: Debug↔Release | b: build | p: prereqs | q: quit"),
                ]

                avail_rows = max(5, h - len(header) - len(footer) - 1)
                if cur_row_idx < scroll_top:
                    scroll_top = max(0, cur_row_idx - 1)
                elif cur_row_idx >= scroll_top + avail_rows:
                    scroll_top = cur_row_idx - avail_rows + 2
                max_scroll = max(0, len(display_rows) - avail_rows)
                scroll_top = max(0, min(scroll_top, max_scroll))
                visible_slice = [r for _, r in display_rows[scroll_top : scroll_top + avail_rows]]

                if max_scroll > 0:
                    up_ind = "▲" if scroll_top > 0 else " "
                    dn_ind = "▼" if scroll_top < max_scroll else " "
                    footer[0] = " " + c_cyan("-" * (box_w - 14)) + c_dim(f" [scroll {up_ind}/{dn_ind}] ")

                scr.render(header + visible_slice + footer)

                k = read_key()
                if k in ("UP", "k"):
                    cur = (cur - 1) % len(items)
                elif k in ("DOWN", "j"):
                    cur = (cur + 1) % len(items)
                elif k == "HOME":
                    cur = 0
                elif k == "END":
                    cur = len(items) - 1
                elif k == "PGUP":
                    cur = max(0, cur - 5)
                elif k == "PGDN":
                    cur = min(len(items) - 1, cur + 5)
                elif k == "TAB":
                    host_preset, fw_preset = (
                        ("host-release", "firmware-release")
                        if host_preset == "host-debug"
                        else ("host-debug", "firmware-debug")
                    )
                    ws = inspect_workspace(host_preset, fw_preset, statuses)
                    items = build_workbench_items(ws)
                elif k in ("b", "B"):
                    action_shortcut = "build_checklist"
                    break
                elif k in ("p", "P"):
                    action_shortcut = "prereqs"
                    break
                elif k == "ENTER":
                    chosen_item = items[cur]
                    break
                elif k in ("q", "Q", "ESC", "CTRL_C"):
                    return 0

        # Alternate screen is now cleanly exited before running builds/tools/sub-TUIs!
        if action_shortcut == "build_checklist":
            interactive_build_checklist(ws)
        elif action_shortcut == "prereqs":
            statuses = interactive_prereq_manager(statuses)
        elif chosen_item is not None:
            statuses, _ = execute_workbench_action(chosen_item, ws, statuses)


# ==============================================================================
# Direct CLI Named Recipes & Entry Point
# ==============================================================================

NAMED_RECIPES: dict[str, tuple[str, Callable[[str, str], int]]] = {
    "emu-mock":           ("Full-ELF Renode Emulator + SDL2 Front Panel (Mock Mixer)",      lambda hp, fp: recipe_renode_gui(hp, fp, "mock")),
    "emu-live":           ("Full-ELF Renode Emulator + SDL2 Front Panel (Live OS Audio)",   lambda hp, fp: recipe_renode_gui(hp, fp, "live")),
    "e2e":                ("Headless 7-Check Full-ELF Renode E2E Test Suite",               lambda hp, fp: recipe_renode_e2e(hp, fp)),
    "flash":              ("Flash client.elf via SWD (Auto-Detect ST-Link / CMSIS-DAP)",   lambda hp, fp: recipe_flash_firmware(fp, probe="auto-openocd")),
    "flash-dfu":          ("Flash client.elf via STM32 USB-C DFU Bootloader (dfu-util)",    lambda hp, fp: recipe_flash_firmware(fp, probe="dfu-util")),
    "debug-uart":         ("Stream STM32F411CE debug logs from Mini Debugger USART1",       lambda hp, fp: recipe_debug_uart(hp)),
    "paired-tcp-mock":    ("Paired Server (Mock Mixer) + Interactive TUI over TCP",         lambda hp, fp: recipe_paired_tcp(hp, mock_mixer=True, headless=False)),
    "paired-tcp-live":    ("Paired Server (Live OS Audio) + Interactive TUI over TCP",      lambda hp, fp: recipe_paired_tcp(hp, mock_mixer=False, headless=False)),
    "paired-serial-mock": ("Paired Server (Mock Mixer) + Interactive TUI over Serial PTY",  lambda hp, fp: recipe_paired_serial_pty(hp, mock_mixer=True, headless=False)),
    "paired-serial-live": ("Paired Server (Live OS Audio) + Interactive TUI over Serial PTY", lambda hp, fp: recipe_paired_serial_pty(hp, mock_mixer=False, headless=False)),
    "ctest":              ("Run Host CTest Suite (all unit & integration tests)",           lambda hp, fp: recipe_ctest(hp)),
    "docs":               ("Build Strict Doxygen HTML Documentation (no C++ build needed)", lambda hp, fp: recipe_doxygen(open_browser=False)),
    "format-check":       ("Check C/C++ formatting against .clang-format (dry-run)",        lambda hp, fp: recipe_format(check_only=True)),
    "format":             ("Auto-format all C/C++ sources & headers in-place",              lambda hp, fp: recipe_format(check_only=False)),
    "lint":               ("Run strict clang-tidy linter on C++20 and portable C11 libs",   lambda hp, fp: recipe_lint(hp)),
    "web-test":           ("Build the C libraries to WebAssembly and run their tests in Node", lambda hp, fp: recipe_web_test()),
    "web-mixer":          ("Serve the web mixer page on the local network, port 8080 (Mock Mixer)", lambda hp, fp: recipe_web_mixer(hp, mock_mixer=True)),
    "web-mixer-live":     ("Serve the web mixer page on the local network, port 8080 (Live OS Audio)", lambda hp, fp: recipe_web_mixer(hp, mock_mixer=False)),
    "macos-app":          ("Build, bundle and sign the macOS menu bar app (VMX Deck.app)", lambda hp, fp: recipe_macos_app()),
    "macos-app-open":     ("Build, bundle and sign VMX Deck.app, then open it",            lambda hp, fp: recipe_macos_app(open_app=True)),
    "macos-test":         ("Build the app SDK and run the macOS app's Swift tests",         lambda hp, fp: recipe_macos_test()),
    "windows-app":        ("Build the C++/CLI bridge and publish the Windows tray app (VmxDeckMixer.exe)", lambda hp, fp: recipe_windows_app()),
    "windows-app-open":   ("Build the Windows tray app if needed, then start it",           lambda hp, fp: recipe_windows_app(open_app=True)),
    "windows-app-mock":   ("Build the Windows tray app if needed, then start it on the mock mixer", lambda hp, fp: recipe_windows_app(open_app=True, mock_mixer=True)),
    "windows-test":       ("Build the bridge and run the Windows app's C# tests (xUnit)",   lambda hp, fp: recipe_windows_test()),
    "check-media":        ("Check README demo GIF freshness against docs/.media-manifest.json", lambda hp, fp: recipe_media_check()),
    "refresh-media":      ("Re-capture all README demo GIFs from live top-of-tree binaries",    lambda hp, fp: recipe_media_refresh()),
}


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(
        description="VMX Deck — All-in-one prerequisite bootstrapper, unified CMake builder, and keyboard TUI workbench.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=(
            "Examples:\n"
            "  python3 vmxdeck.py                         # Open unified TUI workbench (checks missing prereqs first)\n"
            "  python3 vmxdeck.py --check                 # Print prerequisite table and exit\n"
            "  python3 vmxdeck.py --build standard        # Build host-debug + firmware-debug and exit\n"
            "  python3 vmxdeck.py --run docs              # Build Doxygen HTML directly (independent of C++ builds)\n"
            "  python3 vmxdeck.py --run e2e               # Run headless 7-check full-ELF Renode E2E suite\n"
            "  python3 vmxdeck.py --run emu-mock          # Launch Renode + SDL2 front panel directly\n"
            "  python3 vmxdeck.py --build apps            # Build the web .wasm and this platform's app SDK preset\n"
            "  python3 vmxdeck.py --run web-mixer         # Serve the phone/tablet web mixer on port 8080 (mock mixer)\n"
            "  python3 vmxdeck.py --run macos-app-open    # Build, sign and open the macOS menu bar app\n"
            "  python3 vmxdeck.py --run windows-app-open  # Build and start the Windows tray app\n"
            "  python3 vmxdeck.py --plain                 # Force plain numbered-menu mode (no alternate-screen TUI)\n"
        ),
    )
    p.add_argument("--check", action="store_true", help="Check prerequisites and exit")
    p.add_argument("--build", nargs="?", const="standard", metavar="BUNDLE",
                   help="Build preset bundle (standard, all, everything, host, firmware, apps, or comma list) and exit")
    p.add_argument("--menu", action="store_true", help="Open unified workbench directly (skip startup missing-prereq screen)")
    p.add_argument("--run", metavar="RECIPE", help="Run a named recipe directly (see --list-recipes)")
    p.add_argument("--list-recipes", action="store_true", help="List all named recipes for --run")
    p.add_argument("--host-preset", default="host-debug", choices=HOST_PRESETS, help="Active host CMake preset (default: host-debug)")
    p.add_argument("--firmware-preset", default="firmware-debug", choices=FIRMWARE_PRESETS, help="Active firmware CMake preset (default: firmware-debug)")
    p.add_argument("--skip-install", action="store_true", help="Skip startup prerequisite installer prompt")
    p.add_argument("--yes", "-y", action="store_true", help="Auto-confirm prerequisite installation prompts")
    p.add_argument("--plain", action="store_true", help="Disable keyboard TUI and use plain numbered prompts")
    p.add_argument("--no-color", action="store_true", help="Disable ANSI terminal colors")
    return p.parse_args()


def main() -> int:
    args = parse_args()
    Style.init(no_color=args.no_color, plain=args.plain)

    if args.list_recipes:
        print("Available named recipes for `python3 vmxdeck.py --run <recipe>`:\n")
        for key, (desc, _) in NAMED_RECIPES.items():
            print(f"  {key:<20} {desc}")
        return 0

    if args.run:
        if args.run not in NAMED_RECIPES:
            print(c_red(f"Unknown recipe `{args.run}`. Use --list-recipes to see valid names."))
            return 2
        _, fn = NAMED_RECIPES[args.run]
        return fn(args.host_preset, args.firmware_preset)

    statuses = check_all_prereqs()

    if args.check:
        print(f"\nVMX Deck — Prerequisites ({platform.system()} {platform.release()} / {ARCH})")
        print_prereq_table(statuses)
        missing_core = [s for s in statuses if not s.found and s.category == "core"]
        return 1 if missing_core else 0

    # Only interrupt startup with the prerequisite installer if a non-optional tool is actually missing.
    missing_non_opt = [s for s in statuses if not s.found and s.category != "optional"]
    if missing_non_opt and not args.menu and not args.skip_install:
        statuses = interactive_prereq_manager(statuses, auto_yes=args.yes)

    if args.build is not None:
        presets = resolve_build_bundle(args.build)
        all_ok = all(configure_and_build_preset(p) for p in presets)
        return 0 if all_ok else 1

    return run_tui_workbench(args.host_preset, args.firmware_preset, statuses)


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    raise SystemExit(main())
