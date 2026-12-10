# Review Cleanup Plan (Agent Hand-off Queue)

Status: **Executed (2026-12-09).** Source: the review notes in [`review_cleanup_original_notes.txt`](review_cleanup_original_notes.txt), reorganized and expanded.

## Execution Record

All 17 tasks were done in order, one commit each, and pushed with CI green on Docs, Ubuntu, Windows and macOS. The one exception was K1's Ubuntu `host-tsan` job: it exposed a pre-existing race unrelated to K1, which `a218655` fixes. The open decisions were resolved as follows:
- O1: a null-check helper macro.
- D1: reject both NULL and empty serial prefixes (this overrides the table's recommendation below).
- T1: composition.
- S1/Q1: duplicate the small shutdown-signal and local-time files.
- G1: pImpl `Impl` structs stay in the `.cpp`.

| Task | Commit | Notes |
| :-- | :-- | :-- |
| W1 | `df8c858` | |
| O1 | `1abeb1d` | |
| D1 | `c44b59b` | |
| D2 | `1fabe73` | Board uses `LANDSCAPE_INVERTED` (MADCTL `0xA0`), unchanged on the wire |
| C1 | `211fc47` | |
| C2 | `5a60c14` | |
| C3 | `fe7ab90` | Firmware images byte-identical |
| C4 | `59885df` | Firmware images byte-identical |
| G1 | `c5adc74` | |
| T1 | `76437e9` | Duplication removed, but the "net line count down" target was not met: the two transports went 1115 → 549 lines, 1141 including the new `TcpStreamSession` |
| T2 | `b2b3241` | **Behaviour change:** a port that only reports the STM32 VID/PID (`0483:5740`) is no longer auto-selected. Matching uses the USB name strings only |
| T3 | `30804a3` | |
| S1 | `0d562b8` | `--help`, usage errors, exit codes and `--list-ports` output byte-identical to before |
| S2 | `c47e272` | |
| Q1 | `6ee1d5b` | CLI output byte-identical to before. Interactive mode checked in a pty against a mock server |
| X1 | `bc36656` | The PTY tests now report *Skipped* on Linux/Windows (CI totals 76 → 78) instead of being compiled out. Linux could run them via `openpty`; not enabled, to keep the same tests running |
| K1 | `69b7ed4` | Generated compile/link commands and firmware images identical before and after. Ubuntu `host-tsan` failed on the pre-existing race fixed in `a218655` |

Follow-ups found while checking the result against the original notes, each done as its own commit:
- `a218655` fixes a pre-existing `VmxBridge` callback shutdown race (TSan heap-use-after-free) that surfaced on K1's CI.
- `d938dde` removes the remaining platform `#ifdef`s from `client_front_panel_sim`'s `RenodeBridgeClient`, which was not in the notes.
- `30d8240` adds [`AGENTS.md`](../../AGENTS.md) as the entry point for AI agents, as the notes asked.

Not done: the README demo GIFs were already stale before this work and were not re-captured (ground rule 5).

This is an ordered queue of self-contained tasks. **Each task is exactly one commit.** Do the tasks top to bottom, one after another. Tasks are grouped library by library, starting at the bottom of the dependency graph, so later tasks build on earlier ones and no library is revisited. The main exception is where an interface change forces its callers to update in the same commit; those cases are called out per task.

---

## Ground Rules for the Executing Agent

1. **One task = one commit.** Don't bundle tasks or split a task across commits. Use a conventional-commit subject with the library as scope (e.g. `refactor(client_drivers): ...`). The suggested subject line is listed with each task.
2. **Gate every commit** on the full local verification suite (all must pass, zero warnings):
   ```sh
   python3 vso.py --run format && python3 vso.py --run format-check
   cmake --build --preset firmware-debug --parallel
   cmake --build --preset firmware-release --parallel
   cmake --build --preset host-debug --parallel
   ctest --preset host-debug --output-on-failure     # needs loopback TCP + PTYs
   python3 vso.py --run e2e                           # Renode full-ELF E2E (7 checks)
   python3 vso.py --run docs                          # Doxygen, warnings are errors
   ```
   Tasks that only touch host code can skip the firmware builds and the Renode E2E. Run them anyway if the task touches `wire_protocol`, `client_*` or CMake.
3. **Follow [`docs/coding_style.md`](../coding_style.md)** and the existing house style. For C11 this means single-line `/* ==== Section ==== */` headers, multi-line function definitions (return type / name / parenthesized args on separate lines), `s_` prefix for static functions, `p`/`b` Hungarian prefixes, and strict warnings (`-Wall -Wextra -Wpedantic -Werror -Wshadow -Wmissing-prototypes -Wstrict-prototypes`).
4. **Keep docs in sync in the same commit.** If a task changes a public interface, a file name or the dependency graph, update `docs/build_architecture.md`, `docs/testing_strategy.md`, Doxygen comments and the dependency graph in the same commit.
5. **Media freshness:** some files are tracked by `tools/media/refresh_media.py` (e.g. `board_pinout.h`, `board_config.c`, `main.c`, `vso.py`). If a change is non-visual, run `python3 tools/media/refresh_media.py --ack <target>` and include the updated `docs/.media-manifest.json` in the commit.
6. **Stop and ask the user** when a task's *Open decision* hasn't been answered and the right choice isn't obvious from the code.
7. After each commit, push and confirm that the GitHub Actions workflows (`Docs`, `Ubuntu CI`, `Windows CI`, `macOS CI`) go green before starting the next task. Skip this only if the user has said otherwise.

---

## Queue Overview

| # | Library | Task | Depends on |
| :-- | :-- | :-- | :-- |
| W1 | `wire_protocol` | Shared USB device identity header (single source of truth) | — |
| O1 | `client_os` | Collapse repetitive `os.h` inline dispatch wrappers | — |
| D1 | `client_drivers` | `serial_usb`: USB strings become mandatory caller inputs | — |
| D2 | `client_drivers` | `st7789`: display-agnostic, mandatory orientation & pixel-format config | — |
| C1 | `client` | USB manufacturer/product/serial-prefix come from W1, not the BSP | W1, D1 |
| C2 | `client` | Remove `initialise_monitor_handles()` from `syscalls.c` | — |
| C3 | `client` | Fold `board_pinout.h` into `board_config.c` | C1, D2 |
| C4 | `client` | Consistent designated-initializer style in `board_config.c` | C3 |
| G1 | `docs` | Host C++ file-organization & platform-selection guidance | — |
| T1 | `server_transport` | Extract common TCP code from `TcpClientTransport` / `TcpServerTransport` | G1 |
| T2 | `server_transport` | `SerialDiscovery` matches on caller-supplied criteria (no STM32 specifics) | W1, G1 |
| T3 | `server_transport` | Per-platform serial enumeration & I/O source files (no `#ifdef`s) | T2 |
| S1 | `server` | Break up `src/server/main.cpp` | G1, T2 |
| S2 | `server` | Extract file-private classes into their own `.h`/`.cpp` | S1 |
| Q1 | `server_test_client` | Break up `main.cpp` and extract private types into own files | G1, T2 |
| X1 | `tests` | Platform-abstracted test utilities (no `#ifdef`s) | G1, T3 |
| K1 | CMake | Consistent section structure across all CMake files | all above |

Why this order:
- **W1 first:** `client` (C1) and the host side (T2, S1, Q1) all consume the shared identity header, so it has to exist before either side.
- **Drivers before BSP:** D1 and D2 change the config structs that `board_config.c` / `system_context.c` fill in. Doing them first means the BSP is reshaped once (C1–C4) rather than twice.
- **C3 before C4:** folding the pinout macros into `board_config.c` rewrites most initializers anyway. The style pass (C4) runs last over the final file.
- **G1 before host work:** it writes down the "one class per `.h`/`.cpp`", "minimal includes in `main.cpp`" and "CMake selects platform files, no `#ifdef`s" rules that T1–X1 then follow. The user asked for this guidance to be documented for future agents.
- **T2 before T3:** settle the matching/scoring API in one place before splitting enumeration into per-platform files, so the common logic isn't duplicated.
- **K1 last:** every earlier host task adds platform source selection or new files to CMake. A single cleanup pass at the end avoids churn.

> [!NOTE]
> [`bsp_display_geometry_plan.md`](bsp_display_geometry_plan.md) is a separate, larger multi-commit track (`client_core`, `client_front_panel_sim`, Renode). Schedule it **after** this queue, or at least after C4, because Phase A builds on the cleaned-up `board_config.c`.

---

## `src/wire_protocol`

### W1 — Shared USB device identity header

*Suggested commit:* `feat(wire_protocol): add shared VSO USB device identity header`

**Problem.** The USB identity strings (`"VMX Serial Observer"`, `"VSO Audio Controller"`, `"VSO"` serial prefix) are duplicated. They're `#define`d in the BSP (`board_pinout.h`), used as fallbacks in `serial_usb.c`, and hardcoded as match strings in `server_transport/SerialDiscovery.cpp`.

**Change.**
- Add `src/wire_protocol/include/vso/wire_protocol/usb_identity.h` (pure C11, consumable from C++), containing:
  - `VSO_USB_MANUFACTURER_STR` (`"VMX Serial Observer"`)
  - `VSO_USB_PRODUCT_STR` (`"VSO Audio Controller"`)
  - `VSO_USB_SERIAL_PREFIX_STR` (`"VSO"`), plus the serial separator if one is used (check `serial_usb.c` around the serial-string builder).
- **Don't** put VID/PID here. `0x0483:0x5740` is STMicroelectronics' VCP ID, which is MCU-vendor specific and stays a BSP concern (see C1/T2).
- Add a Doxygen block explaining that both firmware and host discovery bind against these strings.
- Add it to the `wire_protocol` CMake header list. No consumers change in this commit.

**Acceptance.** All builds pass. The header compiles from C and C++ (consider a trivial `static_assert` use in an existing wire-protocol unit test).

---

## `src/client_os`

### O1 — Collapse repetitive `os.h` inline dispatch wrappers

*Suggested commit:* `refactor(client_os): generate os.h vtable dispatch wrappers from a macro`

**Problem.** `src/client_os/include/vso/client_os/os.h` has many `static inline` wrappers with the same body: check `pOs`, `pOs->pOps` and `pOs->pOps->fn`, call it with `pOs->pCtx`, otherwise return a default.

**Change.**
- Introduce a small set of private helper macros, e.g. `VSO_OS_HAS_OP(pOs, op)` (the null-check), and use it in every wrapper. Or go further and add generator macros such as `VSO_OS_DEFINE_VOID_OP(name, op, params, args)` and `VSO_OS_DEFINE_RET_OP(name, op, retType, defaultVal, params, args)`.
- Keep the **public API identical** (same function names, signatures and Doxygen docs). Every `vsoOs*()` call site stays unchanged.
- Make sure Doxygen still documents each public wrapper. If you use generator macros, keep a per-function Doxygen comment above each expansion, and check that `vso.py --run docs` stays warning-free.

**Open decision (ask if unsure).** The null-check-macro approach keeps every function visibly declared, which is better for IDE navigation and Doxygen. Full generator macros remove more lines but hide the signatures. **Recommended: the null-check helper macro.**

**Acceptance.** No call-site changes, `ClientDriversTest`/`ClientCoreTest` pass, firmware sizes are roughly unchanged.

---

## `src/client_drivers`

### D1 — `serial_usb`: USB descriptor strings are mandatory caller inputs

*Suggested commit:* `refactor(client_drivers): require USB descriptor strings from serial_usb callers`

**Problem.** `serial_usb.c` silently falls back to application-specific defaults (`"VSO"`, manufacturer/product literals) when `pManufacturer`, `pProduct` or `pSerialPrefix` are `NULL` (around lines 270–275 and 747). That leaks application identity into the driver layer.

**Change.**
- Remove all defaults. `vsoSerialUsbInit()` returns `false` if any of `pManufacturer`, `pProduct` or `pSerialPrefix` is `NULL` (decide whether an empty string is allowed for the prefix and document it).
- Update the Doxygen on `vsoSerialUsbConfig_t` to mark these fields as required.
- Update `tests/unit/ClientDriversTest.cpp`: the cases that pass `nullptr` (around lines 908 and 1099) need real strings. Add a test that init fails with each one missing.
- The firmware caller (`system_context.c`) already passes BSP values, so it keeps working unchanged until C1.

**Acceptance.** No literal application strings remain in `serial_usb.c` (`grep -n '"VSO' src/client_drivers` is empty). Tests pass.

### D2 — `st7789`: display-agnostic, mandatory orientation & pixel-format config

*Suggested commit:* `refactor(client_drivers): replace raw st7789 MADCTL/COLMOD with orientation and pixel-format config`

**Problem.** `vsoSt7789Config_t` exposes the raw ST7789 register bytes `madctl` and `colmod`, and falls back to `VSO_ST7789_MADCTL_LANDSCAPE` / `VSO_ST7789_COLMOD_RGB565` when they're `0` (`st7789.c` lines 110–113).

**Change.**
- Replace the raw fields with display-agnostic enums in `st7789.h`, e.g.:
  - `vsoDisplayOrientation_t { PORTRAIT, LANDSCAPE, PORTRAIT_INVERTED, LANDSCAPE_INVERTED }`
  - `vsoDisplayPixelFormat_t { RGB565, RGB666 }` (only what the driver supports)
  - optionally `bool bBgrOrder` / `bool bMirrorX` if the panel wiring needs them. Check what the current `VSO_ST7789_MADCTL_LANDSCAPE` value encodes, and make sure the new mapping reproduces **exactly the same register bytes** for the Black Pill board.
- Map the enums to MADCTL/COLMOD bytes privately in `st7789.c` (static mapping functions). Move the register constants out of the public header if nothing else needs them.
- Make the new fields mandatory. Init fails on out-of-range values, and there's no "0 means default". Give the enums explicit values with no valid zero sentinel, or validate explicitly.
- Update callers in the same commit (unavoidable): the `board.h` fields `lcdMadctl`/`lcdColmod` become `lcdOrientation`/`lcdPixelFormat`, plus `board_config.c` and `system_context.c` (lines ~217–218).
- Update `ClientDriversTest.St7789InitSequence…`. Assert the emitted MADCTL/COLMOD bytes for each enum value.

**Acceptance.** Renode E2E still renders correctly, which shows the register bytes are unchanged. `grep -rn "MADCTL\|COLMOD" src/client src/client_drivers/include` shows no raw register usage outside the driver.

---

## `src/client`

### C1 — USB identity strings come from `wire_protocol`, not the BSP

*Suggested commit:* `refactor(client): source USB identity strings from wire_protocol instead of the BSP`

**Problem.** `VSO_USB_MANUFACTURER`, `VSO_USB_PRODUCT` and `VSO_USB_SERIAL_PREFIX` are BSP-configurable (`board_pinout.h` lines ~100–102, `vsoBoardConfig_t` fields `pUsbManufacturer` / `pUsbProduct` / `pUsbSerialPrefix`). They should be the same for every board.

**Change.**
- Remove the three string fields from `vsoBoardConfig_t` (`src/client/board.h`) and from `board_config.c`, and delete the three `#define`s from `board_pinout.h`.
- In `system_context.c` (`vsoSystemStartUsb`), fill `vsoSerialUsbConfig_t` from `<vso/wire_protocol/usb_identity.h>` (`client` already links `vso::wire_protocol` privately).
- **Keep** `usbVid`/`usbPid` in the BSP, since they're MCU-vendor specific.

**Acceptance.** `git grep VSO_USB_MANUFACTURER` returns nothing. Firmware builds, and E2E passes (Renode has no USB, so that only checks for regressions). Ack the media manifest if needed.

### C2 — Remove `initialise_monitor_handles()`

*Suggested commit:* `chore(client): drop unused initialise_monitor_handles from BSP syscalls`

**Change.** Delete `initialise_monitor_handles()` from `src/client/boards/stm32f411ce_blackpill/syscalls.c` (it's only for semihosting, nothing calls it, and the project doesn't use `--specs=rdimon.specs`). While in the file, remove anything else that becomes dead as a result. Leave the newlib stubs the link actually needs; check by building firmware-debug and firmware-release with no undefined-reference errors.

**Acceptance.** Firmware links in both configurations, and E2E passes.

### C3 — Fold `board_pinout.h` into `board_config.c`

*Suggested commit:* `refactor(client): fold board_pinout.h into board_config.c`

**Problem.** `board_pinout.h` is only included by `board_config.c`, so the indirection adds nothing.

**Change.**
- Inline the remaining macro values directly into the `kStm32F411BlackPillConfig` designated initializers. Keep a short comment next to each value where the macro name carried meaning (e.g. `/* PB6: Nav encoder A (TIM4_CH1) */`). Keep any *derived* values (clock tree comments, PLL math) as comments.
- Delete `board_pinout.h`, remove it from `src/client/boards/stm32f411ce_blackpill/CMakeLists.txt`.
- Update all references:
  - `sim/renode/stm32f411ce_vso.repl` (comment at line ~33)
  - `tools/media/record_emulator_gif.py` (docstring, which already has a stale path)
  - `tools/media/refresh_media.py` (watched-file list; watch `board_config.c` instead)
  - `docs/.media-manifest.json` (re-ack)
  - `docs/build_architecture.md` (graphviz node at line ~115 and the table rows at ~172–173)
  - `docs/future_work/bsp_display_geometry_plan.md` (target-shape diagram, line ~27)
  - the wiring diagram SVGs, if they label the file name.
- Optional: if the wiring documentation benefited from a single pin table, add a pin-map table to the `board_config.c` file header comment.

**Acceptance.** `git grep board_pinout` only finds historical mentions in `docs/agent_archive/`. All builds and E2E pass.

### C4 — Consistent designated-initializer style in `board_config.c`

*Suggested commit:* `style(client): use designated initializers consistently in board_config.c`

**Change.** Every struct and nested struct in `kStm32F411BlackPillConfig` uses `.field = value` designated initializers, with no positional initializers. Nested structs use the same brace/indent shape as `.clock = { ... }` (clang-format decides the final layout). Initialize fields in declaration order of `vsoBoardConfig_t` / the HAL config structs. No functional change, so the firmware `.text`/`.data` sizes should be byte-identical (compare `size` output before and after).

**Acceptance.** Identical firmware sizes and format-check passes.

---

## Host-side guidance (`docs`)

### G1 — Document host C++ file-organization and platform-selection rules

*Suggested commit:* `docs: add host C++ file organization and platform-selection guidance`

Add a section to [`docs/coding_style.md`](../coding_style.md), and reference it from `docs/build_architecture.md`. Rules to codify (refine wording as needed):

1. **One primary class per `.h`/`.cpp` pair**, named after the class (`ServerOptions.h` / `ServerOptions.cpp`). Don't define non-trivial classes or structs privately inside a `.cpp`, even if only one file uses them. Put them in their own pair under the library's private source directory (not under `include/`), so they can be reused, reviewed and unit-tested separately.
   - Exception: a **pImpl `Impl` struct** (`struct Foo::Impl`) whose only purpose is hiding heavy third-party headers (asio, IOKit, Win32) from the public header. It stays in the `.cpp`, because that's what keeps public headers cheap to include. Small trivial aggregates (2–3 fields, no behaviour) may also stay local.
2. **`main.cpp` is thin:** parse options, construct objects, run, and map the result to an exit code. Nothing else. Option parsing, signal/console-control handling, logging setup and factories each go in their own unit.
3. **Minimize includes for incremental builds:** use forward declarations in headers, keep heavy includes (asio, FTXUI, CLI11, platform SDKs) in `.cpp` files, and use pImpl where a public header would otherwise pull them in. A header must include only what its declarations need.
4. **No platform `#ifdef`s in shared sources.** Put platform-specific code behind a small interface or free-function header (`SerialEnumerator.h`) with one implementation file per platform (`SerialEnumerator_windows.cpp`, `_macos.cpp`, `_linux.cpp`, or `_posix.cpp` for shared POSIX code). CMake picks the file with `if(WIN32)` / `if(APPLE)` / `elseif(UNIX)`. Platform `#include`s live only in those files. (Tiny unavoidable cases, like `WIN32_LEAN_AND_MEAN` before a system header in a platform file, are fine.)
5. Naming for private helpers vs public `include/vso/<lib>/` headers, and where tests may include private headers from.

**Acceptance.** Docs build clean. No code changes.

---

## `src/server_transport`

### T1 — Extract common TCP code from client and server transports

*Suggested commit:* `refactor(server_transport): share common TCP stream handling between client and server transports`

**Background (for the commit message and docs).** The two classes exist because their *connection role* differs. `TcpServerTransport` listens/accepts (the server side when the client is a TCP-connected sim). `TcpClientTransport` dials out and auto-reconnects (e.g. the test client, or connecting to a Renode socket bridge). Once a socket is connected, both do the same thing: an io_context thread, async read loop into the `ITransport` RX callback, a serialized write queue, connect/disconnect notifications and orderly shutdown.

**Change.**
- Diff `TcpClientTransport.cpp` and `TcpServerTransport.cpp` (~550 lines each) and extract the shared connected-socket logic into an internal (non-public) class, e.g. `src/server_transport/TcpStreamSession.{h,cpp}` (or `TcpConnection`). It should own the socket, read loop, write queue, callbacks and close semantics.
- Use **composition**: each transport's `Impl` holds a `TcpStreamSession` and only implements its role (accept loop vs connect/backoff loop). Prefer it over inheritance unless inheritance turns out clearly simpler.
- Keep the public headers and behaviour unchanged. Add a short class-level doc comment to both public headers explaining the role split.

**Acceptance.** `TransportTest.TcpClient*`, `Integration.TwoProcessTcpLifecycle`, ASAN/TSAN CI and E2E all pass. Net line count goes down noticeably.

### T2 — `SerialDiscovery` matches on caller-supplied criteria

*Suggested commit:* `refactor(server_transport): make serial discovery match caller-supplied device identity`

**Problem.** `SerialDiscovery` hardcodes VSO strings (`SerialDiscovery.cpp` ~119–121), `kVsoUsbVendorId`/`kVsoUsbProductId` (`SerialDiscovery.h` ~20–24), and STM32-specific tiers ("Generic STM32 Virtual COM Port").

**Change.**
- Add a criteria struct to the public header, e.g.:
  ```cpp
  struct SerialMatchCriteria {
      std::string manufacturer;   // substring, case-insensitive
      std::string product;        // substring, case-insensitive
      std::string serialPrefix;   // prefix, case-insensitive
  };
  ```
  Pass it into the discovery/scoring/resolver entry points (and to `SerialTransport`'s dynamic port resolver if it calls discovery).
- Score purely on advertised names (manufacturer/product/serial). Remove the VID/PID constants and every STM32 mention from `server_transport`. Keep VID/PID only as diagnostic output in `describe()`.
- Callers update in the same commit (unavoidable cross-library touch, keep it minimal): `src/server/main.cpp` (`createAutoSerialTransport`), `src/server_test_client` (if it discovers ports), and `tests/unit/TransportTest.cpp` (`SerialDiscoveryScoringAndSelection`, ~line 481). The server and test client build the criteria from `<vso/wire_protocol/usb_identity.h>` (W1). `server_transport` itself does **not** link `wire_protocol` for this.
- Rewrite the scoring tiers and their tests around name matches: all three match > product+manufacturer > serial prefix only, and so on.

**Acceptance.** `git grep -i "stm32\|0x0483\|kVsoUsb" src/server_transport` is empty. Transport tests pass, including new criteria-driven cases.

### T3 — Per-platform serial enumeration and I/O sources

*Suggested commit:* `refactor(server_transport): split serial enumeration and I/O into per-platform sources`

**Problem.** `SerialDiscovery.cpp` (~800 lines) and `SerialTransport.cpp` (~750 lines) are full of `#ifdef _WIN32` / `__linux__` / `__APPLE__` blocks.

**Change (following G1 rule 4).**
- `SerialDiscovery.cpp` keeps only platform-independent logic: scoring, selection, formatting and string helpers. Enumeration moves behind a private interface, e.g. `SerialEnumerator.h` declaring `std::vector<SerialPortInfo> enumerateSerialPorts();`, implemented in:
  - `SerialEnumerator_windows.cpp` (SetupAPI / registry)
  - `SerialEnumerator_macos.cpp` (IOKit / CoreFoundation)
  - `SerialEnumerator_linux.cpp` (sysfs)
- Treat `SerialTransport.cpp` the same way: extract platform port open/configure/read/write/close into a small private `SerialPortHandle` (or similar) with `_windows.cpp` and `_posix.cpp` implementations.
- `src/server_transport/CMakeLists.txt` selects the sources with `if(WIN32)` / `elseif(APPLE)` / `elseif(UNIX)`. The existing `setupapi` / IOKit link lines move next to their sources.
- No `#if` platform checks remain in shared `.cpp`/`.h` files.

**Acceptance.** `grep -n "#if.*\(_WIN32\|__APPLE__\|__linux__\)" src/server_transport/*.cpp src/server_transport/include -r` only matches inside the `_windows`/`_macos`/`_linux`/`_posix` files (ideally not even there). All three OS CI workflows are green, and `TransportTest.Serial*` plus `Integration.TwoProcessSerialPty` pass.

---

## `src/server`

### S1 — Break up `src/server/main.cpp`

*Suggested commit:* `refactor(server): split main.cpp into options, signal handling, mock VMX and transport factory units`

**Problem.** `main.cpp` (~660 lines) holds three mock VMX classes, a log guard, signal/console handling with `#ifdef`s, timestamp/log-level helpers, serial port listing, the auto-serial transport factory, CLI11 parsing and the run loop.

**Change (following G1).** One `.h`/`.cpp` pair each, in `src/server/` (private, not `include/`, unless tests need them):
- `MockVmx.{h,cpp}` (or `MockAudioSession`, `MockAudioDevice`, `MockVolumeMixer` as separate pairs; the agent picks whichever reads best). Consider exposing it so `ServerSessionTest` can reuse it instead of `tests/unit/FakeVmx.h`; that's optional and can be a later commit.
- `ServerOptions.{h,cpp}`: options struct plus `parseServerOptions(argc, argv)` wrapping CLI11. CLI11 must only be included in `ServerOptions.cpp`.
- `ShutdownSignal.h` with `ShutdownSignal_posix.cpp` / `ShutdownSignal_windows.cpp` (SIGINT/SIGTERM/SIGHUP vs `SetConsoleCtrlHandler`), selected by CMake. Remove the `#ifdef`s from `main.cpp`.
- `Logging.{h,cpp}`: `ScopedLogGuard`, timestamp and log-level formatting.
- `TransportFactory.{h,cpp}`: TCP/serial/auto-serial creation and the serial-port listing used by `--list-ports`.
- `main.cpp` keeps only `throwableMain` wiring and the `main` try/catch, ideally under ~80 lines with minimal includes.
- Add unit tests for `parseServerOptions` (valid combinations, mutually exclusive `--tcp`/`--serial`, defaults). Those are the testability wins the user asked for.

**Acceptance.** Behaviour and CLI are unchanged (`server --help` output matches, apart from intentional fixes). Integration tests and E2E pass.

### S2 — Extract file-private classes into their own files

*Suggested commit:* `refactor(server): move VmxBridge observers and other private classes into their own files`

**Change.**
- `VmxBridge.cpp` (~1250 lines) defines `VmxBridge::MixerObserver`, `DeviceObserver` and `SessionObserver` inline. Move each into its own private `.h`/`.cpp` pair (keep them as nested classes forward-declared in `VmxBridge.h`, or turn them into standalone internal classes, whichever gives cleaner headers). Shrink `VmxBridge.cpp` to the bridge logic.
- `ServerSession.cpp`'s local `DecodedBuf` struct: if it's trivial, leave it (G1 exception); if it has behaviour, extract it.
- Re-check every remaining `src/server/*.cpp` for private non-trivial types and extract them.

**Acceptance.** `ServerSessionTest` and the integration tests pass, with no behaviour change.

---

## `src/server_test_client`

### Q1 — Break up `main.cpp` and extract private types

*Suggested commit:* `refactor(server_test_client): split main.cpp and extract private types into own files`

**Change (following G1, mirroring S1/S2).**
- `main.cpp` (~216 lines): extract `TestClientOptions.{h,cpp}` (CLI11 confined there) and reuse the platform shutdown-signal pattern from S1. Whether to share one implementation between `server` and `server_test_client` is an **open decision**. Recommended: duplicate the small file for now, or put it in a small shared host-utility library only if one already fits.
- `InteractiveRunner.cpp` (~1050 lines): move `MixerRow`, `SelectionKey` and `InteractiveState` into their own headers or pairs, and split rendering, input handling and state-update logic into separate units where natural (e.g. `InteractiveView`, `InteractiveInput`).
- `ClientModel.cpp`: remove the `#ifdef _WIN32` at ~line 1088 using the G1 platform-file pattern.
- Use the T2 criteria built from `usb_identity.h` if the test client discovers serial ports.
- Keep `HeadlessRunner` / `InteractiveRunner` public behaviour unchanged.

**Acceptance.** `ClientModelTest` and the integration tests pass. Interactive mode still runs (sanity-check manually with `server_test_client --tcp` against a local server).

---

## `tests`

### X1 — Platform-abstracted test utilities (no `#ifdef`s)

*Suggested commit:* `refactor(tests): move platform-specific test helpers behind CMake-selected utilities`

**Problem.** `tests/unit/TransportTest.cpp` has `#ifdef __APPLE__` PTY code (lines ~16, 142, 385, 511). `tests/unit/ClientFrontPanelSimTest.cpp` has `#ifdef _WIN32` socket code (lines ~14–241).

**Change.**
- Create `tests/support/` (or `tests/unit/support/`) with small interfaces, e.g.:
  - `PseudoTerminal.h` (open a master/slave PTY pair) with `PseudoTerminal_posix.cpp` and a `PseudoTerminal_windows.cpp` that reports "unsupported" so tests can `GTEST_SKIP()` cleanly instead of being `#ifdef`'d out.
  - `TestSocket.h` (loopback listen/connect/recv/send/close) with `TestSocket_posix.cpp` and `TestSocket_windows.cpp` (Winsock init in the platform file).
- Select the implementations in `tests/CMakeLists.txt` with `if(WIN32)` / `else()`.
- Tests become platform-neutral. Skips are decided at runtime by querying the utility (e.g. `PseudoTerminal::isSupported()`).
- Python integration tests (`tests/integration/*.py`) are out of scope unless they carry platform branching that's easy to centralize. Note it in the commit message if so.

**Acceptance.** No platform `#if` remains in `tests/unit/*Test.cpp`. All three OS CI workflows are green with the same tests running or skipping as before (compare the ctest summaries).

---

## CMake

### K1 — Consistent section structure across CMake files

*Suggested commit:* `build: normalize CMake file structure with consistent section headers`

**Change.**
- Survey all CMake files: `CMakeLists.txt`, `src/CMakeLists.txt`, each `src/*/CMakeLists.txt`, `src/client/boards/*/CMakeLists.txt`, `tests/CMakeLists.txt` and `cmake/*.cmake`.
- Define a standard section order with labelled banner comments, matching the style already used around the `FetchContent` calls, e.g.:
  1. `# ==== Options & Cache Variables ====`
  2. `# ==== Dependencies (FetchContent / find_package) ====`
  3. `# ==== Sources ====` (including the platform-selected source lists from T3/S1/X1)
  4. `# ==== Target Definition ====`
  5. `# ==== Include Directories ====`
  6. `# ==== Link Libraries ====`
  7. `# ==== Compile Features & Options ====`
  8. `# ==== Tests / Install / Custom Commands ====`
  
  Omit sections a file doesn't need, but keep the relative order.
- Factor out the warning-flag lists repeated across `client_*` libraries (`-Wall -Wextra -Wpedantic -Werror -Wshadow -Wmissing-prototypes -Wstrict-prototypes`, the `/W4 /WX` MSVC variant) into a helper function in `cmake/` (e.g. `vso_enable_strict_c_warnings(<target>)` / `vso_enable_strict_cxx_warnings(<target>)`).
- Document the convention briefly in `docs/build_architecture.md`.
- Pure restructuring: the configured targets, flags and link graph must be identical. Compare `cmake --build --preset <p> -- -n` / `compile_commands.json` before and after for one host and one firmware preset.

**Acceptance.** All presets configure and build on all three CI OSes with identical compile flags. The docs dependency graph is unchanged.

---

## Open Decisions Summary (confirm with the user before or while executing)

| Task | Decision | Recommendation |
| :-- | :-- | :-- |
| O1 | Null-check helper macro vs full function-generator macros | Null-check helper (keeps signatures visible to IDEs and Doxygen) |
| D1 | Allow empty serial prefix? | Allow `""` (no prefix), reject `NULL` |
| D2 | Expose BGR/mirror flags in the agnostic config? | Only if the Black Pill config needs them to reproduce today's MADCTL |
| T1 | Composition vs inheritance for shared TCP code | Composition (`TcpStreamSession` member in each `Impl`) |
| S1/Q1 | Share shutdown-signal code between `server` and `server_test_client`? | Duplicate the small file for now; revisit in K1 or later |
| G1 | pImpl `Impl` structs stay in `.cpp`? | Yes, explicitly allowed (they protect the include graph) |
