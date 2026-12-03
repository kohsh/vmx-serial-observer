# Development Plan: Host Server & `test_client` Pair

## Goal

Build a cross-platform (macOS & Windows) **`server`** and **`test_client`** pair that run as two independent host processes communicating over a shared, C11-compatible serial protocol.

From the server's perspective, a client can connect, disconnect, crash, or restart at any time—whether it is a real STM32 over UART/USB-CDC or the host `test_client` process terminating and relaunching over localhost TCP (or a virtual serial port).

---

## High-Level Architecture

```mermaid
flowchart LR
    subgraph HostServer["server process (C++20)"]
        VMX["vmx::VolumeMixer\n(Windows WASAPI / macOS CoreAudio)"]
        Bridge["VmxBridge\n(Observers, Handle Map, Snapshots)"]
        SS["ServerSession\n(Handshake, Heartbeat, Codec)"]
        ST["ITransport\n(TcpServerTransport | SerialTransport)"]
        VMX <--> Bridge <--> SS <--> ST
    end

    Link(("COBS + CRC-16 Frames\nTCP localhost OR Serial UART/PTY"))

    subgraph TestClient["test_client process (C++20)"]
        CT["ITransport\n(TcpClientTransport | SerialTransport)"]
        CM["ClientModel\n(Handshake, Heartbeat, State Mirror)"]
        UI["FTXUI Interactive TUI"]
        HL["Headless / Scripted CLI"]
        CT <--> CM
        CM <--> UI
        CM <--> HL
    end

    ST <--> Link <--> CT
```

### Shared Modules & Directory Layout

Keeping the protocol and framing strictly **C11** ensures `src/client` (bare-metal STM32F411CE) can reuse the exact same header and codec later with zero duplication.

```text
include/
  serial_interface/
    vmx_serial_if.h          # C11 wire ABI: message types, enums, UQ1.15 helpers, payload structs
src/
  protocol/                  # Pure C11 static lib (vso_protocol): COBS, CRC-16, frame RX/TX, LE codec
  transport/                 # C++20 static lib (vso_transport): ITransport + Standalone Asio TCP/Serial + InMemory
  server/                    # Host server executable (server): VmxBridge, ServerSession, CLI
  test_client/               # Host mock client executable (test_client): ClientModel, FTXUI TUI, Headless CLI
  client/                    # Existing STM32F411CE firmware (unchanged by host builds)
tests/                       # GoogleTest unit tests + two-process CTest integration tests
```

---

## Key Design Decisions

### 1. Protocol-Driven Client Lifecycle (Come-and-Go Parity with Real Serial)

On TCP, terminating `test_client` produces an OS EOF immediately; on a physical UART TX/RX wire, powering off or resetting the STM32 does **not**. To guarantee identical behavior across both transports, session liveness lives in `ServerSession`:

```mermaid
stateDiagram-v2
    [*] --> Disconnected
    Disconnected --> Syncing : CLIENT_HELLO received
    Syncing --> Connected : SERVER_HELLO + Full Snapshot sent
    Connected --> Syncing : Unsolicited CLIENT_HELLO (client rebooted)
    Connected --> Disconnected : Transport EOF/Error OR Heartbeat Timeout
    Syncing --> Disconnected : Transport EOF/Error
```

- **Server stays alive across client restarts:** `vmx::VolumeMixer` remains active continuously so OS audio state is always warm.
- **Peak sampling gating:** When `Disconnected`, the server pauses `vmx` peak sampling (`0ms`) and restores the configured `--peakSamplingPeriod` once a client completes the handshake.
- **Atomic full resync:** On every `CLIENT_HELLO` (or explicit `REQUEST_SNAPSHOT`), the server sends `SNAPSHOT_BEGIN`, all current devices and sessions, and `SNAPSHOT_END`, then resumes incremental deltas.

### 2. Wire Protocol & Framing (`vso_protocol`, Pure C11)

