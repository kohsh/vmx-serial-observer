#!/usr/bin/env python3
"""
VMX Serial Observer (vso.py) — All-in-One Bootstrap, Build & Interactive Launcher.

Single-handedly guides you through:
  1. Checking & automatically installing platform prerequisites (macOS, Linux, Windows)
  2. Configuring & building host (C++20) and STM32F411CE firmware (C11/FreeRTOS) presets
  3. Launching interactive recipes:
       - Full-ELF STM32F411CE Renode emulator + SDL2 Virtual Front Panel (mock / live / attach)
       - Headless 7-check Full-ELF Renode E2E verification suite
       - Paired host `server` + `server_test_client` over TCP or bridged POSIX Serial PTY
       - Standalone `server` & `server_test_client` (TCP / physical Serial / headless / TUI)
       - Host CTest suites (Debug, Release, ASan, TSan) & Doxygen HTML documentation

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
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Optional

REPO_ROOT = Path(__file__).resolve().parent
RENODE_VERSION = "1.17.1"
RENODE_PORTABLE_DIR = REPO_ROOT / ".renode-portable"

IS_MACOS = sys.platform == "darwin"
IS_LINUX = sys.platform.startswith("linux")
IS_WINDOWS = os.name == "nt"
ARCH = platform.machine().lower()


# ==============================================================================
# Terminal Styling & Prompt Helpers
# ==============================================================================

class Style:
    enabled: bool = True

    RESET  = "\033[0m"
    BOLD   = "\033[1m"
    DIM    = "\033[2m"
    RED    = "\033[31m"
    GREEN  = "\033[32m"
    YELLOW = "\033[33m"
    BLUE   = "\033[34m"
    PURPLE = "\033[35m"
    CYAN   = "\033[36m"

    @classmethod
    def init(cls, no_color: bool = False) -> None:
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


def c_bold(t: str) -> str:   return Style.wrap(Style.BOLD, t)
def c_dim(t: str) -> str:    return Style.wrap(Style.DIM, t)
def c_red(t: str) -> str:    return Style.wrap(Style.RED + Style.BOLD, t)
def c_green(t: str) -> str:  return Style.wrap(Style.GREEN + Style.BOLD, t)
def c_yellow(t: str) -> str: return Style.wrap(Style.YELLOW + Style.BOLD, t)
def c_cyan(t: str) -> str:   return Style.wrap(Style.CYAN + Style.BOLD, t)
def c_purple(t: str) -> str: return Style.wrap(Style.PURPLE + Style.BOLD, t)


def banner(title: str, subtitle: str = "") -> None:
    width = 76
    print()
    print(c_cyan("=" * width))
    print(c_bold(f"  {title}"))
    if subtitle:
        print(c_dim(f"  {subtitle}"))
    print(c_cyan("=" * width))


def section(title: str) -> None:
    print()
    print(c_bold(f"--- {title} ---"))


def prompt_str(question: str, default: str = "") -> str:
    suffix = f" [{default}]" if default else ""
    try:
        ans = input(f"{c_cyan('?')} {question}{suffix}: ").strip()
    except (EOFError, KeyboardInterrupt):
        print()
        return default
    return ans if ans else default


def prompt_yes_no(question: str, default: bool = True, auto_yes: bool = False) -> bool:
    if auto_yes:
        print(f"{c_cyan('?')} {question} -> {c_green('yes')} (--yes)")
        return True
    hint = "Y/n" if default else "y/N"
    try:
        ans = input(f"{c_cyan('?')} {question} [{hint}]: ").strip().lower()
    except (EOFError, KeyboardInterrupt):
        print()
        return False
    if not ans:
        return default
    return ans in ("y", "yes")


def pause_for_enter() -> None:
    if sys.stdin.isatty():
        try:
            input(c_dim("\nPress Enter to return to the menu..."))
        except (EOFError, KeyboardInterrupt):
            print()


# ==============================================================================
# Environment & Tool Discovery
# ==============================================================================

@dataclass
class PrereqStatus:
    key: str
    name: str
    category: str       # "core", "firmware", "emulation", "optional"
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
    """Returns (arm_none_eabi_gcc_path, stm32_toolchain_root_for_cmake)."""
    gcc = shutil.which("arm-none-eabi-gcc")
    if gcc:
        p = Path(gcc).resolve()
        # Usually <root>/bin/arm-none-eabi-gcc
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
        candidates += [
            r"C:\Program Files\Renode\bin\Renode.exe",
        ]
    for c in candidates:
        if c and Path(c).is_file():
            return c
    return None


def find_sdl2() -> tuple[bool, str]:
    if IS_MACOS:
        prefix = find_brew_prefix()
        if prefix:
            for rel in ("opt/sdl2", "opt/sdl2-compat", "include/SDL2"):
                p = Path(prefix) / rel
                if p.exists():
                    return True, str(p)
    pkg = shutil.which("pkg-config")
    if pkg:
        res = subprocess.run([pkg, "--modversion", "sdl2"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        if res.returncode == 0 and res.stdout.strip():
            return True, f"pkg-config sdl2 {res.stdout.strip()}"
    for inc in ("/usr/include/SDL2/SDL.h", "/usr/local/include/SDL2/SDL.h"):
        if Path(inc).exists():
            return True, str(Path(inc).parent)
    if IS_WINDOWS and os.environ.get("SDL2_DIR"):
        return True, os.environ["SDL2_DIR"]
    return False, ""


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
                    [str(vswhere), "-latest", "-property", "displayName"],
                    text=True,
                    timeout=5,
                ).strip()
                if out:
                    return str(vswhere), out
            except Exception:
                pass
    return None, ""


def detect_linux_pkg_manager() -> Optional[str]:
    if not IS_LINUX:
        return None
    for mgr in ("apt-get", "dnf", "pacman"):
        if shutil.which(mgr):
            return mgr
    return None


def check_all_prereqs() -> list[PrereqStatus]:
    results: list[PrereqStatus] = []

    # 1. Git
    git_p = shutil.which("git")
    results.append(PrereqStatus(
        "git", "Git", "core", bool(git_p),
        path=git_p or "", version=cmd_version([git_p, "--version"]) if git_p else "",
    ))

    # 2. CMake (>= 3.21)
    cmake_p = shutil.which("cmake")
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

    # 3. C++20 Compiler
    cxx_p, cxx_ver = find_cxx_compiler()
    results.append(PrereqStatus(
        "cxx", "C++20 Compiler", "core", bool(cxx_p),
        path=cxx_p or "", version=cxx_ver,
    ))

    # 4. Arm GNU Toolchain
    arm_gcc, arm_root = find_arm_toolchain()
    results.append(PrereqStatus(
        "arm_gcc", "Arm GNU Toolchain (arm-none-eabi-gcc)", "firmware", bool(arm_gcc),
        path=arm_gcc or "",
        version=cmd_version([arm_gcc, "--version"]) if arm_gcc else "",
        note=f"STM32_TOOLCHAIN_PATH={arm_root}" if (arm_root and not shutil.which("arm-none-eabi-gcc")) else "",
    ))

    # 5. Renode
    renode_p = find_renode()
    results.append(PrereqStatus(
        "renode", f"Renode (v{RENODE_VERSION} full-ELF STM32 emu)", "emulation", bool(renode_p),
        path=renode_p or "",
        version=cmd_version([renode_p, "--version"]) if renode_p else "",
    ))

    # 6. SDL2
    sdl_ok, sdl_info = find_sdl2()
    results.append(PrereqStatus(
        "sdl2", "SDL2 (virtual front-panel GUI)", "emulation", sdl_ok,
        path=sdl_info,
        note="" if sdl_ok else "GUI skipped without SDL2 (headless E2E & unit tests still run)",
    ))

    # 7. Doxygen & Graphviz (optional)
    dox_p = shutil.which("doxygen")
    if not dox_p and IS_MACOS and Path("/opt/homebrew/bin/doxygen").exists():
        dox_p = "/opt/homebrew/bin/doxygen"
    dot_p = shutil.which("dot")
    if not dot_p and IS_MACOS and Path("/opt/homebrew/bin/dot").exists():
        dot_p = "/opt/homebrew/bin/dot"
    results.append(PrereqStatus(
        "docs", "Doxygen + Graphviz (HTML docs)", "optional", bool(dox_p and dot_p),
        path=dox_p or "",
        version=(f"doxygen {cmd_version([dox_p, '--version'])}" if dox_p else "missing doxygen")
                + (", graphviz OK" if dot_p else ", missing dot"),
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
    """Ensure local portable Renode, Homebrew, and Arm toolchain are visible to child tools."""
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
    arm_gcc, _ = find_arm_toolchain()
    if arm_gcc:
        extra_paths.append(str(Path(arm_gcc).parent))

    if extra_paths:
        sep = os.pathsep
        env["PATH"] = sep.join(extra_paths) + sep + env.get("PATH", "")
    return env


# ==============================================================================
# Step 1: Platform-Specific Prerequisite Installer
# ==============================================================================

def download_file(url: str, dst: Path, label: str) -> None:
    print(f"  Downloading {c_bold(label)}...")
    print(f"  {c_dim(url)}")

    def reporthook(blocks: int, block_size: int, total_size: int) -> None:
        if total_size > 0:
            done = min(blocks * block_size, total_size)
            pct = int(done * 100 / total_size)
            mb_done = done / (1024 * 1024)
            mb_tot = total_size / (1024 * 1024)
            sys.stdout.write(f"\r  Progress: {pct:3d}% ({mb_done:.1f} / {mb_tot:.1f} MB)")
            sys.stdout.flush()

    urllib.request.urlretrieve(url, dst, reporthook=reporthook)
    print()


def install_renode_portable() -> bool:
    """Pull self-contained Renode portable release into .renode-portable/ (Linux/Windows) or brew/DMG (macOS)."""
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
                members = tf.getmembers()
                # Strip top-level folder so .renode-portable/renode is deterministic
                for m in members:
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
            # Flatten single top-level directory if present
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


def run_cmd_live(cmd: list[str], cwd: Path = REPO_ROOT, env: Optional[dict[str, str]] = None) -> int:
    print(c_dim(f"  $ {' '.join(cmd)}"))
    return subprocess.run(cmd, cwd=cwd, env=env).returncode


def install_missing_prereqs(statuses: list[PrereqStatus], auto_yes: bool = False) -> list[PrereqStatus]:
    missing_req = [s for s in statuses if not s.found and s.category != "optional"]
    missing_opt = [s for s in statuses if not s.found and s.category == "optional"]

    if not missing_req and not missing_opt:
        print(c_green("\n  All prerequisites (core, firmware, emulation, docs) are ready!"))
        return statuses

    to_install: list[PrereqStatus] = list(missing_req)
    if missing_opt:
        opt_names = ", ".join(s.name for s in missing_opt)
        if prompt_yes_no(f"Also install optional tools ({opt_names})?", default=False, auto_yes=auto_yes):
            to_install.extend(missing_opt)

    if not to_install:
        return statuses

    keys = {s.key for s in to_install}
    print("\n  Missing items selected for installation:")
    for s in to_install:
        print(f"    - {s.name}")

    if not prompt_yes_no("Proceed with platform-specific installation?", default=True, auto_yes=auto_yes):
        print(c_yellow("  Skipping prerequisite installation."))
        return statuses

    if IS_MACOS:
        if "cxx" in keys:
            print(c_yellow("  Triggering Xcode Command Line Tools installer (follow the macOS dialog)..."))
            run_cmd_live(["xcode-select", "--install"])
        brew = shutil.which("brew")
        if not brew:
            print(c_yellow("  Homebrew not found. Installing Homebrew..."))
            run_cmd_live([
                "/bin/bash", "-c",
                "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)",
            ])
            prefix = find_brew_prefix()
            brew = str(Path(prefix) / "bin" / "brew") if prefix else shutil.which("brew")

        if brew:
            formulae: list[str] = []
            casks: list[str] = []
            if "git" in keys:     formulae.append("git")
            if "cmake" in keys:   formulae.append("cmake")
            if "sdl2" in keys:    formulae.append("sdl2")
            if "docs" in keys:    formulae += ["doxygen", "graphviz"]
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
            if "sdl2" in keys:    pkgs.append("libsdl2-dev")
            if "docs" in keys:    pkgs += ["doxygen", "graphviz"]
            if pkgs:
                run_cmd_live(["sudo", "apt-get", "update"])
                run_cmd_live(["sudo", "apt-get", "install", "-y", *pkgs])
        elif mgr == "dnf":
            if "git" in keys:     pkgs.append("git")
            if "cmake" in keys:   pkgs.append("cmake")
            if "cxx" in keys:     pkgs += ["gcc-c++", "make"]
            if "arm_gcc" in keys: pkgs += ["arm-none-eabi-gcc-cs", "arm-none-eabi-newlib"]
            if "sdl2" in keys:    pkgs.append("SDL2-devel")
            if "docs" in keys:    pkgs += ["doxygen", "graphviz"]
            if pkgs:
                run_cmd_live(["sudo", "dnf", "install", "-y", *pkgs])
        elif mgr == "pacman":
            if "git" in keys:     pkgs.append("git")
            if "cmake" in keys:   pkgs.append("cmake")
            if "cxx" in keys:     pkgs.append("base-devel")
            if "arm_gcc" in keys: pkgs += ["arm-none-eabi-gcc", "arm-none-eabi-newlib"]
            if "sdl2" in keys:    pkgs.append("sdl2")
            if "docs" in keys:    pkgs += ["doxygen", "graphviz"]
            if pkgs:
                run_cmd_live(["sudo", "pacman", "-S", "--needed", "--noconfirm", *pkgs])
        else:
            print(c_yellow("  Unrecognized Linux package manager; install system packages manually."))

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
                "docs": "DimitriVanHeesch.Doxygen",
            }
            for k, pkg_id in wg_map.items():
                if k in keys:
                    run_cmd_live([winget, "install", "--id", pkg_id, "-e", "--accept-source-agreements", "--accept-package-agreements"])
            if "docs" in keys:
                run_cmd_live([winget, "install", "--id", "Graphviz.Graphviz", "-e", "--accept-source-agreements", "--accept-package-agreements"])
        elif choco:
            choco_map = {"git": "git", "cmake": "cmake", "arm_gcc": "gcc-arm-embedded", "docs": "doxygen.install"}
            for k, pkg in choco_map.items():
                if k in keys:
                    run_cmd_live([choco, "install", "-y", pkg])
        else:
            print(c_yellow("  Neither winget nor choco found; please install CMake / Arm GNU Toolchain manually."))

        if "sdl2" in keys:
            print(c_yellow("  Tip (Windows SDL2): install via `vcpkg install sdl2` and pass -DCMAKE_TOOLCHAIN_FILE=... (optional for GUI)."))
        if "renode" in keys:
            install_renode_portable()

    print("\n  Re-checking prerequisites after install...")
    refreshed = check_all_prereqs()
    print_prereq_table(refreshed)
    return refreshed


# ==============================================================================
# Step 2: CMake Multi-Preset Build Orchestrator
# ==============================================================================

HOST_PRESETS = ["host-debug", "host-release", "host-asan", "host-tsan"]
FIRMWARE_PRESETS = ["firmware-debug", "firmware-release"]


def find_built_binary(preset: str, rel_dir: str, name: str) -> Optional[Path]:
    base = REPO_ROOT / "build" / preset / rel_dir
    exe_names = [f"{name}.exe", name] if IS_WINDOWS else [name]
    search_dirs = [base, base / "Debug", base / "Release", base / "RelWithDebInfo"]
    for d in search_dirs:
        for en in exe_names:
            cand = d / en
            if cand.is_file():
                return cand
    return None


def configure_and_build_preset(preset: str) -> bool:
    section(f"Building CMake Preset: {preset}")
    env = build_child_env()
    cfg_cmd = ["cmake", "--preset", preset]

    if preset.startswith("host-") and IS_MACOS:
        prefix = find_brew_prefix()
        if prefix:
            cfg_cmd.append(f"-DCMAKE_PREFIX_PATH={prefix}")

    if preset.startswith("firmware-"):
        _, arm_root = find_arm_toolchain()
        if arm_root and not shutil.which("arm-none-eabi-gcc"):
            cfg_cmd.append(f"-DSTM32_TOOLCHAIN_PATH={arm_root}")

    if run_cmd_live(cfg_cmd, env=env) != 0:
        print(c_red(f"  Configure failed for {preset}"))
        return False

    bld_cmd = ["cmake", "--build", "--preset", preset, "--parallel"]
    if run_cmd_live(bld_cmd, env=env) != 0:
        print(c_red(f"  Build failed for {preset}"))
        return False

    print(c_green(f"  Successfully built {preset}!"))
    return True


def print_artifact_summary(host_preset: str, fw_preset: str) -> None:
    section(f"Built Artifacts Summary ({host_preset} / {fw_preset})")
    artifacts = [
        ("Host Server",              find_built_binary(host_preset, "src/server", "server")),
        ("Server Test Client",       find_built_binary(host_preset, "src/server_test_client", "server_test_client")),
        ("Unit Test Runner",         find_built_binary(host_preset, "tests", "vso_unit_tests")),
        ("Virtual Front-Panel GUI",  find_built_binary(host_preset, "src/client_front_panel_sim", "client_front_panel_sim")),
        ("STM32F411CE Firmware ELF", find_built_binary(fw_preset,   "src/client", "client.elf")),
    ]
    for label, path in artifacts:
        if path and path.exists():
            kb = path.stat().st_size / 1024.0
            rel = path.relative_to(REPO_ROOT)
            print(f"  {c_green('[READY]')} {label:<26} {rel}  ({kb:.1f} KB)")
        else:
            print(f"  {c_dim('[  -  ]')} {label:<26} {c_dim('not built')}")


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
    return [p.strip() for p in bundle.split(",") if p.strip()]


def interactive_build_wizard(statuses: list[PrereqStatus]) -> tuple[str, str]:
    banner("Step 2/3 — Build Project (Host & STM32F411CE Firmware)", "Select which CMake presets to configure and compile.")
    has_arm = any(s.key == "arm_gcc" and s.found for s in statuses)

    print("  [1] Standard Full Stack (Recommended) : host-debug + firmware-debug")
    print("  [2] Debug + Release (Host & Firmware) : host-debug, host-release, firmware-debug, firmware-release")
    if not IS_WINDOWS:
        print("  [3] Everything (+ ASan & TSan)        : all 4 host presets + both firmware presets")
    print("  [4] Host Only                         : host-debug")
    print("  [5] Firmware Only (STM32F411CE)       : firmware-debug")
    print("  [6] Custom preset list")
    print("  [0] Skip build (use existing artifacts in build/)")
    if not has_arm:
        print(c_yellow("\n  Note: arm-none-eabi-gcc is not installed; firmware presets will fail unless installed."))

    default_choice = "1" if has_arm else "4"
    choice = prompt_str("Choose build option", default_choice)

    presets: list[str] = []
    if choice == "0":
        return "host-debug", "firmware-debug"
    elif choice == "1":
        presets = resolve_build_bundle("standard")
    elif choice == "2":
        presets = resolve_build_bundle("all")
    elif choice == "3" and not IS_WINDOWS:
        presets = resolve_build_bundle("everything")
    elif choice == "4":
        presets = resolve_build_bundle("host")
    elif choice == "5":
        presets = resolve_build_bundle("firmware")
    elif choice == "6":
        avail = ", ".join(HOST_PRESETS + FIRMWARE_PRESETS)
        raw = prompt_str(f"Enter comma-separated presets ({avail})", "host-debug,firmware-debug")
        presets = resolve_build_bundle(raw)
    else:
        presets = resolve_build_bundle("standard")

    ok_presets: list[str] = []
    for p in presets:
        if configure_and_build_preset(p):
            ok_presets.append(p)

    host_p = next((p for p in ok_presets if p.startswith("host-")), "host-debug")
    fw_p = next((p for p in ok_presets if p.startswith("firmware-")), "firmware-debug")
    print_artifact_summary(host_p, fw_p)
    return host_p, fw_p


# ==============================================================================
# Step 3: Launcher Recipes & Helpers (TCP, Serial PTY, Renode, CTest, Docs)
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
    ports: list[str] = []
    if IS_MACOS:
        ports = sorted(glob.glob("/dev/cu.usb*") + glob.glob("/dev/cu.SLAB*") + glob.glob("/dev/cu.wch*"))
    elif IS_LINUX:
        ports = sorted(glob.glob("/dev/ttyUSB*") + glob.glob("/dev/ttyACM*"))
    elif IS_WINDOWS:
        ports = [f"COM{i}" for i in range(1, 13)]
    return ports


class PosixPtyBridge:
    """Pure-Python bidirectional POSIX PTY pair (no external `socat` required!)."""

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


def require_binary(preset: str, rel_dir: str, name: str, auto_build: bool = True) -> Optional[Path]:
    p = find_built_binary(preset, rel_dir, name)
    if p is not None:
        return p
    print(c_yellow(f"  Binary `{name}` not found in preset `{preset}`."))
    if auto_build and prompt_yes_no(f"Build `{preset}` now?", default=True):
        if configure_and_build_preset(preset):
            return find_built_binary(preset, rel_dir, name)
    return None


def recipe_renode_gui(host_preset: str, fw_preset: str, mode: str) -> int:
    """mode: 'mock', 'live', or 'attach'."""
    if not find_renode():
        print(c_red("  Renode is not installed. Run prerequisite setup first!"))
        return 1

    elf = require_binary(fw_preset, "src/client", "client.elf")
    panel = require_binary(host_preset, "src/client_front_panel_sim", "client_front_panel_sim")
    if not elf or not panel:
        print(c_red("  Missing client.elf or client_front_panel_sim (ensure SDL2 is installed for the GUI)."))
        return 1

    cmd = [sys.executable, str(REPO_ROOT / "sim/run_emulator.py"), "--elf", str(elf), "--panel", str(panel)]

    if mode == "attach":
        port = prompt_str("Existing server TCP port on 127.0.0.1", "9000")
        cmd += ["--no-server", "--server-port", port]
    else:
        srv = require_binary(host_preset, "src/server", "server")
        if not srv:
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


def recipe_renode_e2e(host_preset: str, fw_preset: str, interactive: bool = True) -> int:
    if not find_renode():
        print(c_red("  Renode is not installed. Run prerequisite setup first!"))
        return 1
    elf = require_binary(fw_preset, "src/client", "client.elf")
    srv = require_binary(host_preset, "src/server", "server")
    if not elf or not srv:
        return 1
    cmd = [sys.executable, str(REPO_ROOT / "sim/renode/run_e2e.py"), "--elf", str(elf), "--server", str(srv)]
    if interactive:
        cap = prompt_str("Optional directory to save 5-mode PPM captures (leave empty to skip)", "")
        if cap:
            cmd += ["--capture-dir", cap]
    return run_cmd_live(cmd, env=build_child_env())


def recipe_paired_tcp(host_preset: str, mock_mixer: bool, headless: bool = False) -> int:
    srv = require_binary(host_preset, "src/server", "server")
    cli = require_binary(host_preset, "src/server_test_client", "server_test_client")
    if not srv or not cli:
        return 1

    port = find_free_tcp_port()
    srv_log_path = Path(tempfile.gettempdir()) / f"vso_server_{port}.log"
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
        print(c_yellow("  POSIX PTY serial pairing is available on macOS/Linux. On Windows, use com0com + Standalone recipes [9]/[10]."))
        return 1
    srv = require_binary(host_preset, "src/server", "server")
    cli = require_binary(host_preset, "src/server_test_client", "server_test_client")
    if not srv or not cli:
        return 1

    bridge = PosixPtyBridge()
    bridge.start()
    srv_log_path = Path(tempfile.gettempdir()) / f"vso_server_pty_{os.getpid()}.log"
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


def recipe_standalone_server(host_preset: str) -> int:
    srv = require_binary(host_preset, "src/server", "server")
    if not srv:
        return 1
    mode = prompt_str("Transport mode (tcp / serial)", "tcp").lower()
    cmd = [str(srv)]
    if mode == "serial":
        detected = list_serial_ports()
        if detected:
            print(f"  Detected serial ports: {', '.join(detected)}")
        port = prompt_str("Serial device path", detected[0] if detected else ("COM3" if IS_WINDOWS else "/dev/cu.usbserial-0001"))
        baud = prompt_str("Baud rate", "115200")
        cmd += ["--serial", port, "--baud", baud]
    else:
        bind = prompt_str("Bind IP", "127.0.0.1")
        port = prompt_str("TCP port", "9000")
        cmd += ["--tcp", port, "--bind", bind]

    if prompt_yes_no("Use synthetic --mock-mixer instead of live OS audio?", default=IS_LINUX):
        cmd.append("--mock-mixer")
    if prompt_yes_no("Enable verbose (-v) vmx debug logging?", default=False):
        cmd.append("-v")

    print(c_dim("  Press Ctrl-C to stop server."))
    try:
        return run_cmd_live(cmd)
    except KeyboardInterrupt:
        return 0


def recipe_standalone_test_client(host_preset: str) -> int:
    cli = require_binary(host_preset, "src/server_test_client", "server_test_client")
    if not cli:
        return 1
    mode = prompt_str("Transport mode (tcp / serial)", "tcp").lower()
    cmd = [str(cli)]
    if mode == "serial":
        detected = list_serial_ports()
        if detected:
            print(f"  Detected serial ports: {', '.join(detected)}")
        port = prompt_str("Serial device path", detected[0] if detected else ("COM4" if IS_WINDOWS else "/dev/cu.usbserial-0002"))
        baud = prompt_str("Baud rate", "115200")
        cmd += ["--serial", port, "--baud", baud]
    else:
        endpoint = prompt_str("Server host:port", "127.0.0.1:9000")
        cmd += ["--tcp", endpoint]

    if prompt_yes_no("Run in --headless scripted mode instead of FTXUI?", default=False):
        cmd.append("--headless")
    if prompt_yes_no("Log periodic peak frames (--log-peaks)?", default=False):
        cmd.append("--log-peaks")
    return run_cmd_live(cmd)


def recipe_ctest(host_preset: str, interactive: bool = True) -> int:
    preset = host_preset
    label = ""
    if interactive:
        avail = [p for p in HOST_PRESETS if not (IS_WINDOWS and ("asan" in p or "tsan" in p))]
        preset = prompt_str(f"CTest preset ({'/'.join(avail)})", host_preset)
        if not (REPO_ROOT / "build" / preset / "CTestTestfile.cmake").exists():
            if prompt_yes_no(f"Preset `{preset}` is not built yet. Build it now?", default=True):
                if not configure_and_build_preset(preset):
                    return 1
        scope = prompt_str("Filter label (all / unit / integration)", "all").lower()
        if scope in ("unit", "integration"):
            label = scope
    cmd = ["ctest", "--preset", preset, "--output-on-failure"]
    if label:
        cmd += ["-L", label]
    return run_cmd_live(cmd, env=build_child_env())


def recipe_doxygen(open_browser: bool = True) -> int:
    env = build_child_env()
    dox = shutil.which("doxygen", path=env.get("PATH"))
    dot = shutil.which("dot", path=env.get("PATH"))
    if not dox or not dot:
        print(c_red("  Doxygen and/or Graphviz (dot) not found. Install optional docs tools via [14]."))
        return 1

    docs_dir = REPO_ROOT / "build/docs"
    if docs_dir.exists():
        shutil.rmtree(docs_dir)
    docs_dir.mkdir(parents=True, exist_ok=True)

    md_lines = (REPO_ROOT / "docs/testing_strategy.md").read_text(encoding="utf-8").splitlines(keepends=True)
    body = "".join(md_lines[1:] if md_lines and md_lines[0].startswith("# ") else md_lines).lstrip()
    (docs_dir / "testing_strategy.dox").write_text(
        "/**\n"
        "@defgroup testing_strategy Testing Strategy\n"
        "@brief Five-tier verification strategy from portable C11 unit tests up to full-ELF STM32F411CE FreeRTOS emulation in Renode.\n\n"
        + body
        + "\n*/\n",
        encoding="utf-8",
    )

    rc = run_cmd_live([dox, "Doxyfile"], env=env)
    if rc == 0:
        index_html = docs_dir / "html/index.html"
        print(c_green(f"  Doxygen HTML built cleanly (0 warnings): {index_html}"))
        if open_browser and prompt_yes_no("Open HTML documentation in your browser?", default=True):
            webbrowser.open(index_html.as_uri())
    return rc


# ==============================================================================
# Named Recipes (for `--run <recipe>`) & Interactive Menu Loop
# ==============================================================================

NAMED_RECIPES: dict[str, tuple[str, Callable[[str, str], int]]] = {
    "emu-mock":           ("Full-ELF Renode Emulator + SDL2 Front Panel (Mock Mixer)",      lambda hp, fp: recipe_renode_gui(hp, fp, "mock")),
    "emu-live":           ("Full-ELF Renode Emulator + SDL2 Front Panel (Live OS Audio)",   lambda hp, fp: recipe_renode_gui(hp, fp, "live")),
    "e2e":                ("Headless 7-Check Full-ELF Renode E2E Test Suite",               lambda hp, fp: recipe_renode_e2e(hp, fp, interactive=False)),
    "paired-tcp-mock":    ("Paired Server (Mock Mixer) + Interactive TUI over TCP",         lambda hp, fp: recipe_paired_tcp(hp, mock_mixer=True, headless=False)),
    "paired-tcp-live":    ("Paired Server (Live OS Audio) + Interactive TUI over TCP",      lambda hp, fp: recipe_paired_tcp(hp, mock_mixer=False, headless=False)),
    "paired-serial-mock": ("Paired Server (Mock Mixer) + Interactive TUI over Serial PTY",  lambda hp, fp: recipe_paired_serial_pty(hp, mock_mixer=True, headless=False)),
    "paired-serial-live": ("Paired Server (Live OS Audio) + Interactive TUI over Serial PTY", lambda hp, fp: recipe_paired_serial_pty(hp, mock_mixer=False, headless=False)),
    "ctest":              ("Run Host CTest Suite (all unit & integration tests)",           lambda hp, fp: recipe_ctest(hp, interactive=False)),
    "docs":               ("Build Strict Doxygen HTML Documentation",                       lambda hp, fp: recipe_doxygen(open_browser=False)),
}


def interactive_menu(host_preset: str, fw_preset: str, statuses: list[PrereqStatus]) -> int:
    while True:
        banner(
            "Step 3/3 — VMX Serial Observer Launcher & Recipe Menu",
            f"Active presets: host={host_preset} | firmware={fw_preset} | OS={platform.system()} ({ARCH})",
        )
        print(c_purple("  A. Full-ELF STM32F411CE Emulation (Exact client.elf + FreeRTOS in Renode)"))
        print("     [1] Renode Emulator + SDL2 Front Panel  (Synthetic --mock-mixer)")
        print("     [2] Renode Emulator + SDL2 Front Panel  (Live OS Audio: CoreAudio / WASAPI)")
        print("     [3] Renode Emulator + SDL2 Front Panel  (Attach to already-running server)")
        print("     [4] Headless 7-Check Full-ELF Renode E2E Verification Suite")
        print()
        print(c_purple("  B. Paired Host Server + Test Client Recipes (Auto-managed Server Lifecycle)"))
        print("     [5] Paired Server (Mock Mixer)  + Interactive FTXUI TUI  [TCP]")
        print("     [6] Paired Server (Live Audio)  + Interactive FTXUI TUI  [TCP]")
        print("     [7] Paired Server + Interactive FTXUI TUI                [Bridged Serial PTY]")
        print("     [8] Paired Server + Headless Scripted Client             [TCP or Serial PTY]")
        print()
        print(c_purple("  C. Standalone Tools (Physical STM32 Hardware / Custom Setups)"))
        print("     [9] Run Standalone Host `server` (TCP or Physical Serial COM / /dev/cu.*)")
        print("    [10] Run Standalone `server_test_client` (TUI or Headless, TCP or Serial)")
        print()
        print(c_purple("  D. Verification & Documentation"))
        print("    [11] Run Host CTest Suite (Debug / Release / ASan / TSan)")
        print("    [12] Build & Open Strict Doxygen HTML Docs")
        print()
        print(c_purple("  E. Maintenance"))
        print("    [13] Build / Rebuild CMake Presets")
        print("    [14] Re-check / Install Prerequisites")
        print("    [15] Switch Active Preset (Debug <-> Release)")
        print("     [0] Exit")
        print()

        choice = prompt_str("Select a recipe", "1")
        if choice in ("0", "q", "quit", "exit"):
            print(c_dim("\nGoodbye!"))
            return 0

        if choice == "1":
            recipe_renode_gui(host_preset, fw_preset, "mock")
        elif choice == "2":
            recipe_renode_gui(host_preset, fw_preset, "live")
        elif choice == "3":
            recipe_renode_gui(host_preset, fw_preset, "attach")
        elif choice == "4":
            recipe_renode_e2e(host_preset, fw_preset, interactive=True)
        elif choice == "5":
            recipe_paired_tcp(host_preset, mock_mixer=True, headless=False)
        elif choice == "6":
            recipe_paired_tcp(host_preset, mock_mixer=False, headless=False)
        elif choice == "7":
            mock = prompt_yes_no("Use synthetic --mock-mixer (No = Live OS audio)?", default=True)
            baud = int(prompt_str("Serial baud rate", "115200"))
            recipe_paired_serial_pty(host_preset, mock_mixer=mock, headless=False, baud=baud)
        elif choice == "8":
            transport = prompt_str("Transport (tcp / serial)", "tcp").lower()
            mock = prompt_yes_no("Use synthetic --mock-mixer?", default=True)
            if transport == "serial":
                recipe_paired_serial_pty(host_preset, mock_mixer=mock, headless=True)
            else:
                recipe_paired_tcp(host_preset, mock_mixer=mock, headless=True)
        elif choice == "9":
            recipe_standalone_server(host_preset)
        elif choice == "10":
            recipe_standalone_test_client(host_preset)
        elif choice == "11":
            recipe_ctest(host_preset, interactive=True)
        elif choice == "12":
            recipe_doxygen(open_browser=True)
        elif choice == "13":
            host_preset, fw_preset = interactive_build_wizard(statuses)
        elif choice == "14":
            statuses = check_all_prereqs()
            print_prereq_table(statuses)
            statuses = install_missing_prereqs(statuses)
        elif choice == "15":
            if host_preset == "host-debug":
                host_preset, fw_preset = "host-release", "firmware-release"
            else:
                host_preset, fw_preset = "host-debug", "firmware-debug"
            print(c_green(f"  Switched active presets to: {host_preset} / {fw_preset}"))
            print_artifact_summary(host_preset, fw_preset)
        else:
            print(c_yellow(f"  Unknown option: {choice}"))
            continue

        pause_for_enter()


# ==============================================================================
# Entry Point
# ==============================================================================

def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(
        description="VMX Serial Observer — All-in-one prerequisite bootstrapper, CMake builder, and interactive launcher.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=(
            "Examples:\n"
            "  python3 vso.py                         # Full guided flow (Prereqs -> Build -> Menu)\n"
            "  python3 vso.py --check                 # Check prerequisites only\n"
            "  python3 vso.py --build standard        # Build host-debug + firmware-debug and exit\n"
            "  python3 vso.py --menu                  # Jump straight to the interactive run menu\n"
            "  python3 vso.py --run emu-mock          # Launch Renode + SDL2 front panel directly\n"
            "  python3 vso.py --run e2e               # Run headless 7-check full-ELF E2E suite\n"
            "  python3 vso.py --run paired-tcp-mock   # Launch paired server + TUI over TCP\n"
        ),
    )
    p.add_argument("--check", action="store_true", help="Check prerequisites and exit")
    p.add_argument("--build", nargs="?", const="standard", metavar="BUNDLE",
                   help="Build preset bundle (standard, all, everything, host, firmware, or comma list) and exit")
    p.add_argument("--menu", action="store_true", help="Skip prerequisite install & build prompts and open the interactive menu")
    p.add_argument("--run", metavar="RECIPE", help="Run a named recipe directly (see --list-recipes)")
    p.add_argument("--list-recipes", action="store_true", help="List all named recipes for --run")
    p.add_argument("--host-preset", default="host-debug", choices=HOST_PRESETS, help="Active host CMake preset (default: host-debug)")
    p.add_argument("--firmware-preset", default="firmware-debug", choices=FIRMWARE_PRESETS, help="Active firmware CMake preset (default: firmware-debug)")
    p.add_argument("--skip-install", action="store_true", help="Skip automatic prerequisite installation prompts")
    p.add_argument("--skip-build", action="store_true", help="Skip the Step 2 build wizard")
    p.add_argument("--yes", "-y", action="store_true", help="Auto-confirm prerequisite installation prompts")
    p.add_argument("--no-color", action="store_true", help="Disable ANSI terminal colors")
    return p.parse_args()


def main() -> int:
    args = parse_args()
    Style.init(no_color=args.no_color)

    if args.list_recipes:
        print("Available named recipes for `python3 vso.py --run <recipe>`:\n")
        for key, (desc, _) in NAMED_RECIPES.items():
            print(f"  {key:<20} {desc}")
        return 0

    if args.run:
        if args.run not in NAMED_RECIPES:
            print(c_red(f"Unknown recipe `{args.run}`. Use --list-recipes to see valid names."))
            return 2
        _, fn = NAMED_RECIPES[args.run]
        return fn(args.host_preset, args.firmware_preset)

    # Step 1: Prerequisites
    banner(
        "VMX Serial Observer — Project Bootstrap, Build & Launcher",
        f"Platform: {platform.system()} {platform.release()} ({ARCH}) | Python {platform.python_version()}",
    )
    statuses = check_all_prereqs()
    print_prereq_table(statuses)

    if args.check:
        missing_core = [s for s in statuses if not s.found and s.category == "core"]
        return 1 if missing_core else 0

    if not args.menu and not args.skip_install:
        statuses = install_missing_prereqs(statuses, auto_yes=args.yes)

    # Step 2: Builds
    host_preset = args.host_preset
    fw_preset = args.firmware_preset

    if args.build is not None:
        presets = resolve_build_bundle(args.build)
        all_ok = True
        for p in presets:
            if not configure_and_build_preset(p):
                all_ok = False
        print_artifact_summary(host_preset, fw_preset)
        return 0 if all_ok else 1

    if not args.menu and not args.skip_build:
        host_preset, fw_preset = interactive_build_wizard(statuses)
    else:
        print_artifact_summary(host_preset, fw_preset)

    # Step 3: Interactive Menu
    return interactive_menu(host_preset, fw_preset, statuses)


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    raise SystemExit(main())
