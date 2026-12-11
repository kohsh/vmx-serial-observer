# Agent Plan Archive

Long-form plans that AI agents have already **executed** during this project. They're kept for historical context and design rationale only. They are **not** kept up to date with the codebase, so file names, APIs and paths in them may be stale. For current behaviour, see the top-level `docs/` guides and the source.

| Plan | Scope |
| :-- | :-- |
| [`host_server_mock_client_plan.md`](host_server_mock_client_plan.md) | Original host `server` + mock client pair, wire protocol and transports |
| [`firmware_development_plan.md`](firmware_development_plan.md) | STM32F411CE FreeRTOS firmware client and full-ELF Renode emulation |
| [`bsp_display_geometry_plan.md`](bsp_display_geometry_plan.md) | Board-owned display geometry (`vso::board_spec`), UI layout reflowed from a run-time display spec, board-sized simulator and Renode panel, with an execution record |
| [`review_cleanup_plan.md`](review_cleanup_plan.md) | Code-review cleanup queue (17 one-commit tasks, wire_protocol → CMake), with an execution record. Source notes: [`review_cleanup_original_notes.txt`](review_cleanup_original_notes.txt) |
| [`host_tray_app_plan.md`](host_tray_app_plan.md) | Shared mixer and multi-client host (`MixerHost`, `ClientHost`, `AppCore`), the macOS menu bar app, the Windows tray app and the WebAssembly web mixer, with what each phase changed from the plan |

When a plan in [`../future_work/`](../future_work/) is fully executed, move it here and add a row.