- **Framing:** **COBS** (Consistent Overhead Byte Stuffing) with `0x00` frame delimiter + **CRC-16/CCITT-FALSE** over header + payload.
  - Self-synchronizing after garbage bytes, partial reads, or mid-frame disconnects.
  - Fixed max frame size (`VSO_MAX_FRAME_SIZE = 512` bytes) so future STM32 firmware needs zero dynamic allocation.
- **Header:** `[version(u8), msg_type(u8), flags(u8), seq(u8), payload_len(u16 LE)]`
- **Compact Numeric Handles:** `vmx` device/session IDs are long OS strings (WASAPI GUIDs / CoreAudio UIDs). `VmxBridge` assigns compact monotonic `uint16_t` handles (`device_handle`, `session_handle`) and maps them bidirectionally so wire traffic stays tiny and stale commands from removed handles cleanly return `NACK(NotFound)`.
- **Fixed-Point Volume & Peak (`UQ1.15`):** Normalized `[0.0, 1.0]` values are encoded as `uint16_t` (`vso_uq1_15_t`) in **UQ1.15** format (`0x0000` = `0.0`, `0x8000` = `32768` = `1.0`, clamping inputs to `[0, 32768]`). Gives exact `0.0` and `1.0`, 15 bits of fractional precision (`~0.003%`), half the wire size of `float`, and shift-friendly math on STM32.
- **Message Set (covers full `vmx` v0.2.0 surface):**
  - **Link/Session:** `CLIENT_HELLO`, `SERVER_HELLO`, `PING`, `PONG`, `REQUEST_SNAPSHOT`, `SNAPSHOT_BEGIN`, `SNAPSHOT_END`, `ACK`, `NACK`
  - **Server → Client (`vmx` state):**
    - `DEVICE_ADDED` (handle, state, is_default, volume `uq1_15`, muted, truncated UTF-8 name)
    - `DEVICE_REMOVED` (handle)
    - `DEVICE_UPDATED` (handle + field bitmask for name/state/default/volume/muted)
    - `SESSION_ADDED` (session_handle, device_handle, pid `u32`, state, control_capability, is_system_sounds, volume `uq1_15`, muted, name)
    - `SESSION_REMOVED` (session_handle)
    - `SESSION_UPDATED` (session_handle + field bitmask for name/state/control_capability/volume/muted)
    - `PEAK_BATCH` (packed array of `{kind, handle, peak_uq1_15}` — one compact frame per peak tick instead of N frames)
  - **Client → Server (commands):**
    - `SET_DEVICE_VOLUME` (handle, volume `uq1_15`)
    - `SET_DEVICE_MUTE` (handle, muted)
    - `SET_SESSION_VOLUME` (handle, volume `uq1_15`)
    - `SET_SESSION_MUTE` (handle, muted)
    - `SET_PEAK_PERIOD` (period_ms `u16`)

### 3. Transport Layer (`vso_transport`, Standalone Asio)

- Header-only **Standalone Asio** (`ASIO_STANDALONE`, fetched via `FetchContent`), single `asio::io_context` thread handling all I/O and timers (heartbeats, reconnect backoff).
- **`ITransport` interface:**
  - Callbacks: `onConnected()`, `onDisconnected(reason)`, `onBytesReceived(span<const uint8_t>)`
  - Methods: `start()`, `stop()`, `send(span<const uint8_t>)`
- **Concrete Transports:**
  - `TcpServerTransport` — binds `127.0.0.1:<port>`, accepts one active client at a time; on EOF, notifies `onDisconnected` and immediately resumes `async_accept` for the next client launch.
  - `TcpClientTransport` — connects to `<host>:<port>` (optional `--reconnect` retry loop or exit on disconnect).
  - `SerialTransport` — wraps `asio::serial_port` for Windows (`COM*`) and macOS (`/dev/cu.*` and virtual `/dev/ttys*` PTYs); retries opening port automatically if device is unplugged and replugged.
  - `InMemoryTransport` — deterministic in-process byte pipe for unit tests (supports fragmentation and fault injection).

### 4. CMake Build Layout & Presets (`CMakePresets.json`)

