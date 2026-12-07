#!/usr/bin/env python3
"""
Unified runner & zero-dependency freshness checker for README demo GIFs.

Usage:
  python3 tools/media/refresh_media.py --check                   # Check if any GIF may be stale
  python3 tools/media/refresh_media.py --check --github-warning  # Emit non-blocking GH Actions warnings
  python3 tools/media/refresh_media.py --all                     # Re-capture all README GIFs & update manifest
  python3 tools/media/refresh_media.py demo emulator             # Re-capture specific GIF(s) & update manifest
  python3 tools/media/refresh_media.py --ack demo                # Acknowledge non-visual changes to watched files
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
MANIFEST_PATH = REPO_ROOT / "docs/.media-manifest.json"
MEDIA_VENV_DIR = REPO_ROOT / "build/.media-venv"

MEDIA_TARGETS: dict[str, dict[str, object]] = {
    "demo": {
        "output": "docs/demo.gif",
        "script": "tools/media/record_demo_gif.py",
        "needs_pillow": False,
        "watch": [
            "tools/media/record_demo_gif.py",
            "src/server/main.cpp",
            "src/server/ServerSession.cpp",
            "src/server_test_client/InteractiveRunner.cpp",
            "src/server_test_client/main.cpp",
            "src/wire_protocol/include/vso/wire_protocol/vmx_serial_if.h",
        ],
    },
    "workbench": {
        "output": "docs/workbench_demo.gif",
        "script": "tools/media/record_workbench_gif.py",
        "needs_pillow": False,
        "watch": [
            "tools/media/record_workbench_gif.py",
            "vso.py",
        ],
    },
    "emulator": {
        "output": "docs/emulator_demo.gif",
        "script": "tools/media/record_emulator_gif.py",
        "needs_pillow": True,
        "watch": [
            "tools/media/record_emulator_gif.py",
            "src/client/main.c",
            "src/client/boards/stm32f411ce_blackpill/board_pinout.h",
            "src/client/boards/stm32f411ce_blackpill/board_config.c",
            "src/client_core/client_ui.c",
            "src/client_core/client_app.c",
            "src/client_core/include/vso/client_core/client_ui.h",
            "src/client_core/include/vso/client_core/client_app.h",
            "src/client_front_panel_sim/KnobController.cpp",
            "sim/renode/VsoFrontPanel.cs",
            "sim/renode/stm32f411ce_vso.repl",
        ],
    },
}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def load_manifest() -> dict[str, object]:
    if not MANIFEST_PATH.is_file():
        return {"schema_version": 1, "targets": {}}
    return json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))


def save_manifest(manifest: dict[str, object]) -> None:
    MANIFEST_PATH.parent.mkdir(parents=True, exist_ok=True)
    MANIFEST_PATH.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def compute_target_entry(name: str) -> dict[str, object]:
    spec = MEDIA_TARGETS[name]
    out_rel = str(spec["output"])
    out_path = REPO_ROOT / out_rel
    inputs: dict[str, str] = {}
    for rel in spec["watch"]:  # type: ignore[union-attr]
        p = REPO_ROOT / str(rel)
        if not p.is_file():
            raise FileNotFoundError(f"Watched file missing for `{name}`: {rel}")
        inputs[str(rel)] = sha256_file(p)
    return {
        "output": out_rel,
        "script": str(spec["script"]),
        "output_sha256": sha256_file(out_path) if out_path.is_file() else "",
        "output_bytes": out_path.stat().st_size if out_path.is_file() else 0,
        "inputs": inputs,
    }


def ensure_pillow_python() -> str:
    """Return a Python executable with Pillow installed, bootstrapping build/.media-venv if needed."""
    chk = subprocess.run([sys.executable, "-c", "import PIL"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if chk.returncode == 0:
        return sys.executable

    venv_py = MEDIA_VENV_DIR / ("Scripts/python.exe" if os.name == "nt" else "bin/python3")
    if venv_py.is_file():
        chk2 = subprocess.run([str(venv_py), "-c", "import PIL"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if chk2.returncode == 0:
            return str(venv_py)

    print(f"[media] Bootstrapping local Pillow venv at {MEDIA_VENV_DIR} (gitignored)...")
    MEDIA_VENV_DIR.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([sys.executable, "-m", "venv", str(MEDIA_VENV_DIR)], check=True)
    subprocess.run([str(venv_py), "-m", "pip", "install", "--quiet", "pillow"], check=True)
    return str(venv_py)


def check_freshness(selected: list[str], github_warning: bool, strict: bool) -> int:
    manifest = load_manifest()
    recorded_targets: dict[str, dict[str, object]] = manifest.get("targets", {})  # type: ignore[assignment]
    stale_targets: list[tuple[str, list[str]]] = []

    print("README Media Freshness Check (docs/.media-manifest.json):\n")
    for name in selected:
        spec = MEDIA_TARGETS[name]
        out_rel = str(spec["output"])
        out_path = REPO_ROOT / out_rel
        rec = recorded_targets.get(name)
        reasons: list[str] = []

        if not out_path.is_file():
            reasons.append(f"output missing: {out_rel}")
        if not rec:
            reasons.append("not recorded in docs/.media-manifest.json")
        else:
            rec_inputs: dict[str, str] = rec.get("inputs", {})  # type: ignore[assignment]
            for rel in spec["watch"]:  # type: ignore[union-attr]
                p = REPO_ROOT / str(rel)
                if not p.is_file():
                    reasons.append(f"watched file missing: {rel}")
                elif rec_inputs.get(str(rel)) != sha256_file(p):
                    reasons.append(f"changed: {rel}")
            if out_path.is_file() and rec.get("output_sha256") and rec.get("output_sha256") != sha256_file(out_path):
                reasons.append(f"output modified outside refresh_media.py: {out_rel}")

        if reasons:
            stale_targets.append((name, reasons))
            print(f"  [STALE]      {name:<10} -> {out_rel}")
            for r in reasons:
                print(f"                 - {r}")
        else:
            kb = out_path.stat().st_size / 1024.0
            print(f"  [UP-TO-DATE] {name:<10} -> {out_rel} ({kb:.1f} KB)")

    if stale_targets:
        names = " ".join(n for n, _ in stale_targets)
        print(
            "\n  To refresh stale GIF(s):      "
            f"python3 tools/media/refresh_media.py {names}\n"
            "  If changes were non-visual:   "
            f"python3 tools/media/refresh_media.py --ack {names}"
        )
        if github_warning:
            for name, reasons in stale_targets:
                out_rel = MEDIA_TARGETS[name]["output"]
                summary = "; ".join(reasons)
                print(
                    f"::warning title=README media may be stale ({out_rel})::"
                    f"Watched UI/CLI inputs changed since {out_rel} was last captured ({summary}). "
                    f"Run `python3 tools/media/refresh_media.py {name}` to re-capture, or "
                    f"`python3 tools/media/refresh_media.py --ack {name}` if the change is non-visual."
                )
        return 1 if strict else 0

    print("\nAll tracked README GIFs are up-to-date with top-of-tree sources.")
    return 0


def run_refresh(selected: list[str]) -> int:
    manifest = load_manifest()
    targets: dict[str, object] = manifest.setdefault("targets", {})  # type: ignore[assignment]

    for name in selected:
        spec = MEDIA_TARGETS[name]
        script_path = REPO_ROOT / str(spec["script"])
        py_exec = ensure_pillow_python() if spec["needs_pillow"] else sys.executable
        print(f"\n=== Refreshing `{name}` ({spec['output']}) ===")
        rc = subprocess.run([py_exec, str(script_path)], cwd=REPO_ROOT).returncode
        if rc != 0:
            print(f"[media] ERROR: `{name}` capture failed with exit code {rc}", file=sys.stderr)
            return rc
        targets[name] = compute_target_entry(name)
        save_manifest(manifest)

    print(f"\nUpdated {MANIFEST_PATH.relative_to(REPO_ROOT)} cleanly.")
    return 0


def run_ack(selected: list[str]) -> int:
    manifest = load_manifest()
    targets: dict[str, object] = manifest.setdefault("targets", {})  # type: ignore[assignment]
    for name in selected:
        targets[name] = compute_target_entry(name)
        print(f"[media] Acknowledged current inputs for `{name}` ({MEDIA_TARGETS[name]['output']})")
    save_manifest(manifest)
    print(f"Updated {MANIFEST_PATH.relative_to(REPO_ROOT)}.")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Capture and freshness-check README demo GIFs.")
    parser.add_argument(
        "targets",
        nargs="*",
        metavar="TARGET",
        help=f"Specific target(s) to operate on ({', '.join(sorted(MEDIA_TARGETS.keys()))})",
    )
    parser.add_argument("--all", action="store_true", help="Operate on all README GIF targets")
    parser.add_argument("--check", action="store_true", help="Check whether watched source files changed since last capture")
    parser.add_argument("--ack", action="store_true", help="Update manifest hashes without re-recording (for non-visual refactors)")
    parser.add_argument("--github-warning", action="store_true", help="Emit non-blocking GitHub Actions ::warning:: annotations in --check mode")
    parser.add_argument("--strict", action="store_true", help="Exit non-zero in --check mode if any GIF is stale")
    args = parser.parse_args()

    unknown = [t for t in args.targets if t not in MEDIA_TARGETS]
    if unknown:
        parser.error(
            f"unknown target(s): {', '.join(unknown)} "
            f"(choose from: {', '.join(sorted(MEDIA_TARGETS.keys()))})"
        )

    selected = list(MEDIA_TARGETS.keys()) if (args.all or not args.targets) else list(dict.fromkeys(args.targets))

    if args.check:
        return check_freshness(selected, github_warning=args.github_warning, strict=args.strict)
    if args.ack:
        if not args.all and not args.targets:
            parser.error("--ack requires explicit target name(s) or --all")
        return run_ack(selected)
    if not args.all and not args.targets:
        parser.print_help()
        return 0
    return run_refresh(selected)


if __name__ == "__main__":
    raise SystemExit(main())
