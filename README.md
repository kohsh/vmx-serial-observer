# VMX Serial Observer

[![CI](https://github.com/kohsh/vmx-serial-observer/actions/workflows/ci.yml/badge.svg)](https://github.com/kohsh/vmx-serial-observer/actions/workflows/ci.yml)
[![Docs](https://github.com/kohsh/vmx-serial-observer/actions/workflows/docs.yml/badge.svg)](https://kohsh.github.io/vmx-serial-observer/)

Cross-platform host audio-mixer server and serial client suite built on [`vmx`](https://github.com/kohsh/vmx) and a shared, zero-allocation **C11** binary wire protocol (COBS + CRC-16/CCITT-FALSE + `vso_uq1_15_t` fixed-point volume/peak encoding).

![VMX Serial Observer Demo](docs/demo.gif)

*Top pane: `server` live client-impression logging (`VSO_MSG_CLIENT_HELLO` → `VSO_MSG_SERVER_HELLO`, snapshots, `vso_uq1_15_t` volume/mute commands, reboot resyncs, and session disconnects). Bottom pane: `test_client` interactive FTXUI front-end with live devices/sessions, peak meters, transport counters, and color-coded serial protocol feed.*

## Components

The repository is organized by subsystem under `src/` (plus automated tests under `tests/`). Each subfolder defines explicit CMake library and/or executable targets backed by either **C11** (shared with bare-metal STM32 firmware) or **C++20** (host applications and tests):

| Subfolder | CMake Target (Alias) | Kind | Language | Build Preset (`VSO_TARGET`) | Key Symbols & Purpose |
| :--- | :--- | :--- | :---: | :---: | :--- |
| `src/protocol/` | `vso_protocol` (`vso::protocol`) | Static Library | **C11** | `host` & `firmware` | Zero-allocation wire ABI (`vmx_serial_if.h`), COBS (`vso_cobs_encode()`, `vso_cobs_decode()`), CRC-16 (`vso_crc16()`), streaming decoder (`vso_frame_decoder_t`, `vso_frame_encode()`, `vso_frame_decoder_feed()`), and little-endian codec (`vso_encode_message()`, `vso_decode_packet()`, `vso_uq1_15_t`). |
| `src/transport/` | `asio_standalone` | Interface Library | **C++20** | `host` | Header-only Standalone Asio (`ASIO_STANDALONE`) wrapper and platform socket link flags (`ws2_32`, `mswsock` on Windows). |
| `src/transport/` | `vso_transport` (`vso::transport`) | Static Library | **C++20** | `host` | Asynchronous byte-stream abstraction (`vso::transport::ITransport`) with `vso::transport::TcpServerTransport`, `vso::transport::TcpClientTransport`, `vso::transport::SerialTransport` (Windows `COM*`, macOS `/dev/cu.*` & PTYs), and `vso::transport::InMemoryTransport`. |
| `src/server/` | `vso_server_core` (`vso::server_core`) | Static Library | **C++20** | `host` | Reusable host server core bridging `vmx::VolumeMixer` (`vso::server::VmxBridge`) and the protocol session state machine (`vso::server::ServerSession`). |
| `src/server/` | `server` | Executable | **C++20** | `host` | Host daemon CLI (`server/main.cpp`) connecting OS audio (Windows WASAPI / macOS CoreAudio) or `--mock-mixer` to a come-and-go client over TCP or serial. |
| `src/test_client/` | `vso_test_client_core` (`vso::test_client_core`) | Static Library | **C++20** | `host` | FTXUI-free client protocol state machine and audio mirror (`vso::test_client::ClientModel`, `vso::test_client::ClientSnapshot`), shared by `test_client` and `vso_unit_tests`. |
| `src/test_client/` | `test_client` | Executable | **C++20** | `host` | Host mock client (`test_client/main.cpp`) providing the interactive FTXUI TUI (`vso::test_client::runInteractive()`) and scripted `--headless` CLI (`vso::test_client::runHeadless()`). |
| `src/client/` | `client` (`client.elf`) | Firmware ELF | **C11** (+ ARM ASM) | `firmware` | Bare-metal STM32F411CE embedded firmware (`client/main.c`) linking `vso::protocol`, STM32CubeF4 HAL, and CMSIS. |
| `tests/` | `vso_unit_tests` | Test Executable | **C++20** | `host` | GoogleTest/GoogleMock unit test runner covering `vso_protocol`, `vso_transport`, `vso_server_core`, and `vso_test_client_core` (paired with Python 3 two-process CTest drivers in `tests/integration/`). |

## Prerequisites

- **Common:** CMake 3.21+ and Git
- **Host (`VSO_TARGET=host`):** A C++20 compiler (MSVC on Windows, Apple Clang / Xcode Command Line Tools on macOS, GCC/Clang on Linux) and Python 3 (for two-process CTest integration tests)
- **Firmware (`VSO_TARGET=firmware`, STM32F411CE):**
  - **[Arm GNU Toolchain](https://developer.arm.com/Tools%20and%20Software/GNU%20Toolchain)** (`arm-none-eabi-gcc`, `arm-none-eabi-objcopy`, `arm-none-eabi-size`, etc.)
  - Ensure the toolchain's `bin/` directory is on your `PATH` (e.g. on macOS: `/Applications/ArmGNUToolchain/<version>/arm-none-eabi/bin`), or pass `-DSTM32_TOOLCHAIN_PATH=<path/to/arm-none-eabi>`.
  - *(STM32CubeF4 CMSIS and HAL sources are fetched automatically by `stm32-cmake` during configure.)*

## Building

The CMake project separates builds by toolchain (`VSO_TARGET=host` vs. `VSO_TARGET=firmware`) using [`CMakePresets.json`](CMakePresets.json).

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

**Terminal 1 — Host Server:**
```console
# Live macOS CoreAudio / Windows WASAPI mixer on 127.0.0.1:9000
./build/host-debug/src/server/server

# Or use synthetic animated devices/sessions (works on Linux too, or when no audio is playing)
./build/host-debug/src/server/server --mock-mixer
```
*Add `-v` to include `vmx:DEBUG` logs, or `-q` to silence diagnostic logs.*

**Terminal 2 — Interactive Test Client (FTXUI):**
```console
./build/host-debug/src/test_client/test_client
```
*Add `--log-peaks` to include periodic `VSO_MSG_PEAK_BATCH` frames in the live protocol log.*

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

### Interactive `test_client` Controls

| Key | Action |
| :--- | :--- |
| `↑` / `↓` (`j` / `k`) | Select audio device or child session |
| `←` / `→` (`-` / `+`) | Adjust volume ±5% (`[` / `]` for ±1%) |
| `m` / `Space` | Toggle mute |
| `r` | Request full state snapshot (`VSO_MSG_REQUEST_SNAPSHOT`) |
| `h` | Simulate MCU reboot / resync (unsolicited `VSO_MSG_CLIENT_HELLO`) |
| `p` | Send heartbeat `VSO_MSG_PING` and update RTT |
| `t` | Cycle peak sampling rate (`50ms` → `125ms` → `250ms` → `500ms` → `OFF`) via `VSO_MSG_SET_PEAK_PERIOD` |
| `c` | Drop / reconnect `vso::transport::TcpClientTransport` (`--tcp` mode) |
| `l` | Pause / resume live protocol log tail |
| `q` / `Esc` / `Ctrl-C` | Quit |

## Running Tests

Verification is structured in four layers so every layer can be tested deterministically across Linux, macOS, and Windows (including AddressSanitizer and ThreadSanitizer) without physical STM32 hardware:

1. **Wire Protocol Unit Tests (`vso_protocol`):** `CobsTest` (`vso_cobs_encode()`, `vso_cobs_decode()`), `Crc16Test` (`vso_crc16()`), `FrameTest` (`vso_frame_encode()`, `vso_frame_decoder_feed()`), and `CodecTest` (`vso_uq1_15_from_float()`, `vso_copy_name()`, `vso_encode_packet()`, `vso_decode_packet()`).
2. **Transport Unit Tests (`vso_transport`):** `TransportTest` covering `vso::transport::InMemoryTransport` chunking, `vso::transport::TcpServerTransport` / `vso::transport::TcpClientTransport` come-and-go & auto-reconnect, and `vso::transport::SerialTransport` over macOS POSIX PTYs.
3. **In-Process Protocol & State-Machine Tests (`vso_server_core`, `vso_test_client_core`):** `ServerSessionTest` and `ClientModelTest` wiring `FakeVmx` → `vso::server::VmxBridge` → `vso::server::ServerSession` ↔ `vso::transport::InMemoryTransport` ↔ `vso::test_client::ClientModel` (snapshots, deltas, commands + `VSO_MSG_ACK`/`VSO_MSG_NACK`, `VSO_MSG_PEAK_BATCH` coalescing, heartbeat timeout, reboot resync).
4. **Two-Process Black-Box Integration Tests (`tests/integration/`):** `Integration.TwoProcessTcpLifecycle` (spawning real `server --mock-mixer` + `test_client --headless` across `SIGKILL` and relaunch) and macOS `Integration.TwoProcessSerialPty` (bridged POSIX PTYs exercising `vso::transport::SerialTransport` end-to-end).

```console
ctest --preset host-debug
ctest --preset host-release
ctest --preset host-asan
ctest --preset host-tsan
```

See the **[Testing Strategy](https://kohsh.github.io/vmx-serial-observer/group__testing__strategy.html)** topic in the hosted HTML docs (source: [`docs/testing_strategy.md`](https://github.com/kohsh/vmx-serial-observer/blob/main/docs/testing_strategy.md)) for architecture diagrams and the full test inventory.
