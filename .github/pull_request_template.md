## Summary

<!-- Briefly describe what changed and why. -->

## Verification

- [ ] Built relevant CMake preset(s) and ran CTest (`ctest --preset host-debug`)
- [ ] Ran Tier 5 Renode E2E if firmware/emulation changed (`python3 vmxdeck.py --run e2e`)

## Documentation & Media Freshness

- [ ] Verified strict Doxygen HTML build (`python3 vmxdeck.py --run docs`)
- [ ] Checked README demo GIF freshness (`python3 vmxdeck.py --run check-media`)
  - If UI/CLI behavior visibly changed: re-captured affected GIF(s) via `python3 tools/media/refresh_media.py <target>` (or `python3 vmxdeck.py --run refresh-media`)
  - If watched files changed without visual impact: updated manifest via `python3 tools/media/refresh_media.py --ack <target>`
