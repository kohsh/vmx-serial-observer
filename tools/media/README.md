# README Demo Media Scripts (`tools/media/`)

Reproducible capture scripts and a lightweight drift detector for all animated GIFs embedded in [`README.md`](../../README.md).

## Tracked Assets

| Target | Output | Capture Script | Capture Prerequisites |
| :--- | :--- | :--- | :--- |
| `demo` | `docs/demo.gif` | [`record_demo_gif.py`](record_demo_gif.py) | Built `host-debug` (`server`, `server_test_client`), `tmux`, `agg` |
| `workbench` | `docs/workbench_demo.gif` | [`record_workbench_gif.py`](record_workbench_gif.py) | `agg` (menu navigation computed dynamically from `vmxdeck.py`) |
| `emulator` | `docs/emulator_demo.gif` | [`record_emulator_gif.py`](record_emulator_gif.py) | Built `host-debug` (`server`) + `firmware-debug` (`client.elf`), Renode, Pillow (auto-bootstrapped into `build/.media-venv`) |

## Common Commands

```console
# Check whether UI/CLI-facing sources changed since the GIFs were last captured (zero deps, <0.1s)
python3 vmxdeck.py --run check-media
# (or: python3 tools/media/refresh_media.py --check)

# Re-capture all 3 README GIFs and update docs/.media-manifest.json
python3 vmxdeck.py --run refresh-media
# (or: python3 tools/media/refresh_media.py --all)

# Re-capture a single GIF
python3 tools/media/refresh_media.py emulator

# Acknowledge a non-visual refactor to a watched file (updates manifest without re-recording)
python3 tools/media/refresh_media.py --ack demo
```

## How Drift Prevention Works

Rather than regenerating heavyweight GIFs inside CI on every push, `docs/.media-manifest.json` records SHA-256 hashes of the exact UI/CLI source files that visually affect each GIF:

1. **Non-blocking CI advisory:** `.github/workflows/docs.yml` runs `python3 tools/media/refresh_media.py --check --github-warning` (pure stdlib, ~20 ms). It never fails CI, but surfaces a clear GitHub Actions warning whenever visually relevant code changes without a GIF refresh or `--ack`.
2. **PR checklist:** `.github/pull_request_template.md` prompts contributors to check media freshness before merging UI/CLI changes.
3. **One-command local refresh:** `python3 vmxdeck.py --run refresh-media` re-records all 3 GIFs from live top-of-tree binaries and updates the manifest atomically.