The build is split by **toolchain** via `VSO_TARGET` (`host` | `firmware`, defaulting to `host`), configured through `CMakePresets.json`:
- **Host presets** (`VSO_TARGET=host`): `host-debug`, `host-release`, `host-asan`, `host-tsan` — builds `vso_protocol`, `vso_transport`, `server`, plus optional `test_client` (`VSO_BUILD_TEST_CLIENT=ON`) and GoogleTest/CTest suite (`VSO_BUILD_TESTS=ON`).
- **Firmware presets** (`VSO_TARGET=firmware`): `firmware-debug`, `firmware-release` — fetches `stm32-cmake`, binds the ARM GCC toolchain, and builds STM32F411CE `client` (linking `vso_protocol` in later firmware phases).

---

## Step-by-Step Implementation Phases

> **Workflow:** Execute one phase at a time, running build + tests and pausing after each phase for review, feedback, or pivots before moving on.

### Phase 1 — Protocol ABI & C11 Framing Library (`vso_protocol`)
1. Define wire constants, enums (`vso_device_state_t`, `vso_session_state_t`, `vso_control_capability_t`, `vso_msg_type_t`, `vso_status_t`), `vso_uq1_15_t` conversion helpers, and payload structs in `include/serial_interface/vmx_serial_if.h`.
2. Implement pure C11 modules in `src/protocol/`:
   - `cobs.c` / `cobs.h` (encode/decode with bounds checks)
   - `crc16.c` / `crc16.h` (CRC-16/CCITT-FALSE)
   - `vso_frame.c` / `vso_frame.h` (streaming RX frame accumulator + TX frame encoder)
   - `vso_codec.c` / `vso_codec.h` (endian-safe little-endian payload serialization/deserialization)
3. Add GoogleTest unit tests for COBS edge cases, CRC corruption detection, byte-by-byte fragmented RX decoding, UQ1.15 clamping/rounding, and round-trip tests for every message type.
4. **Review checkpoint.**

### Phase 2 — Transport Layer (`vso_transport`) with Standalone Asio
1. Add Standalone Asio via `FetchContent` in CMake.
2. Implement `ITransport`, `TcpServerTransport`, `TcpClientTransport`, `SerialTransport`, and `InMemoryTransport`.
3. Handle platform serial details cleanly (macOS PTY compatibility when optional hardware ioctls return `ENOTTY`, Windows `\\.\COM*` naming, clean reconnect on port disappear/reappear).
4. Add unit tests verifying TCP connect → send → kill/drop → re-accept loop, and `InMemoryTransport` byte fragmentation.
5. **Review checkpoint.**

### Phase 3 — Host Server (`VmxBridge` + `ServerSession`)
1. Implement `VmxBridge`:
   - Subscribes to `vmx::VolumeMixer`, `vmx::AudioDevice`, and `vmx::AudioSession` observers (plus `vmx::setLogHandler`).
   - Maintains thread-safe handle registry (`uint16_t` ↔ `std::string` ID + `std::weak_ptr` references).
   - Produces full snapshots on demand and incremental updates / batched peak frames.
   - Executes incoming control commands (`changeVolume`, `changeMute`, `setPeakSamplingPeriod`) and returns `ACK`/`NACK`.
2. Implement `ServerSession`:
   - Owns protocol state machine (`Disconnected` / `Syncing` / `Connected`), heartbeat timer, and outbound write queue (coalescing stale `PEAK_BATCH` frames under backpressure so control/state messages stay responsive).
3. Wire `src/server/main.cpp`:
   - CLI options: `--tcp <port>` or `--serial <path>` + `--baud <rate>`, `--peakSamplingPeriod <ms>`, `--heartbeatTimeout <ms>`, `--verbose`.
   - Clean `SIGINT`/`SIGTERM` shutdown.
4. Add GoogleTest suite exercising `ServerSession` + a fake `vmx` mixer over `InMemoryTransport` (handshake, snapshot, volume/mute round-trips, heartbeat timeout, unsolicited `CLIENT_HELLO` resync, stale handles).
5. **Review checkpoint.**

