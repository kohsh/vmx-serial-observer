# VMX Deck

| Workflow | CMake Generators | Host & Firmware Coverage | Tests & Simulation |
| :--- | :--- | :--- | :--- |
| [![Ubuntu CI](https://github.com/kohsh/vmx-deck/actions/workflows/ci-ubuntu.yml/badge.svg)](https://github.com/kohsh/vmx-deck/actions/workflows/ci-ubuntu.yml) | `Unix Makefiles` · `Ninja` | Host Debug/Release + ASan/UBSan + TSan + `client_front_panel_sim` (FetchContent SDL2) + STM32F411CE `client.elf` (FetchContent Arm GCC) | Full CTest (Tiers 1–4) per generator + **Renode Full-ELF E2E (7/7)** |
| [![macOS CI](https://github.com/kohsh/vmx-deck/actions/workflows/ci-macos.yml/badge.svg)](https://github.com/kohsh/vmx-deck/actions/workflows/ci-macos.yml) | `Unix Makefiles` · `Ninja` | Host Debug/Release + ASan/UBSan + TSan + `client_front_panel_sim` + STM32F411CE `client.elf` (FetchContent Arm GCC) | Full CTest (Tiers 1–4, incl. PTY) per generator + **Renode Full-ELF E2E (7/7)** |
| [![Windows CI](https://github.com/kohsh/vmx-deck/actions/workflows/ci-windows.yml/badge.svg)](https://github.com/kohsh/vmx-deck/actions/workflows/ci-windows.yml) | `Visual Studio 17 2022` · `Ninja` | Host Debug/Release (MSVC `/W4 /WX`) + `client_front_panel_sim.exe`/`SDL2.dll` + STM32F411CE `client.elf` (VS Ninja bridge & direct Ninja) | Full CTest (Tiers 1–4) per generator + **Renode Full-ELF E2E (7/7)** |
| [![Docs](https://github.com/kohsh/vmx-deck/actions/workflows/docs.yml/badge.svg)](https://kohsh.github.io/vmx-deck/) | — | Strict zero-warning Doxygen HTML + Graphviz architecture diagrams (`WARN_AS_ERROR = FAIL_ON_WARNINGS`) | Auto-deployed to GitHub Pages |

Cross-platform host audio-mixer server, **STM32F411CE FreeRTOS** hardware client (GMT020-02 320×240 IPS LCD + dual rotary encoders), and **full-ELF Renode hardware emulator** built on [`vmx`](https://kohsh.github.io/vmx/) and a shared, zero-allocation **C11** binary wire protocol (COBS + CRC-16/CCITT-FALSE + `vmxdeck_uq1_15_t` fixed-point volume/peak encoding).

### Full-ELF STM32F411CE Emulator (Exact `client.elf` + Real FreeRTOS `V11.3.3`)

![STM32F411CE Full-ELF Renode Emulator Demo](docs/emulator_demo.gif)

*Live capture from the exact cross-compiled ARM Cortex-M4F `client.elf` executing inside [Renode](https://renode.io/) against `server --mock-mixer` over emulated `USART1`: real FreeRTOS `V11.3.3` scheduling (`ProtocolTask`, `InputTask`, `DisplayTask`), `SPI1`+`DMA2_Stream3` ST7789VW rendering, `TIM3`/`TIM4` encoder detents, `PB3`/`PB8` debounced buttons, live `TIM2_CH2` PWM backlight dimming, `PC13` sync LED, all 5 UI modes (including FreeRTOS heap/stack high-water marks), and long-press sleep/wake.*

### Host Server & Interactive TUI Mock Client

![VMX Deck Host Demo](docs/demo.gif)

*Top pane: `server` (`server/main.cpp`) live client-impression logging (`VMXDECK_MSG_CLIENT_HELLO` → `VMXDECK_MSG_SERVER_HELLO`, snapshots, `vmxdeck_uq1_15_t` volume/mute commands, reboot resyncs, and session disconnects). Bottom pane: `server_test_client` (`server_test_client/main.cpp`) interactive FTXUI front-end (`vmxdeck::server_test_client::runInteractive()`) with live devices/sessions, peak meters, transport counters, and color-coded serial protocol feed.*

## Components

The repository is organized by subsystem under `src/` (plus automated tests under `tests/` and Renode emulation under `sim/`). Each subfolder defines explicit CMake library and/or executable targets backed by either **C11** (shared with STM32 firmware) or **C++20** (host applications and tests):

| Subfolder | CMake Target (Alias) | Kind | Language | Build Preset (`VMXDECK_TARGET`) | Key Symbols & Purpose |
| :--- | :--- | :--- | :---: | :---: | :--- |
| [`src/wire_protocol/`](https://github.com/kohsh/vmx-deck/tree/main/src/wire_protocol) | `vmxdeck_wire_protocol` (`vmxdeck::wire_protocol`) | Static Library | **C11** | `host` & `firmware` | Zero-allocation wire ABI (`vmx_serial_if.h`), COBS (`vmxDeckCobsEncode()`, `vmxDeckCobsDecode()`), CRC-16 (`vmxDeckCrc16()`), streaming decoder (`vmxDeckFrameDecoder_t`, `vmxDeckFrameEncode()`, `vmxDeckFrameDecoderFeed()`), and little-endian codec (`vmxDeckEncodeMessage()`, `vmxDeckDecodePacket()`, `vmxDeckUq115_t`). |
| [`src/client_hal/`](https://github.com/kohsh/vmx-deck/tree/main/src/client_hal) | `vmxdeck::client_hal_if`, `vmxdeck::client_hal`, `vmxdeck::client_hal_startup` | Static Libraries | **C11** | `host` & `firmware` | Platform-independent client HAL interface & factory library ([`vmxdeck_client_hal`](https://kohsh.github.io/vmx-deck/group__vmxdeck__client__hal.html)) with opaque handles (`vmxDeckHal*Create()`), dispatched via `VMXDECK_HAL_BACKEND` (`stm32f4` in `src/client_hal/stm32f4/`, host stub in `src/client_hal/host/`, ready for future ESP32/Arduino/RP2040 backends). Zero vendor header leakage (`PRIVATE` STM32CubeF4/CMSIS). |
| [`src/client_os/`](https://github.com/kohsh/vmx-deck/tree/main/src/client_os) | `vmxdeck::client_os_if`, `vmxdeck::client_os` | Static Libraries | **C11** | `host` (`client_os_if`) & `firmware` | Standalone client OS abstraction library separate from the HAL ([`vmxdeck_client_os`](https://kohsh.github.io/vmx-deck/group__vmxdeck__client__os.html)) with opaque handles (`vmxDeckOsCreate()`), dispatched via `VMXDECK_OS_BACKEND` (`freertos` in `src/client_os/freertos/`, ready for future Zephyr/CMSIS-RTOS2/POSIX backends). Zero RTOS header leakage (`PRIVATE` FreeRTOS-Kernel). |
| [`src/client_core/`](https://github.com/kohsh/vmx-deck/tree/main/src/client_core) | `vmxdeck_client_core` (`vmxdeck::client_core`) | Static Library | **C11** | `host` & `firmware` | Portable zero-allocation embedded client core ([`vmxdeck_client_core`](https://kohsh.github.io/vmx-deck/group__vmxdeck__client__core.html)): audio state mirror ([`vmxdeck_client_state`](https://kohsh.github.io/vmx-deck/group__vmxdeck__client__state.html): `vmxDeckClientState_t`), protocol engine ([`vmxdeck_client_proto`](https://kohsh.github.io/vmx-deck/group__vmxdeck__client__proto.html): `vmxDeckClientProto_t`), 5-mode input controller ([`vmxdeck_client_app`](https://kohsh.github.io/vmx-deck/group__vmxdeck__client__app.html): `vmxDeckClientApp_t`), and lean 320×240 RGB565 strip-buffered UI renderer ([`vmxdeck_client_ui`](https://kohsh.github.io/vmx-deck/group__vmxdeck__client__ui.html): `vmxDeckUiRender()`). |
| [`src/client_drivers/`](https://github.com/kohsh/vmx-deck/tree/main/src/client_drivers) | 6 standalone driver libs (`vmxdeck::driver_*`) | Static Libraries | **C11** | `host` & `firmware` | Stateless, host-testable peripheral drivers ([`vmxdeck_client_drivers`](https://kohsh.github.io/vmx-deck/group__vmxdeck__client__drivers.html)) owning their `vmxDeckHal*Obj_t` resources and ISR callbacks via `vmxdeck::client_hal` and `vmxdeck::client_os_if`: `vmxdeck::driver_led`, `vmxdeck::driver_backlight`, `vmxdeck::driver_encoder`, `vmxdeck::driver_st7789`, `vmxdeck::driver_serial_uart`, and `vmxdeck::driver_serial_usb`. Zero globals; every call takes a device pointer. |
| [`src/client/`](https://github.com/kohsh/vmx-deck/tree/main/src/client) | `vmxdeck::board` + `client` (`client.elf`) | BSP + Firmware ELF | **C11** (+ ARM ASM) | `firmware` | Board-agnostic embedded firmware application ([`vmxdeck_client_firmware`](https://kohsh.github.io/vmx-deck/group__vmxdeck__client__firmware.html)) linking `vmxdeck::board` (`VMXDECK_BOARD=stm32f411ce_blackpill` under `src/client/boards/`), `vmxdeck::client_hal`, `vmxdeck::client_os`, `vmxdeck::client_drivers`, `vmxdeck::client_core`, and `vmxdeck::wire_protocol`: single global object tree (`vmxDeckSystem_t gVmxDeckSystem` in `system_context.h`), immutable BSP contract (`board.h`), and dedicated per-task files in `src/client/tasks/` (`task_protocol.c`, `task_input.c`, `task_display.c`). |
| [`src/server_transport/`](https://github.com/kohsh/vmx-deck/tree/main/src/server_transport) | `vmxdeck_server_transport` (`vmxdeck::server_transport`) | Static Library | **C++20** | `host` | Standalone Asio byte-stream abstraction (`vmxdeck::server_transport::ITransport`, `vmxdeck::server_transport::TransportCallbacks`) with `vmxdeck::server_transport::TcpServerTransport`, the multi-client `vmxdeck::server_transport::TcpListener`, `vmxdeck::server_transport::TcpClientTransport`, `vmxdeck::server_transport::SerialTransport` (Windows `COM*`, macOS `/dev/cu.*` & PTYs), `vmxdeck::server_transport::SerialPortWatcher` (reports VMX Deck ports as they come and go), and `vmxdeck::server_transport::InMemoryTransport`. |
| [`src/web_client/`](https://github.com/kohsh/vmx-deck/tree/main/src/web_client) | `vmxdeck_web_client` (`vmxdeck::web_client`), `vmxdeck_web_client.wasm` | Static Library, WebAssembly | **C11** | `host` & `web` | The browser's wire client: a small C API over `vmxdeck::client_core` (feed bytes, tick, take bytes to send, read devices and sessions, set volume and mute), compiled by the `web` preset into a 22 KB standalone `.wasm` with no imports, plus the touch mixer page in `page/` that drives it. |
| [`src/web_service/`](https://github.com/kohsh/vmx-deck/tree/main/src/web_service) | `vmxdeck_web_service` (`vmxdeck::web_service`) | Static Library | **C++20** | `host` | `vmxdeck::web_service::WebListener`: serves the web mixer page over HTTP and hands out each WebSocket on `/ws` as an `ITransport`, on [Crow](https://github.com/CrowCpp/Crow) (header-only, standalone Asio). |
| [`src/web_assets/`](https://github.com/kohsh/vmx-deck/tree/main/src/web_assets) | `vmxdeck_web_assets` (`vmxdeck::web_assets`) | Static Library | **C++20** | `host` | The page and the `.wasm`, embedded in the host binary at build time (`vmxdeck::web_assets::findWebAsset()`), so there is nothing to install beside it. |
| [`src/mixer_mock/`](https://github.com/kohsh/vmx-deck/tree/main/src/mixer_mock) | `vmxdeck_mixer_mock` (`vmxdeck::mixer_mock`) | Static Library | **C++20** | `host` | Synthetic `vmx::VolumeMixer` (`vmxdeck::mixer_mock::MockVolumeMixer`) with animated devices and sessions, behind `server --mock-mixer`. |
| [`src/mixer_host/`](https://github.com/kohsh/vmx-deck/tree/main/src/mixer_host) | `vmxdeck_mixer_host` (`vmxdeck::mixer_host`) | Static Library | **C++20** | `host` | `vmxdeck::mixer_host::MixerHost`: the one vmx mixer every observer shares, with `vmxdeck::mixer_host::PeakRateRequest` arbitrating its mixer-wide peak rate. |
| [`src/local_mixer/`](https://github.com/kohsh/vmx-deck/tree/main/src/local_mixer) | `vmxdeck_local_mixer` (`vmxdeck::local_mixer`) | Static Library | **C++20** | `host` | `vmxdeck::local_mixer::LocalMixerObserver`: the tray apps' own observer, with a UI-grade model (full names, icons, float volumes) read through a pull API. |
| [`src/server/`](https://github.com/kohsh/vmx-deck/tree/main/src/server) | `vmxdeck_server_core` (`vmxdeck::server_core`) | Static Library | **C++20** | `host` | Reusable host server library ([`vmxdeck_server`](https://kohsh.github.io/vmx-deck/group__vmxdeck__server.html)) bridging [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html) (`vmxdeck::server::VmxBridge`) and the protocol session state machine (`vmxdeck::server::ServerSession`). |
| [`src/host_service/`](https://github.com/kohsh/vmx-deck/tree/main/src/host_service) | `vmxdeck_host_service` (`vmxdeck::host_service`) | Static Library | **C++20** | `host` | `vmxdeck::host_service::ClientHost`: serves VMX Deck devices over serial, clients over TCP and browsers over WebSocket, several at once, each with its own session on the shared mixer, and reports each source's and client's status. |
| [`src/app_core/`](https://github.com/kohsh/vmx-deck/tree/main/src/app_core) | `vmxdeck_app_core` (`vmxdeck::app_core`), `vmxdeck_app_core_sdk` | Static Library, macOS dylib | **C++20** | `host` | `vmxdeck::app_core::AppCore`: the shared mixer, the app UI's observer and the `ClientHost` behind one handle the native apps bind to (no exceptions, plain values, a C wake callback). |
| [`apps/macos/`](https://github.com/kohsh/vmx-deck/tree/main/apps/macos) | `VMX Deck.app` (SwiftPM: `VmxDeckKit`, `VmxDeckMenuBar`) | macOS app | **Swift 6** | macOS 26+ | The menu bar app: per-device and per-app volume, mute and peaks, the serial and network client status, and settings. Swift binds to `AppCore` through C++ interop. |
| [`apps/windows/`](https://github.com/kohsh/vmx-deck/tree/main/apps/windows) | `VmxDeckBridge.dll` (`vmxdeck_bridge`), `VmxDeckKit`, `VmxDeckMixer.exe` | Windows app | **C++/CLI**, **C# (.NET 10)** | Windows 10 2004+ | The tray app: the same mixer, connections and settings in a WinUI 3 flyout styled after the Windows 11 volume flyout. C# binds to `AppCore` through a C++/CLI (`/clr:netcore`) bridge. |
| [`src/server/`](https://github.com/kohsh/vmx-deck/tree/main/src/server) | `server` (`server/main.cpp`) | Executable | **C++20** | `host` | Host daemon CLI serving OS audio (Windows WASAPI / macOS CoreAudio) or `--mock-mixer` to VMX Deck devices over serial, clients over TCP and (with `--web`) the web mixer page and its browsers, several at once, through `vmxdeck::host_service::ClientHost`. |
| [`src/server_test_client/`](https://github.com/kohsh/vmx-deck/tree/main/src/server_test_client) | `vmxdeck_server_test_client_core` (`vmxdeck::server_test_client`) | Static Library | **C++20** | `host` | FTXUI-free client protocol state machine and audio mirror ([`vmxdeck_server_test_client`](https://kohsh.github.io/vmx-deck/group__vmxdeck__server__test__client.html): `vmxdeck::server_test_client::ClientModel`, `vmxdeck::server_test_client::ClientSnapshot`), shared by `server_test_client` and `vmxdeck_unit_tests`. |
| [`src/server_test_client/`](https://github.com/kohsh/vmx-deck/tree/main/src/server_test_client) | `server_test_client` (`server_test_client/main.cpp`) | Executable | **C++20** | `host` | Host mock client providing the interactive FTXUI TUI (`vmxdeck::server_test_client::runInteractive()`) and scripted `--headless` CLI (`vmxdeck::server_test_client::runHeadless()`). |
| [`src/client_front_panel_sim/`](https://github.com/kohsh/vmx-deck/tree/main/src/client_front_panel_sim) | `vmxdeck_client_front_panel_sim_core` (`vmxdeck::client_front_panel_sim`) | Static Library | **C++20** | `host` | SDL2-free testable core ([`vmxdeck_client_front_panel_sim`](https://kohsh.github.io/vmx-deck/group__vmxdeck__client__front__panel__sim.html)) for the Renode virtual front panel: `vmxdeck::client_front_panel_sim::FrameStreamParser`, `vmxdeck::client_front_panel_sim::FrontPanelInputController`, and threaded loopback `vmxdeck::client_front_panel_sim::RenodeBridgeClient`. |
| [`src/client_front_panel_sim/`](https://github.com/kohsh/vmx-deck/tree/main/src/client_front_panel_sim) | `client_front_panel_sim` (`client_front_panel_sim/main.cpp`) | Executable | **C++20** | `host` | SDL2 virtual hardware front-panel GUI (SDL2 auto-fetched via CMake `FetchContent` when not installed locally) wrapping `vmxdeck::client_front_panel_sim` and connecting to Renode ([`VmxDeckFrontPanel.cs`](https://github.com/kohsh/vmx-deck/blob/main/sim/renode/VmxDeckFrontPanel.cs)) to display the live emulated 320×240 LCD, `TIM2` PWM backlight dimming, `PC13` LED, and two interactive rotary knobs. |
| [`tests/`](https://github.com/kohsh/vmx-deck/tree/main/tests) | `vmxdeck_unit_tests` | Test Executable | **C++20** | `host` | GoogleTest/GoogleMock unit suite covering `vmxdeck_wire_protocol`, `vmxdeck_client_core`, `vmxdeck_client_front_panel_sim_core`, `vmxdeck_server_transport`, `vmxdeck::server`, and `vmxdeck::server_test_client` (paired with Python 3 two-process CTest drivers in [`tests/integration/`](https://github.com/kohsh/vmx-deck/tree/main/tests/integration)). |

See the [Build Architecture](https://kohsh.github.io/vmx-deck/group__build__architecture.html) topic in the hosted HTML docs (source: [`docs/build_architecture.md`](https://github.com/kohsh/vmx-deck/blob/main/docs/build_architecture.md)) for clickable dual-toolchain dependency graphs, header encapsulation walls, and the full project-tree visibility matrix.

## Quick Start (All-in-One Keyboard TUI Workbench)

![VMX Deck Unified TUI Workbench Demo](docs/workbench_demo.gif)

Run [`vmxdeck.py`](https://github.com/kohsh/vmx-deck/blob/main/vmxdeck.py) from the repository root to open the unified **keyboard-driven TUI workbench** (with automatic platform prerequisite checks/installation for macOS, Linux, and Windows):

- **Unified Build & Launch View:** Build actions, independent Doxygen docs (no C/C++ build required), Renode emulation, the desktop apps and the web mixer, paired TCP/Serial PTY sessions, standalone tools, and CTests live in one arrow-key workbench.
- **Live Availability Gating:** Launch items whose required CMake targets or tools aren't ready yet appear **grayed out** with exact `[needs: ...]` badges — pressing `Enter` on any grayed-out item offers one-keystroke build-or-install on demand.
- **Interactive TUI Controls:** `↑`/`↓` (`k↑`/`j↓`) navigate, `Enter` run/build-on-demand, `Tab` switch Debug ↔ Release presets live, `b` open the multi-select CMake preset checklist, `p` open the prerequisite auto-installer, and interactive forms configure paired TCP/Serial PTY, standalone, and CTest runs.

```console
# Launch the unified keyboard TUI workbench (checks missing prereqs on startup)
python3 vmxdeck.py

# Or run a specific stage / named recipe directly
python3 vmxdeck.py --check                 # Check platform prerequisites only
python3 vmxdeck.py --build standard        # Build host-debug + firmware-debug
python3 vmxdeck.py --run docs              # Build Doxygen HTML directly (independent of C++ builds)
python3 vmxdeck.py --run check-media       # Check if README demo GIFs are stale vs. top-of-tree code
python3 vmxdeck.py --run refresh-media     # Re-capture all README demo GIFs & update manifest
python3 vmxdeck.py --run emu-mock          # Launch Renode + SDL2 front panel (--mock-mixer)
python3 vmxdeck.py --run e2e               # Run headless 7-check Full-ELF Renode E2E suite
python3 vmxdeck.py --run flash             # Flash client.elf via WeAct Mini Debugger (SWD)
python3 vmxdeck.py --run debug-uart        # Stream live STM32 debug logs from Mini Debugger USART1
python3 vmxdeck.py --run paired-tcp-mock   # Launch paired server + FTXUI TUI over TCP
python3 vmxdeck.py --run paired-serial-mock # Launch paired server + FTXUI TUI over bridged PTY
python3 vmxdeck.py --build apps            # Build the web .wasm and this platform's app SDK preset
python3 vmxdeck.py --run web-mixer         # Serve the phone/tablet web mixer on port 8080 (mock mixer)
python3 vmxdeck.py --run macos-app-open    # Build, sign and open the macOS menu bar app
python3 vmxdeck.py --run windows-app-open  # Build and start the Windows tray app (windows-test runs its C# tests)
python3 vmxdeck.py --plain                 # Force plain numbered-menu fallback (non-TUI)
python3 vmxdeck.py --list-recipes          # List all direct --run recipes
```

## Prerequisites

All C/C++ build-time dependencies — including **CLI11**, **fmt**, **vmx**, **Asio**, **FTXUI**, **GoogleTest**, **SDL2**, **stm32-cmake**, **STM32CubeF4 CMSIS & HAL**, **FreeRTOS-Kernel**, and the **Arm GNU Toolchain (`arm-none-eabi-gcc`)** — are resolved automatically via CMake `FetchContent` (reusing system installations when already present):

- **Common:** CMake 3.21+ and Git
- **Host (`VMXDECK_TARGET=host`):** A C++20 compiler (MSVC on Windows, Apple Clang / Xcode Command Line Tools on macOS, GCC/Clang on Linux) and Python 3 (for integration tests & emulator launcher).
- **Firmware (`VMXDECK_TARGET=firmware`, STM32F411CE):** No manual downloads required — CMake auto-discovers an existing `arm-none-eabi-gcc` (or `STM32_TOOLCHAIN_PATH`) and automatically fetches the official Arm GNU Toolchain `13.2.rel1` archive via `FetchContent` when absent. On Windows, the default Visual Studio generator is supported cleanly via a transparent CMake Ninja bridge (using Visual Studio's bundled Ninja or fetching `ninja` via `FetchContent`).
- **Web mixer (`VMXDECK_TARGET=web`, optional):** Emscripten and Node 22+ (e.g. `brew install emscripten node`). CMake finds Emscripten through `EMSCRIPTEN_ROOT`, `$EMSDK`, or `em-config` on `PATH`.
- **Full-ELF Hardware Emulation & Flashing (Runtime Tools):**
  - [**Renode**](https://renode.io/) (`v1.17+`, native Apple Silicon macOS / Linux / Windows portable releases) for Tier 5 emulation (`vmxdeck.py` can install portable Renode automatically).
  - **OpenOCD** (or `probe-rs` / `pyocd` / `dfu-util`) to flash physical Black Pill hardware.

## Building

The CMake project separates builds by toolchain (`VMXDECK_TARGET=host` vs. `VMXDECK_TARGET=firmware`) using [`CMakePresets.json`](https://github.com/kohsh/vmx-deck/blob/main/CMakePresets.json).

Available presets:
- **Host:** `host-debug`, `host-release`, `host-asan`, `host-tsan`
- **Firmware (STM32F411CE):** `firmware-debug`, `firmware-release`
- **WebAssembly:** `web` (Emscripten; the web client's `.wasm` and the C tests under Node)

```console
# Host build (server, server_test_client, client_front_panel_sim, and vmxdeck_unit_tests)
cmake --preset host-debug
cmake --build --preset host-debug --parallel

# Firmware build (STM32F411CE FreeRTOS client.elf — works on Linux, macOS, and Windows including Visual Studio)
cmake --preset firmware-debug
cmake --build --preset firmware-debug --parallel
```

## Full-ELF STM32F411CE Emulation (Renode + Virtual Front Panel)

Rather than maintaining a separate host simulator build that bypasses FreeRTOS and HAL drivers, this repository emulates the **exact cross-compiled `build/firmware-debug/src/client/client.elf`** inside [Renode](https://renode.io/) with zero `#ifdef SIMULATOR` divergence:

- **Emulated Silicon ([`sim/renode/stm32f411ce_vmxdeck.repl`](https://github.com/kohsh/vmx-deck/blob/main/sim/renode/stm32f411ce_vmxdeck.repl)):** ARM Cortex-M4F + FPU, 512 KB Flash, 128 KB SRAM, NVIC (`96 MHz` SysTick), `TIM11` HAL 1 kHz timebase, `USART1` (`PA9`/`PA10`), `SPI1` + `DMA2_Stream3`, `TIM3`/`TIM4` quadrature timers, `TIM2_CH2` PWM (`PA1`), and `GPIOA`/`B`/`C`.
- **Virtual Hardware Bridge ([`sim/renode/VmxDeckFrontPanel.cs`](https://github.com/kohsh/vmx-deck/blob/main/sim/renode/VmxDeckFrontPanel.cs)):** Decodes live ST7789VW SPI commands (`SWRESET`, `SLPOUT`, `COLMOD`, `MADCTL`, `INVON`, `DISPON`, `CASET`, `RASET`, `RAMWR`), reads `TIM2->CCR2` PWM duty and `PC13`, streams the RGB565 framebuffer (sized by the panel's `width:` / `height:` in the `.repl`, 320×240 for the Black Pill) to `client_front_panel_sim` over localhost TCP, and injects quadrature detents and `PB3`/`PB8` button transitions back into the MCU.
- **Live Audio Control:** Bridges emulated `USART1` directly to the real host `server` executable — you can control either synthetic `--mock-mixer` audio or your **live macOS CoreAudio / Windows WASAPI mixer** from the emulated STM32!

### One-Command Launch

```console
# Launch server (--mock-mixer) + Renode (client.elf) + SDL2 virtual front panel
python3 sim/run_emulator.py --mock-mixer

# Or control your real macOS CoreAudio / Windows WASAPI audio mixer live!
python3 sim/run_emulator.py

# Attach to an already-running server on 127.0.0.1:9000
python3 sim/run_emulator.py --no-server

# Run the automated 7-check headless full-ELF E2E verification suite
python3 sim/renode/run_e2e.py
```

### Virtual Front-Panel Controls (`client_front_panel_sim`)

| Control | Mouse Action | Keyboard Shortcut | Firmware Hardware Signal |
| :--- | :--- | :--- | :--- |
| **K1 Rotate (Select / Page)** | Hover K1 + Wheel, or Click-Drag | `W` / `S` or `↑` / `↓` | Quadrature pulses → `TIM4` (`PB6`/`PB7`) |
| **K1 Push (Cycle 5 Modes)** | Left-Click K1 | `Tab` or `Enter` | Active-low switch → `PB8` (`20 ms` debounce) |
| **K1 Long-Press (Sleep / Wake)** | Hold Left-Click K1 (≥ 700 ms) or Right-Click K1 | `L` | `PB8` held ≥ `VMXDECK_BTN_LONG_PRESS_MS` (`700 ms`) |
| **K2 Rotate (Volume / Adjust)** | Hover K2 + Wheel, or Click-Drag | `A` / `D` or `←` / `→` | Quadrature pulses → `TIM3` (`PB4`/`PB5`) |
| **K2 Push (Mute / Apply)** | Left-Click K2 | `M` or `Space` | Active-low switch → `PB3` (`20 ms` debounce) |
| **Capture 320×240 Screenshot** | — | `F12` | Saves native RGB565 frame (`vmxdeck_lcd_capture.bmp`) |

## STM32F411CE Hardware Wiring & UI Modes

The firmware targets a **WeAct STM32F411CEU6 Black Pill** (`board_config.c`) paired with a **GMT020-02 2.0-inch 320×240 IPS TFT LCD (ST7789VW)** and **two 5-pin rotary encoder switches**. All 6 LCD signals sit consecutively along the Black Pill right header (`PA7`/`PA5`/`PA4`/`PA3`/`PA2`/`PA1` with `TIM2_CH2` PWM) in direct alignment with the GMT020-02 header, all 6 encoder signals sit consecutively along the left header (`PB3`–`PB8`), and SWD (`PA13`/`PA14`), `USART1` (`PA9`/`PA10`), USB-C (`PA11`/`PA12`), `PC13`, and `PA0` remain completely conflict-free:

![STM32F411CE Wiring Schematic](docs/wiring_diagram.svg)

For bench assembly on **two side-by-side 30-row (400-tie-point) breadboards** (columns `a–e` / `f–j` with dual `3.3 V` / `GND` power rails and a hole-to-hole checklist):

![STM32F411CE Dual 30-Row Breadboard Wiring Layout](docs/breadboard_wiring_diagram.svg)

All 5 application modes (**Mixer List**, **Focus Big VU**, **Console Fader Bank**, **Settings**, and **Link Diagnostics**) plus the **Waiting for Host** screen (rendered via `vmxdeck_ui_render()` into ping-pong 320×24 RGB565 DMA strips, leaving an LVGL-compatible `vmxdeck_st7789_flush_rect()` boundary):

![STM32F411CE Firmware UI Modes](docs/firmware_modes.png)

### Flashing & Two-Cable Development Setup (WeAct Studio Mini Debugger + Native USB-C)

On physical STM32F411CE hardware, **production host communication and debugging are strictly separated across two interfaces**:

- **Production Link (Black Pill Native USB-C — `PA11`/`PA12`):** The **only** officially supported production transport. Provides 5 V board power and enumerates driverlessly as **`VMX Deck Audio Controller`** (`0483:5740`, `VXD-<UID>`). On real STM32 silicon, the firmware never falls back to `USART1` for protocol traffic, and `server` auto-detection ignores debug probes.
- **Development / Debug Link (WeAct Studio Mini Debugger — SWD + `USART1`):** Used **exclusively** for SWD flashing (`PA13`/`PA14`) and human-readable firmware debug console logging over `USART1` (`PA9`/`PA10` @ 115200 8N1). Development therefore uses **two USB cables** simultaneously — **leave the Mini Debugger `3V3` wire unplugged** so the Black Pill is powered cleanly from its own USB-C port (always keep `GND` connected).

*(In Renode full-ELF emulation, where STM32 USB OTG FS silicon is absent, the same `client.elf` binary automatically detects `!vmxdeck_serial_usb_is_present()` and routes the VMX Deck wire protocol over emulated `USART1`.)*

| WeAct Studio Mini Debugger Pin | WeAct Black Pill Pin | Function / Notes |
| :--- | :--- | :--- |
| **`SWDIO`** | **`PA13` (`SWDIO`)** | SWD bidirectional data |
| **`SWCLK`** | **`PA14` (`SWCLK`)** | SWD clock |
| **`GND`** | **`GND`** | Common ground (always required) |
| **`3V3`** | **Leave unplugged** | Omit when Black Pill is powered via its native USB-C port (never dual-power `3V3`) |
| *`NRST` (optional)* | *`NRST`* | Optional hardware reset line (software `sysresetreq` works with 3-wire SWD) |
| *`TX` (Debug Console)* | *`PA10` (`USART1_RX`)* | Mini Debugger CDC UART (115200 8N1) — reserved for firmware debug console |
| *`RX` (Debug Console)* | *`PA9` (`USART1_TX`)* | Streams timestamped `[VMX Deck]` firmware boot, USB-C, and link-state logs |

#### Option A — Guided Flashing & Debug Console via `vmxdeck.py` (Recommended)

Open `python3 vmxdeck.py`, install **OpenOCD** via `[p]` if not already installed (`brew install open-ocd` on macOS, `sudo apt install openocd` on Ubuntu/Debian), and select **`Flash Firmware to Hardware...`** or **`Firmware Debug Console...`** (or run directly from the CLI):

```console
# Build firmware-debug and flash via SWD (auto-detects ST-Link V2-1 or CMSIS-DAP)
python3 vmxdeck.py --build firmware
python3 vmxdeck.py --run flash

# Stream timestamped STM32F411CE debug logs from the Mini Debugger UART (115200 8N1)
python3 vmxdeck.py --run debug-uart

# Or flash the size-optimized Release ELF
python3 vmxdeck.py --firmware-preset firmware-release --run flash
```

#### Option B — Manual Flash Commands (OpenOCD, `probe-rs`, `pyocd`, or USB-C DFU)

```console
# 1a. OpenOCD + WeAct Studio Mini Debugger (ST-Link V2-1 variant, hla_swd)
openocd -f interface/stlink.cfg -c "transport select hla_swd" -c "adapter speed 1000" \
        -f target/stm32f4x.cfg \
        -c "program build/firmware-debug/src/client/client.elf verify reset exit"

# 1b. OpenOCD + WeAct Studio Mini Debugger (CMSIS-DAP variant, swd)
openocd -f interface/cmsis-dap.cfg -c "transport select swd" -c "adapter speed 1000" \
        -f target/stm32f4x.cfg \
        -c "program build/firmware-debug/src/client/client.elf verify reset exit"

# 2. probe-rs (alternative fast CMSIS-DAP / ST-Link flasher)
probe-rs download --chip STM32F411CEUx build/firmware-debug/src/client/client.elf
probe-rs reset --chip STM32F411CEUx

# 3. pyocd (alternative Python CMSIS-DAP flasher)
pyocd flash -t stm32f411ceux -f 1000k build/firmware-debug/src/client/client.elf

# 4. USB-C DFU Bootloader fallback (no SWD dongle needed: hold BOOT0, tap NRST, release BOOT0)
arm-none-eabi-objcopy -O binary build/firmware-debug/src/client/client.elf build/firmware-debug/src/client/client.bin
dfu-util -a 0 -s 0x08000000:leave -D build/firmware-debug/src/client/client.bin
```

> **_TIP (Linux USB permissions):_** If OpenOCD reports `unable to open CMSIS-DAP device` on Linux, add a udev rule (`SUBSYSTEM=="usb", ATTR{idVendor}=="0d28", ATTR{idProduct}=="0204", MODE="0666"` and `TAG+="uaccess"`) in `/etc/udev/rules.d/60-cmsis-dap.rules` and run `sudo udevadm control --reload-rules && sudo udevadm trigger` (then replug the debugger).

## macOS Menu Bar App

**VMX Deck** lives in the menu bar. It shows the output device and every app playing on it, each with volume, mute and a live peak meter. It also hosts the serial bridge for VMX Deck devices and, when you allow them, network clients and the web mixer, so you don't need to run `server`. It shows each connection's status.

<p align="center"><img src="docs/macos_menu_bar.png" alt="VMX Deck's menu bar panel on the mock mixer" width="340"></p>

```bash
# Once: a self-signed signing identity, so macOS keeps the System Audio
# Recording permission across rebuilds (local use only)
tools/macos/make_signing_cert.sh

# Build build/macos-app/VMX Deck.app: the C++ SDK, then the Swift package
# (SwiftPM), then the bundle, signed
cmake --preset macos-app
cmake --build --preset macos-app
cmake --build --preset macos-app --target run_macos_app   # build and open it

# The Swift tests
ctest --preset macos-app

# or: tools/macos/build_app.sh [--open], python3 vmxdeck.py --run macos-app-open / macos-test
```

It needs macOS 26 or later. The Command Line Tools are enough; Xcode is not needed. To control each app's volume, allow **System Audio Recording** when macOS asks (System Settings → Privacy & Security → Screen & System Audio Recording). Until then the panel shows app levels read-only and links to that setting. Its settings window has launch at login, the serial port (auto-detect by default), network clients (off by default, then reachable from this Mac only or from the local network), and the web mixer below (off by default; when on, it lists the addresses to open on a phone).

## Windows Tray App

**VMX Deck** for Windows lives in the notification area. Clicking its icon opens a flyout like the Windows 11 volume flyout: the output device, its master volume and every app playing on it, each with volume, mute (click its icon) and a live peak meter, then the connections section and links to Settings and Quit. Its settings window matches the macOS one: start at sign-in, the serial port, network clients and the web mixer.

<p align="center"><img src="docs/windows_tray.png" alt="VMX Deck's flyout on Windows, on the mock mixer" width="340"></p>

It is a WinUI 3 app in C# (.NET 10, Windows App SDK, unpackaged and self-contained) over a C++/CLI bridge to `AppCore`, and runs on Windows 10 2004 and later as well as Windows 11 (Windows 10 gets acrylic or a solid background in place of Mica, and square corners). It needs Visual Studio with the C++/CLI component and the .NET 10 SDK:

```console
:: The bridge (VmxDeckBridge.dll), then the app (dotnet publish) into build\windows-app\VmxDeckMixer\
cmake --preset windows-app
cmake --build --preset windows-app --parallel
cmake --build --preset windows-app --target run_windows_app   :: build and start it

:: The C# tests (bridge and model, on the mock mixer) and the snapshot smoke tests
ctest --preset windows-app

:: or: python vmxdeck.py --run windows-app, windows-app-open, windows-test
```

`VmxDeckMixer.exe --mock` runs it on the mock mixer; `--snapshot <png>` renders the flyout to an image (how CI checks it and how the picture above was made). The Windows App CI workflow builds, tests and uploads the app on every push to `main`.

## Web Mixer (Phone or Tablet)

`server --web` also serves a touch mixer page, so an old phone or tablet on the same Wi-Fi can be a volume remote: every device and app with its volume, mute and a live peak meter. The page runs this repository's **C client code compiled to WebAssembly** (`vmxdeck::wire_protocol` and `vmxdeck::client_core`, the same source as the firmware), so the browser speaks the real wire protocol over a WebSocket and is served like any other client.

<p align="center"><img src="docs/web_mixer.png" alt="The web mixer page on a phone-sized screen, on the mock mixer" width="340"></p>

```bash
# Build the host: with Emscripten installed, it also builds the .wasm and embeds it with the page
cmake --build --preset host-debug --parallel

# The C libraries' own tests in WebAssembly, under Node (needs Emscripten and Node)
cmake --preset web && cmake --build --preset web && ctest --preset web
# or: python3 vmxdeck.py --run web-test; python3 vmxdeck.py --run web-mixer builds and serves the mock mixer

# Serve it on the local network, port 8080, then open http://<this host's IP>:8080
./build/host-debug/src/server/server --web
./build/host-debug/src/server/server --web 8181 --web-bind 127.0.0.1   # another port, this host only
```

It is **off by default**: the wire protocol has no authentication yet, and anyone who can reach the port can change volumes. A host built without Emscripten serves a page that says how to add the `.wasm`.

## Running Host Tools Locally

### 1. Plug-and-Play STM32 Hardware Mode (Native USB-C CDC Auto-Detect — Windows, macOS & Linux)

Once flashed, plug the Black Pill's built-in **USB-C port** directly into your Windows PC, Mac, or Linux machine. It enumerates driverlessly as **`VMX Deck Audio Controller`** (`0483:5740`, built-in `usbser.sys` on Windows 10/11, `AppleUSBCDC` on macOS, `cdc_acm` on Linux), and the host `server` auto-detects and hot-plug reconnects to it exclusively (ignoring ST-Link / CMSIS-DAP debug probe UARTs).

When `server` exits (Ctrl-C, `SIGTERM`, `SIGHUP`, Windows console close, or even `SIGKILL`/crash), the STM32 transitions back to **Waiting for Host** immediately via three layered mechanisms:
1. **Explicit `VMXDECK_MSG_SERVER_GOODBYE`** flushed before closing the port on orderly shutdown.
2. **USB-C CDC hardware DTR drop (`CDC_REQ_SET_CONTROL_LINE_STATE`)** — asserted by `SerialTransport` on open and deasserted on close (or automatically by the OS kernel via `HUPCL` / `usbser.sys` even on `SIGKILL`).
3. **Tightened keepalive timeout (`500 ms` PING / `1800 ms` link timeout)** as a resilient fallback for silent stalls.

```console
# Auto-detect the Black Pill over native USB-C and stream live OS audio
./build/host-debug/src/server/server

# Inspect all detected serial/USB-C ports and auto-detection scores (debugger ports score 0)
./build/host-debug/src/server/server --list-ports

# Or specify an explicit port (Windows COM* or macOS/Linux /dev/cu.*)
./build/host-debug/src/server/server --serial COM5

# Serve VMX Deck devices and TCP clients at the same time
./build/host-debug/src/server/server --serial auto --tcp 9000
```

With auto-detection, every plugged-in VMX Deck device is served at once, and devices can come and go while `server` runs. TCP serves several clients at once too (`--max-clients`, default 8). All clients share one mixer, so a change made by one is seen by the others.

### 2. TCP Mode (Host Server + Interactive Test Client)

Open two terminals side by side to observe the live protocol between `server` and `server_test_client`.

**Terminal 1 — Host Server (`server/main.cpp`):**
```console
# Live macOS CoreAudio / Windows WASAPI mixer on 127.0.0.1:9000
./build/host-debug/src/server/server --tcp 9000

# Or use synthetic animated devices/sessions (works on Linux too, or when no audio is playing)
./build/host-debug/src/server/server --tcp 9000 --mock-mixer
```
*Add `-v` to include `vmx:DEBUG` logs, or `-q` to silence diagnostic logs.*

**Terminal 2 — Interactive Test Client (`server_test_client/main.cpp`):**
```console
./build/host-debug/src/server_test_client/server_test_client
```
*Add `--log-peaks` to include periodic `VMXDECK_MSG_PEAK_BATCH` frames in `vmxdeck::server_test_client::ClientSnapshot::recentEvents`.*

### 2. Virtual Serial Port (PTY) on macOS

Exercise the real `vmxdeck::server_transport::SerialTransport` without physical hardware using `socat`:

```console
# Terminal 3 — Create a linked PTY pair
socat -d -d pty,raw,echo=0 pty,raw,echo=0
```

Pass the two reported `/dev/ttysXXX` paths to `server` and `server_test_client`:

```console
# Terminal 1 — Host Server over serial
./build/host-debug/src/server/server --serial /dev/ttysAAA --baud 115200

# Terminal 2 — Test Client over serial
./build/host-debug/src/server_test_client/server_test_client --serial /dev/ttysBBB --baud 115200
```

### 3. Headless / Scripted Mode

For automated testing or scripting, pass `--headless` to `server_test_client` (dispatched to `vmxdeck::server_test_client::runHeadless()`) to emit structured event lines on `stdout` and accept line-based commands on `stdin` (`list`, `stats`, `snapshot`, `rehandshake`, `ping`, `set-dev-vol <h> <0..1>`, `set-dev-mute <h> <0|1>`, `set-sess-vol <h> <0..1>`, `set-sess-mute <h> <0|1>`, `set-peak <ms>`, `disconnect`, `reconnect`, `quit`):

```console
./build/host-debug/src/server_test_client/server_test_client --headless --tcp 127.0.0.1:9000
```

### Interactive `server_test_client` Controls (`vmxdeck::server_test_client::runInteractive()`)

| Key | Action |
| :--- | :--- |
| `↑` / `↓` (`j` / `k`) | Select audio device (`vmxdeck::server_test_client::DeviceInfo`) or child session (`vmxdeck::server_test_client::SessionInfo`) |
| `←` / `→` (`-` / `+`) | Adjust volume ±5% (`[` / `]` for ±1%) via `vmxdeck::server_test_client::ClientModel::setDeviceVolume()` / `vmxdeck::server_test_client::ClientModel::setSessionVolume()` |
| `m` / `Space` | Toggle mute via `vmxdeck::server_test_client::ClientModel::setDeviceMute()` / `vmxdeck::server_test_client::ClientModel::setSessionMute()` |
| `r` | Request full state snapshot (`VMXDECK_MSG_REQUEST_SNAPSHOT` via `vmxdeck::server_test_client::ClientModel::requestSnapshot()`) |
| `h` | Simulate MCU reboot / resync (unsolicited `VMXDECK_MSG_CLIENT_HELLO` via `vmxdeck::server_test_client::ClientModel::rehandshake()`) |
| `p` | Send heartbeat `VMXDECK_MSG_PING` and update RTT via `vmxdeck::server_test_client::ClientModel::sendPing()` |
| `t` | Cycle peak sampling rate (`50ms` → `125ms` → `250ms` → `500ms` → `OFF`) via `vmxdeck::server_test_client::ClientModel::setPeakPeriod()` (`VMXDECK_MSG_SET_PEAK_PERIOD`) |
| `c` | Drop / reconnect `vmxdeck::server_transport::TcpClientTransport::disconnect()` / `vmxdeck::server_transport::TcpClientTransport::reconnect()` (`--tcp` mode) |
| `l` | Pause / resume live protocol log tail |
| `q` / `Esc` / `Ctrl-C` | Quit |

## Running Tests & Tiered Validation Strategy

Verification is structured as a **five-tier validation pyramid** so defects are caught at the fastest layer capable of exposing them — from sub-millisecond sanitizer-instrumented C11 unit tests up to full ARM Cortex-M4F FreeRTOS emulation:

| Tier | Scope & Suites | Execution Environment | What It Validates |
| :-: | :--- | :--- | :--- |
| **1** | **Portable C11 Protocol, Client Core & Drivers** (`CobsTest`, `Crc16Test`, `FrameTest`, `CodecTest`, `ClientCoreTest`, `ClientUiTest`, `ClientUiGoldenTest`, `ClientDriversTest`) | Host `vmxdeck_unit_tests` (Debug, Release, ASan/UBSan, TSan) | Bit-level COBS/CRC-16/codec framing, zero-malloc `vmxdeck_client_state_t` ordering & peak decay, 25 Hz volume coalescing & echo hold, 5-mode input reducer, 320×240 strip-buffered `vmxdeck_ui_render()`, and independent fake-HAL unit tests for all 5 standalone driver libraries (`backlight`, `encoder`, `st7789`, `serial_uart`, `serial_usb`). |
| **2** | **Host Transport & Front-Panel Sim Core** (`TransportTest`, `ClientFrontPanelSimTest`) | Host `vmxdeck_unit_tests` | `vmxdeck::server_transport::InMemoryTransport` chunking, `TcpServerTransport`/`TcpClientTransport` come-and-go reconnects, `SerialTransport` over macOS PTYs, plus `vmxdeck::client_front_panel_sim` `VF` stream resync, knob wheel/drag/long-press logic, and loopback `RenodeBridgeClient` round-trips. |
| **3** | **In-Process Host Session & Model** (`ServerSessionTest`, `ServerWireGoldenTest`, `ClientModelTest`) | Host `vmxdeck_unit_tests` (with [`FakeVmx`](https://github.com/kohsh/vmx-deck/blob/main/tests/unit/FakeVmx.h)) | `vmxdeck::server::VmxBridge` → `vmxdeck::server::ServerSession` ↔ `vmxdeck::server_test_client::ClientModel` snapshots, deltas, `VMXDECK_MSG_ACK`/`VMXDECK_MSG_NACK`, peak batching, heartbeats, and reboot resync. |
| **4** | **Two-Process Host Integration** (`Integration.TwoProcessTcpLifecycle`, `Integration.TwoProcessSerialPty`, `Integration.WebMixer`) | Host CTest + Python and Node (`tests/integration/`) | Independent `server` and `server_test_client --headless` OS processes across `SIGKILL`, relaunch (`epoch=2`), and bridged POSIX PTY serial links; and two browsers (Node, the served page loader and `.wasm`) driving `server --web`. |
| **5** | **Full-ELF STM32F411CE Emulation (HIL)** ([`sim/renode/run_e2e.py`](https://github.com/kohsh/vmx-deck/blob/main/sim/renode/run_e2e.py)) | Renode ARM Cortex-M4F + real `client.elf` + real `server --mock-mixer` | Everything host tests cannot exercise: **FreeRTOS `V11.3.3` preemption & NVIC priorities**, `TIM11` HAL timebase, `USART1` RXNE/TXE ISRs, `SPI1`+`DMA2_Stream3` ST7789VW wire commands & `__REV16` byte-swap, `TIM3`/`TIM4` quadrature counters, `PB3`/`PB8` debouncer, `TIM2_CH2` PWM duty (`CCR2`), `PC13` LED, and long-press sleep/wake. |

```console
# Tiers 1–4 (Host CTest across Debug, Release, ASan, TSan)
ctest --preset host-debug
ctest --preset host-release
ctest --preset host-asan
ctest --preset host-tsan

# Tier 5 (Full-ELF STM32F411CE FreeRTOS E2E in Renode)
python3 sim/renode/run_e2e.py
```

See the [Testing Strategy](https://kohsh.github.io/vmx-deck/group__testing__strategy.html) topic in the hosted HTML docs (source: [`docs/testing_strategy.md`](https://github.com/kohsh/vmx-deck/blob/main/docs/testing_strategy.md)) for clickable five-tier architecture diagrams, Tier 1 vs. Tier 5 coverage matrix, and the full test inventory.

## Documentation & Demo Media Maintenance

All README demo GIFs (`docs/demo.gif`, `docs/workbench_demo.gif`, and `docs/emulator_demo.gif`) are generated from checked-in capture scripts under [`tools/media/`](https://github.com/kohsh/vmx-deck/tree/main/tools/media) and tracked by [`docs/.media-manifest.json`](https://github.com/kohsh/vmx-deck/blob/main/docs/.media-manifest.json):

```console
# Check whether UI/CLI-facing source files changed since the GIFs were last captured (zero deps)
python3 vmxdeck.py --run check-media

# Re-capture all 3 README demo GIFs from live top-of-tree binaries and update the manifest
python3 vmxdeck.py --run refresh-media

# Acknowledge a non-visual refactor to a watched file without re-recording
python3 tools/media/refresh_media.py --ack <demo|workbench|emulator>
```

The `Docs` workflow runs `check-media` as a non-blocking advisory check so drift is surfaced automatically without paying the cost of regenerating GIFs in CI. See [`tools/media/README.md`](https://github.com/kohsh/vmx-deck/blob/main/tools/media/README.md) for capture prerequisites (`tmux`, `agg`, Renode, Pillow).
