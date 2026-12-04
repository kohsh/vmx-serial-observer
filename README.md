# VMX Serial Observer

[![CI](https://github.com/kohsh/vmx-serial-observer/actions/workflows/ci.yml/badge.svg)](https://github.com/kohsh/vmx-serial-observer/actions/workflows/ci.yml)
[![Docs](https://github.com/kohsh/vmx-serial-observer/actions/workflows/docs.yml/badge.svg)](https://kohsh.github.io/vmx-serial-observer/)

Cross-platform host audio-mixer server and serial client suite built on [`vmx`](https://github.com/kohsh/vmx) and a shared, zero-allocation **C11** binary wire protocol (COBS + CRC-16/CCITT-FALSE + `UQ1.15` fixed-point volume/peak encoding).

![VMX Serial Observer Demo](docs/demo.gif)

*Top pane: `server` live client-impression logging (`CLIENT_HELLO` → `SERVER_HELLO`, snapshots, `UQ1.15` volume/mute commands, reboot resyncs, and session disconnects). Bottom pane: `test_client` interactive FTXUI front-end with live devices/sessions, peak meters, transport counters, and color-coded serial protocol feed.*

## Components

| Module / Target | Language | Purpose |
| :--- | :---: | :--- |
| `vso::protocol` (`src/protocol/`) | C11 | Shared public wire ABI (`<vso/protocol/vmx_serial_if.h>`), COBS framing, CRC-16/CCITT-FALSE, streaming RX decoder, little-endian codec (linked by both host and STM32 firmware) |
| `vso::transport` (`src/transport/`) | C++20 | Standalone Asio byte transport (`ITransport`) with `TcpServerTransport`, `TcpClientTransport`, `SerialTransport` (Windows `COM*`, macOS `/dev/cu.*` & PTYs), and `InMemoryTransport` |
| `server` (`src/server/`) | C++20 | Host daemon bridging `vmx::VolumeMixer` (Windows WASAPI / macOS CoreAudio) or `--mock-mixer` to a come-and-go client over TCP or serial |
| `test_client` (`src/test_client/`) | C++20 | Host mock client with interactive FTXUI terminal UI (default) and scripted `--headless` CLI mode |
| `client.elf` (`src/client/`) | C11 | Bare-metal STM32F411CE embedded client firmware |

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
*Add `--log-peaks` to include periodic `PEAK_BATCH` frames in the live protocol log.*

### 2. Virtual Serial Port (PTY) on macOS

Exercise the real `SerialTransport` without physical hardware using `socat`:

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

For automated testing or scripting, pass `--headless` to `test_client` to emit structured event lines on `stdout` and accept line-based commands on `stdin` (`list`, `stats`, `snapshot`, `rehandshake`, `ping`, `set-dev-vol <h> <0..1>`, `set-dev-mute <h> <0|1>`, `set-sess-vol <h> <0..1>`, `set-sess-mute <h> <0|1>`, `set-peak <ms>`, `disconnect`, `reconnect`, `quit`):

```console
./build/host-debug/src/test_client/test_client --headless --tcp 127.0.0.1:9000
```

### Interactive `test_client` Controls

| Key | Action |
| :--- | :--- |
| `↑` / `↓` (`j` / `k`) | Select audio device or child session |
| `←` / `→` (`-` / `+`) | Adjust volume ±5% (`[` / `]` for ±1%) |
| `m` / `Space` | Toggle mute |
| `r` | Request full state snapshot (`REQUEST_SNAPSHOT`) |
| `h` | Simulate MCU reboot / resync (unsolicited `CLIENT_HELLO`) |
| `p` | Send heartbeat `PING` and update RTT |
| `t` | Cycle peak sampling rate (`50ms` → `125ms` → `250ms` → `500ms` → `OFF`) |
| `c` | Drop / reconnect TCP transport (`--tcp` mode) |
| `l` | Pause / resume live protocol log tail |
| `q` / `Esc` / `Ctrl-C` | Quit |

## Running Tests

Verification is structured in four layers so every layer can be tested deterministically across Linux, macOS, and Windows (including AddressSanitizer and ThreadSanitizer) without physical STM32 hardware:

1. **Wire Protocol Unit Tests (`vso::protocol`):** `CobsTest`, `Crc16Test`, `FrameTest` (1-byte RX streaming, CRC corruption & oversize recovery), and `CodecTest` (`UQ1.15` rounding/clamping, UTF-8 name truncation, all message round-trips).
2. **Transport Unit Tests (`vso::transport`):** `TransportTest` covering `InMemoryTransport` chunking, loopback TCP come-and-go / auto-reconnect, and macOS POSIX PTY serial streaming.
3. **In-Process Protocol & State-Machine Tests (`vso::server_core`, `vso::test_client_core`):** `ServerSessionTest` and `ClientModelTest` wiring `FakeVmx` → `VmxBridge` → `ServerSession` ↔ `InMemoryTransport` ↔ `ClientModel` (snapshots, deltas, commands + `ACK`/`NACK`, peak coalescing, heartbeat timeout, reboot resync).
4. **Two-Process Black-Box Integration Tests (`tests/integration/`):** `Integration.TwoProcessTcpLifecycle` (spawning real `server --mock-mixer` + `test_client --headless` across `SIGKILL` and relaunch) and macOS `Integration.TwoProcessSerialPty` (bridged POSIX PTYs exercising `SerialTransport` end-to-end).

```console
ctest --preset host-debug
ctest --preset host-release
ctest --preset host-asan
ctest --preset host-tsan
```

See the **[Testing Strategy](https://kohsh.github.io/vmx-serial-observer/group__testing__strategy.html)** topic in the hosted HTML docs (source: [`docs/testing_strategy.md`](https://github.com/kohsh/vmx-serial-observer/blob/main/docs/testing_strategy.md)) for architecture diagrams and the full test inventory.