### Phase 4 — `test_client` Core (`ClientModel`) + Headless/Scripted Mode
1. Implement `ClientModel` in `src/test_client/`:
   - Connects via `ITransport` (`--tcp <host:port>` or `--serial <path> --baud <rate>`).
   - Performs `CLIENT_HELLO` / `SERVER_HELLO`, builds local mirror of all devices/sessions/peaks from snapshot + deltas, sends periodic `PING`, and issues volume/mute/resync commands with `ACK`/`NACK` tracking.
2. Implement **Headless / Scripted mode** (`--headless`):
   - Emits structured event lines (JSONL or plain text) to stdout on connect, snapshot complete, device/session changes, ACKs, and disconnect.
   - Reads line-based commands from stdin (`snapshot`, `list`, `set-dev-vol <h> <0..1>`, `set-dev-mute <h> <0|1>`, `set-sess-vol <h> <0..1>`, `set-sess-mute <h> <0|1>`, `set-peak <ms>`, `resync`, `quit`).
3. Add **two-process CTest integration tests**:
   - Launch `server --tcp <ephemeral_port>` as a child process.
   - Launch `test_client --headless --tcp 127.0.0.1:<port>`, assert `CONNECTED` + `SNAPSHOT_END`.
   - Terminate `test_client` (clean exit and `SIGKILL`), verify `server` stays alive.
   - Relaunch `test_client`, verify clean second handshake + full snapshot.
   - *(On macOS)* Add a Python `os.openpty()` integration test launching `server --serial <pty>` and `test_client --serial <pty>` to verify the real `SerialTransport` end-to-end.
4. **Review checkpoint.**

### Phase 5 — `test_client` Interactive FTXUI Front-End
1. Add FTXUI via `FetchContent` (matching `vmx`'s `examples/ftxui-observer` pattern).
2. Build interactive UI views in `src/test_client/` on top of `ClientModel`:
   - **Connection & Protocol Header:** Link state (`CONNECTED`/`DISCONNECTED`), transport endpoint, frames TX/RX, CRC/framing errors, heartbeat RTT, hotkeys (`r` resync, `c` disconnect/reconnect, `q` quit).
   - **Audio Mixer Panel:** Devices and child sessions with live peak bars, volume sliders, mute toggles, default-device indicator, and `ControlCapability` indicator (e.g., macOS TCC status).
   - **Protocol Log Panel:** Scrollable log of recent frames, `ACK`/`NACK` responses, and connect/disconnect transitions.
3. Marshal all `ClientModel` updates onto the FTXUI screen thread cleanly.
4. **Review checkpoint.**

### Phase 6 — Polish & Documentation
1. Verify all builds and tests with warnings-as-errors (`-Wall -Wextra -Wpedantic -Werror -Wshadow`) and zero compiler/CMake warnings.
2. Verify `VSO_TARGET=firmware` (`firmware-debug` / `firmware-release`) CMake configuration stays intact with no regressions to the STM32 build.
3. Update `README.md` with build, run, and two-process testing examples (`server` + `test_client` in TCP mode and serial/PTY mode).
4. **Final review checkpoint.**

---

## Verification Matrix

| Layer | How It Is Tested |
| :--- | :--- |
| Protocol & Framing (`vso_protocol`) | GoogleTest unit tests (COBS, CRC-16, UQ1.15, fragmented RX, corruption, all message round-trips) |
| Transport (`vso_transport`) | GoogleTest TCP accept/drop/re-accept tests + `InMemoryTransport` tests |
| Server State Machine (`ServerSession` + `VmxBridge`) | GoogleTest over `InMemoryTransport` (snapshot, commands, heartbeat timeout, reboot resync) |
| Two-Process Lifecycle (TCP) | Automated CTest spawning `server` + `test_client --headless`, killing/relaunching client |
| End-to-End Serial (macOS) | Automated CTest using Python `os.openpty()` with `server --serial` and `test_client --serial` |
| Interactive UX | Manual run of `server --tcp 9000` + `test_client --tcp 127.0.0.1:9000`, testing live audio adjustments, `Ctrl-C` & relaunch of `test_client` |
