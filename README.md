# VMX Serial Observer

[![CI](https://github.com/kohsh/vmx-serial-observer/actions/workflows/ci.yml/badge.svg)](https://github.com/kohsh/vmx-serial-observer/actions/workflows/ci.yml)
[![Docs](https://github.com/kohsh/vmx-serial-observer/actions/workflows/docs.yml/badge.svg)](https://kohsh.github.io/vmx-serial-observer/)

Cross-platform host audio-mixer server and serial client suite built on [`vmx`](https://kohsh.github.io/vmx/) and a shared, zero-allocation **C11** binary wire protocol (COBS + CRC-16/CCITT-FALSE + `vso_uq1_15_t` fixed-point volume/peak encoding).

![VMX Serial Observer Demo](docs/demo.gif)

*Top pane: `server` (`server/main.cpp`) live client-impression logging (`VSO_MSG_CLIENT_HELLO` → `VSO_MSG_SERVER_HELLO`, snapshots, `vso_uq1_15_t` volume/mute commands, reboot resyncs, and session disconnects). Bottom pane: `test_client` (`test_client/main.cpp`) interactive FTXUI front-end (`vso::test_client::runInteractive()`) with live devices/sessions, peak meters, transport counters, and color-coded serial protocol feed.*

## Components

The repository is organized by subsystem under `src/` (plus automated tests under `tests/`). Each subfolder defines explicit CMake library and/or executable targets backed by either **C11** (shared with bare-metal STM32 firmware) or **C++20** (host applications and tests):

| Subfolder | CMake Target (Alias) | Kind | Language | Build Preset (`VSO_TARGET`) | Key Symbols & Purpose |
| :--- | :--- | :--- | :---: | :---: | :--- |
| [`src/protocol/`](https://github.com/kohsh/vmx-serial-observer/tree/main/src/protocol) | `vso_protocol` (`vso::protocol`) | Static Library | **C11** | `host` & `firmware` | Zero-allocation wire ABI (`vmx_serial_if.h`), COBS (`vso_cobs_encode()`, `vso_cobs_decode()`), CRC-16 (`vso_crc16()`), streaming decoder (`vso_frame_decoder_t`, `vso_frame_encode()`, `vso_frame_decoder_feed()`), and little-endian codec (`vso_encode_message()`, `vso_decode_packet()`, `vso_uq1_15_t`). |
| [`src/transport/`](https://github.com/kohsh/vmx-serial-observer/tree/main/src/transport) | `vso_transport` (`vso::transport`) | Static Library | **C++20** | `host` | Standalone Asio byte-stream abstraction (`vso::transport::ITransport`, `vso::transport::TransportCallbacks`) with `vso::transport::TcpServerTransport`, `vso::transport::TcpClientTransport`, `vso::transport::SerialTransport` (Windows `COM*`, macOS `/dev/cu.*` & PTYs), and `vso::transport::InMemoryTransport`. |
| [`src/server/`](https://github.com/kohsh/vmx-serial-observer/tree/main/src/server) | `vso_server_core` (`vso::server`) | Static Library | **C++20** | `host` | Reusable host server library ([`vso_server`](https://kohsh.github.io/vmx-serial-observer/group__vso__server.html)) bridging [`vmx::VolumeMixer`](https://kohsh.github.io/vmx/classvmx_1_1VolumeMixer.html) (`vso::server::VmxBridge`) and the protocol session state machine (`vso::server::ServerSession`). |
| [`src/server/`](https://github.com/kohsh/vmx-serial-observer/tree/main/src/server) | `server` (`server/main.cpp`) | Executable | **C++20** | `host` | Host daemon CLI connecting OS audio (Windows WASAPI / macOS CoreAudio) or `--mock-mixer` to a come-and-go client via `vso::transport::TcpServerTransport` or `vso::transport::SerialTransport`. |
| [`src/test_client/`](https://github.com/kohsh/vmx-serial-observer/tree/main/src/test_client) | `vso_test_client_core` (`vso::test_client`) | Static Library | **C++20** | `host` | FTXUI-free client protocol state machine and audio mirror ([`vso_test_client`](https://kohsh.github.io/vmx-serial-observer/group__vso__test__client.html): `vso::test_client::ClientModel`, `vso::test_client::ClientSnapshot`), shared by `test_client` and `vso_unit_tests`. |
| [`src/test_client/`](https://github.com/kohsh/vmx-serial-observer/tree/main/src/test_client) | `test_client` (`test_client/main.cpp`) | Executable | **C++20** | `host` | Host mock client providing the interactive FTXUI TUI (`vso::test_client::runInteractive()`) and scripted `--headless` CLI (`vso::test_client::runHeadless()`). |
| [`src/client_core/`](https://github.com/kohsh/vmx-serial-observer/tree/main/src/client_core) | `vso_client_core` (`vso::client_core`) | Static Library | **C11** | `host` & `firmware` | Portable zero-allocation embedded client core ([`vso_client_core`](https://kohsh.github.io/vmx-serial-observer/group__vso__client__core.html)): audio state mirror (`vso_client_state_t`), protocol engine (`vso_client_proto_t`), 5-mode input controller (`vso_client_app_t`), and lean 320×240 RGB565 strip-buffered UI renderer (`vso_ui_render()`). |
| [`src/client/`](https://github.com/kohsh/vmx-serial-observer/tree/main/src/client) | `client` (`client/main.c` → `client.elf`) | Firmware ELF | **C11** (+ ARM ASM) | `firmware` | STM32F411CE FreeRTOS (`V11.3.3`) embedded firmware linking `vso::client_core`, `vso::protocol`, ST7789VW `SPI1`+DMA2 display driver, `TIM3`/`TIM4` quadrature encoders, `TIM1` PWM backlight, `USART1` ring-buffer UART, and `TIM11` HAL timebase. |
| [`src/front_panel/`](https://github.com/kohsh/vmx-serial-observer/tree/main/src/front_panel) | `vso_front_panel` (`front_panel/main.cpp`) | Executable | **C++20** | `host` | Optional SDL2 virtual hardware front-panel GUI connecting to Renode (`sim/renode/VsoFrontPanel.cs`) to display the live emulated 320×240 LCD, PWM backlight dimming, `PC13` LED, and two interactive rotary knobs. |
| [`tests/`](https://github.com/kohsh/vmx-serial-observer/tree/main/tests) | `vso_unit_tests` | Test Executable | **C++20** | `host` | GoogleTest/GoogleMock unit suite covering `vso_protocol`, `vso_transport`, `vso::server`, and `vso::test_client` (paired with Python 3 two-process CTest drivers in [`tests/integration/`](https://github.com/kohsh/vmx-serial-observer/tree/main/tests/integration)). |

## Prerequisites

- **Common:** CMake 3.21+ and Git
- **Host (`VSO_TARGET=host`):** A C++20 compiler (MSVC on Windows, Apple Clang / Xcode Command Line Tools on macOS, GCC/Clang on Linux) and Python 3 (for two-process CTest integration tests)
- **Firmware (`VSO_TARGET=firmware`, STM32F411CE):**
  - **[Arm GNU Toolchain](https://developer.arm.com/Tools%20and%20Software/GNU%20Toolchain)** (`arm-none-eabi-gcc`, `arm-none-eabi-objcopy`, `arm-none-eabi-size`, etc.)
  - Ensure the toolchain's `bin/` directory is on your `PATH` (e.g. on macOS: `/Applications/ArmGNUToolchain/<version>/arm-none-eabi/bin`), or pass `-DSTM32_TOOLCHAIN_PATH=<path/to/arm-none-eabi>`.
  - *(STM32CubeF4 CMSIS, HAL, and FreeRTOS-Kernel sources are fetched automatically via CMake `FetchContent` / `stm32-cmake` during configure.)*

## Building

The CMake project separates builds by toolchain (`VSO_TARGET=host` vs. `VSO_TARGET=firmware`) using [`CMakePresets.json`](https://github.com/kohsh/vmx-serial-observer/blob/main/CMakePresets.json).

Available presets:
- **Host:** `host-debug`, `host-release`, `host-asan`, `host-tsan`
- **Firmware (STM32F411CE):** `firmware-debug`, `firmware-release`

```console
# Host build
cmake --preset host-debug
cmake --build --preset host-debug --parallel

# Firmware build
cmake --preset firmware-debug
cmake --build --preset firmware-debug --parallel
```

Or configure manually without presets:

```console
cmake -S . -B build/host-debug -DVSO_TARGET=host -DCMAKE_BUILD_TYPE=Debug
cmake -S . -B build/firmware-debug -DVSO_TARGET=firmware -DCMAKE_BUILD_TYPE=Debug

cmake --build build/host-debug --parallel
cmake --build build/firmware-debug --parallel
```

> **_NOTE:_** Some generators like Visual Studio do not play nicely with the STM32 toolchain used in the firmware build. Recommended generators when building firmware on Windows are MinGW Makefiles, Ninja, or NMake Makefiles.

## Running Locally

Open two terminals side by side to observe the live protocol from both ends.

### 1. TCP Mode (Real OS Audio Mixer or Synthetic Mock Mixer)

**Terminal 1 — Host Server (`server/main.cpp`):**
```console
# Live macOS CoreAudio / Windows WASAPI mixer on 127.0.0.1:9000
./build/host-debug/src/server/server

# Or use synthetic animated devices/sessions (works on Linux too, or when no audio is playing)
./build/host-debug/src/server/server --mock-mixer
```
*Add `-v` to include `vmx:DEBUG` logs, or `-q` to silence diagnostic logs.*

**Terminal 2 — Interactive Test Client (`test_client/main.cpp`):**
```console
./build/host-debug/src/test_client/test_client
```
*Add `--log-peaks` to include periodic `VSO_MSG_PEAK_BATCH` frames in `vso::test_client::ClientSnapshot::recentEvents`.*

### 2. Virtual Serial Port (PTY) on macOS

Exercise the real `vso::transport::SerialTransport` without physical hardware using `socat`:

```console
# Terminal 3 — Create a linked PTY pair
socat -d -d pty,raw,echo=0 pty,raw,echo=0
```

Pass the two reported `/dev/ttysXXX` paths to `server` and `test_client`:

```console
# Terminal 1 — Host Server over serial
./build/host-debug/src/server/server --serial /dev/ttysAAA --baud 115200

# Terminal 2 — Test Client over serial
./build/host-debug/src/test_client/test_client --serial /dev/ttysBBB --baud 115200
```

### 3. Headless / Scripted Mode

For automated testing or scripting, pass `--headless` to `test_client` (dispatched to `vso::test_client::runHeadless()`) to emit structured event lines on `stdout` and accept line-based commands on `stdin` (`list`, `stats`, `snapshot`, `rehandshake`, `ping`, `set-dev-vol <h> <0..1>`, `set-dev-mute <h> <0|1>`, `set-sess-vol <h> <0..1>`, `set-sess-mute <h> <0|1>`, `set-peak <ms>`, `disconnect`, `reconnect`, `quit`):

```console
./build/host-debug/src/test_client/test_client --headless --tcp 127.0.0.1:9000
```

### Interactive `test_client` Controls (`vso::test_client::runInteractive()`)

| Key | Action |
| :--- | :--- |
| `↑` / `↓` (`j` / `k`) | Select audio device (`vso::test_client::DeviceInfo`) or child session (`vso::test_client::SessionInfo`) |
| `←` / `→` (`-` / `+`) | Adjust volume ±5% (`[` / `]` for ±1%) via `vso::test_client::ClientModel::setDeviceVolume()` / `vso::test_client::ClientModel::setSessionVolume()` |
| `m` / `Space` | Toggle mute via `vso::test_client::ClientModel::setDeviceMute()` / `vso::test_client::ClientModel::setSessionMute()` |
| `r` | Request full state snapshot (`VSO_MSG_REQUEST_SNAPSHOT` via `vso::test_client::ClientModel::requestSnapshot()`) |
| `h` | Simulate MCU reboot / resync (unsolicited `VSO_MSG_CLIENT_HELLO` via `vso::test_client::ClientModel::rehandshake()`) |
| `p` | Send heartbeat `VSO_MSG_PING` and update RTT via `vso::test_client::ClientModel::sendPing()` |
| `t` | Cycle peak sampling rate (`50ms` → `125ms` → `250ms` → `500ms` → `OFF`) via `vso::test_client::ClientModel::setPeakPeriod()` (`VSO_MSG_SET_PEAK_PERIOD`) |
| `c` | Drop / reconnect `vso::transport::TcpClientTransport::disconnect()` / `vso::transport::TcpClientTransport::reconnect()` (`--tcp` mode) |
| `l` | Pause / resume live protocol log tail |
| `q` / `Esc` / `Ctrl-C` | Quit |

## STM32F411CE Hardware & Full-ELF Renode Emulation

The embedded client targets a **WeAct STM32F411CEU6 Black Pill** paired with a **GMT020-02 2.0" 320×240 IPS TFT LCD (ST7789VW)** and **two 5-pin rotary encoder switches** (Encoder 1: select / mute push; Encoder 2: volume / cycle 5 modes / long-press sleep).

![STM32F411CE Wiring Schematic](docs/wiring_diagram.svg)

All 5 application modes (**Mixer List**, **Focus Big VU**, **Console Fader Bank**, **Settings**, and **Link Diagnostics**) plus the **Waiting for Host** overlay are rendered pixel-for-pixel by the exact ARM Cortex-M4F `client.elf` running real FreeRTOS `V11.3.3`:

![STM32F411CE Firmware UI Modes](docs/firmware_modes.png)

### Running the Full-ELF Emulator Locally (No Hardware Required)

With [Renode](https://renode.io/) and `SDL2` installed, you can run the **exact compiled `client.elf`** (real FreeRTOS scheduler, NVIC, `TIM11`, `SPI1`+DMA2, `TIM3`/`TIM4` quadrature encoders, `TIM1` PWM backlight, and `USART1`) against the real host `server` with an interactive virtual front panel:

```console
# Build both host (server + vso_front_panel) and firmware (client.elf)
cmake --preset host-debug
cmake --build --preset host-debug --parallel
cmake --preset firmware-debug
cmake --build --preset firmware-debug --parallel

# Launch server (--mock-mixer or live OS audio) + Renode (client.elf) + SDL2 virtual front panel
python3 sim/run_emulator.py --mock-mixer

# Or run the automated 7-check headless Renode E2E verification suite
python3 sim/renode/run_e2e.py
```

*Controls in `vso_front_panel`: hover + mouse wheel or drag knobs to rotate, left-click to push, right-click K2 (or press `L`) for long-press sleep; keyboard shortcuts `W`/`S` or `↑`/`↓` (K1 turn), `M`/`Space` (K1 mute), `A`/`D` or `←`/`→` (K2 vol), `Tab` (K2 mode), `F12` (320×240 screenshot).*

## Running Tests

Verification is structured in five layers so every layer can be tested deterministically across Linux, macOS, and Windows (including AddressSanitizer and ThreadSanitizer) without physical STM32 hardware:

1. **Wire Protocol Unit Tests (`vso_protocol`):** [`CobsTest`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/CobsTest.cpp) (`vso_cobs_encode()`, `vso_cobs_decode()`), [`Crc16Test`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/Crc16Test.cpp) (`vso_crc16()`), [`FrameTest`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/FrameTest.cpp) (`vso_frame_encode()`, `vso_frame_decoder_feed()`), and [`CodecTest`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/CodecTest.cpp) (`vso_uq1_15_from_float()`, `vso_copy_name()`, `vso_encode_packet()`, `vso_decode_packet()`).
2. **Embedded Client Core & UI Unit Tests (`vso_client_core`):** [`ClientCoreTest`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/ClientCoreTest.cpp) and [`ClientUiTest`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/ClientUiTest.cpp) covering `vso_client_state_apply_message()`, `vso_client_proto_tick()`, `vso_client_app_handle_input()`, and `vso_ui_render()` across all 5 modes with ping-pong strip buffers and dirty-band culling.
3. **Transport Unit Tests (`vso_transport`):** [`TransportTest`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/TransportTest.cpp) covering `vso::transport::InMemoryTransport` chunking, `vso::transport::TcpServerTransport` / `vso::transport::TcpClientTransport` come-and-go & auto-reconnect, and `vso::transport::SerialTransport` over macOS POSIX PTYs.
4. **In-Process Protocol & State-Machine Tests (`vso::server`, `vso::test_client`):** [`ServerSessionTest`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/ServerSessionTest.cpp) and [`ClientModelTest`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/ClientModelTest.cpp) wiring [`FakeVmx`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/FakeVmx.h) → `vso::server::VmxBridge` → `vso::server::ServerSession` ↔ `vso::transport::InMemoryTransport` ↔ `vso::test_client::ClientModel` (snapshots, deltas, commands + `VSO_MSG_ACK`/`VSO_MSG_NACK`, `VSO_MSG_PEAK_BATCH` coalescing, heartbeat timeout, reboot resync).
5. **Two-Process & Full-ELF Integration Tests ([`tests/integration/`](https://github.com/kohsh/vmx-serial-observer/tree/main/tests/integration), [`sim/renode/`](https://github.com/kohsh/vmx-serial-observer/tree/main/sim/renode)):** [`Integration.TwoProcessTcpLifecycle`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/integration/test_tcp_lifecycle.py), macOS [`Integration.TwoProcessSerialPty`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/integration/test_serial_pty.py), and full-ELF Renode headless E2E ([`run_e2e.py`](https://github.com/kohsh/vmx-serial-observer/blob/main/sim/renode/run_e2e.py)).

```console
ctest --preset host-debug
ctest --preset host-release
ctest --preset host-asan
ctest --preset host-tsan
```

See the **[Testing Strategy](https://kohsh.github.io/vmx-serial-observer/group__testing__strategy.html)** topic in the hosted HTML docs (source: [`docs/testing_strategy.md`](https://github.com/kohsh/vmx-serial-observer/blob/main/docs/testing_strategy.md)) for interactive architecture diagrams and the full test inventory.
