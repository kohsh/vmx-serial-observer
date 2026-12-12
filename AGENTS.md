# Guidance for AI Coding Agents

This file is the entry point for AI agents working in this repository. It
summarises the rules and links to the documents that hold the details. When
this file and a linked document disagree, the linked document wins; update
this file to match.

## Read First

| Document | What it covers |
| :-- | :-- |
| [`README.md`](README.md) | What the project is, components, building, running, tests |
| [`docs/coding_style.md`](docs/coding_style.md) | Formatting, naming, file section order, **host C++ file organization & platform selection** |
| [`docs/build_architecture.md`](docs/build_architecture.md) | CMake pipeline, target inventory, header visibility walls, **CMake file layout and warning helpers** |
| [`docs/testing_strategy.md`](docs/testing_strategy.md) | Test tiers, what each test covers, CI workflows |
| [`docs/future_work/`](docs/future_work/) | Plans queued for execution |
| [`docs/agent_archive/`](docs/agent_archive/) | Plans already executed (historical only; may be stale) |

## Architecture Rules

- **Strict layering.** Firmware: HAL ⟂ OS ⟂ drivers ⟂ app. No STM32CubeF4 or
  FreeRTOS types or headers above the `client_hal` / `client_os` interfaces,
  and no headers leaking across layers. Drivers hold no global state;
  board-specific values live in the board package's config.
- **Shared contracts have one source of truth.** Wire format and USB identity
  live in `src/wire_protocol/include/vmxdeck/wire_protocol/` and are shared by
  firmware, server and test client.
- **`src/` vs `apps/`.** `src/` (and `tests/`) hold the C and C++ code,
  command-line programs included. `apps/` holds the native desktop front ends
  built by their own toolchains (SwiftPM, `dotnet`), which reach the C++ code
  only through `vmxdeck::app_core`; nothing in `src/` depends on `apps/`. A C++
  shim used by a single app (the Windows C++/CLI bridge) lives with that app.
  CMake is still the one entry point: the `macos-app` / `windows-app` presets
  drive those toolchains and CTest runs the apps' tests.
  See [`docs/build_architecture.md`](docs/build_architecture.md#repository-layout-src-and-apps).
- **Public vs private headers.** Public headers live in
  `include/vmxdeck/<lib>/`; private ones sit next to their `.cpp` and are
  included with quotes.

## Host C++ File Organization

The full rules are in
[`docs/coding_style.md` section 4](docs/coding_style.md#4-host-c-file-organization--platform-selection).
In short:

- One primary class per `.h` / `.cpp` pair. Don't hide non-trivial classes
  inside a `.cpp`. Exceptions: pImpl `Impl` structs and trivial aggregates.
- `main.cpp` stays thin. Option parsing, signal handling, logging setup and
  factories each get their own unit, so they can be unit-tested.
- Minimise includes. Keep heavy third-party headers (asio, FTXUI, CLI11,
  platform SDKs) in as few `.cpp` files as possible.
- **No platform `#if`s in shared sources.** Put platform code behind a small
  header with `_windows.cpp`, `_macos.cpp`, `_linux.cpp` or `_posix.cpp`
  implementations, and let CMake pick the file. This applies to `tests/` too.
  See `tests/support/`.

## CMake

Every target-defining `CMakeLists.txt` follows the section layout in
[`docs/build_architecture.md`](docs/build_architecture.md#cmake-file-layout).
Use the helpers in `cmake/VmxDeckWarnings.cmake` for warning flags instead of
writing flag lists. Every warning is an error (compilers, linkers, CMake,
clang-tidy, Doxygen, Swift, C#); fix the cause, or add a narrow, explained
exception. See `docs/build_architecture.md` ("Warnings Are Errors").

## Before Committing: Local Gate

Run all of these and fix anything they report:

```console
python3 vmxdeck.py --run format && python3 vmxdeck.py --run format-check
cmake --build --preset firmware-debug --parallel
cmake --build --preset firmware-release --parallel
cmake --build --preset host-debug --parallel
ctest --preset host-debug
python3 vmxdeck.py --run e2e     # full-ELF Renode end-to-end (7 checks)
python3 vmxdeck.py --run docs    # Doxygen must build with 0 warnings
python3 vmxdeck.py --run lint    # clang-tidy: any finding fails
```

For threading or memory-sensitive changes, also run `ctest` on the
`host-asan` and `host-tsan` presets. Configure a preset first with
`cmake --preset <name>` if its build directory doesn't exist.

## Commits and Pushing

- One logical, separately testable change per commit. Use conventional-commit
  subjects with the library as scope, e.g. `refactor(server_transport): ...`
  or `fix(server): ...`.
- Do **not** add AI co-author lines (`Co-Authored-By: ...`) or "Generated
  with ..." footers to commits or pull requests.
- Commit and push only when the maintainer asks. After pushing, watch the
  GitHub Actions runs (Docs, Ubuntu CI, Windows CI, macOS CI) with `gh` and
  fix any breakage.
- Keep docs in step with code: Doxygen comments that cross-link the symbols
  they mention, and updates to `docs/*.md` when targets, tests or behaviour
  change. README demo GIFs are regenerated with `python3 vmxdeck.py --run
  refresh-media`.

## Executing a Plan

When a plan in `docs/future_work/` is fully executed, move it to
`docs/agent_archive/` and add a row to that folder's `README.md`.
