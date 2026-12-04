# Testing Strategy

Layered verification strategy covering the C11 wire protocol (`vso_protocol`), Standalone Asio transports (`vso_transport`), protocol state machines (`vso::server::ServerSession`, `vso::test_client::ClientModel`), and two-process TCP & serial PTY integration tests.

## Overview & Testing Pyramid

VMX Serial Observer is designed so that every layer — from bit-level COBS/CRC framing up
to two independent OS processes communicating over TCP sockets or POSIX serial PTYs — can
be verified deterministically without physical STM32 hardware or active OS audio playback.
*(Click any box in the diagrams below to jump directly to its API documentation.)*

@dot "Layered Testing Architecture"
digraph testing_pyramid {
    rankdir=TB;
    fontname="Helvetica";
    node [fontname="Helvetica", fontsize=11, shape=box, style="rounded,filled", margin="0.18,0.10"];
    edge [fontname="Helvetica", fontsize=10, color="#6272a4"];

    subgraph cluster_l4 {
        label="Layer 4: Two-Process Black-Box Integration (CTest + Python)";
        style="rounded,dashed";
        color="#bd93f9";
        fontcolor="#6272a4";
        int_tcp [label="Integration.TwoProcessTcpLifecycle\nserver --mock-mixer <-> test_client --headless\n(connect, commands, SIGKILL, relaunch)", fillcolor="#f3e8ff", color="#9333ea", URL="\ref vso::transport::TcpServerTransport"];
        int_pty [label="Integration.TwoProcessSerialPty (macOS)\nserver --serial <-> bridged POSIX PTY <-> test_client --serial\n(verifies real SerialTransport end-to-end)", fillcolor="#f3e8ff", color="#9333ea", URL="\ref vso::transport::SerialTransport"];
    }

    subgraph cluster_l3 {
        label="Layer 3: In-Process Protocol & State-Machine Tests (GoogleTest)";
        style="rounded,dashed";
        color="#3b82f6";
        fontcolor="#6272a4";
        srv_test [label="ServerSessionTest\nFakeVmx -> VmxBridge -> ServerSession\n(snapshots, deltas, ACK/NACK, peak coalescing, heartbeat, reboot)", fillcolor="#dbeafe", color="#2563eb", URL="\ref vso::server::ServerSession"];
        cli_test [label="ClientModelTest\nServerSession <-> InMemoryTransport <-> ClientModel\n(full mirror sync, commands, peaks, link drop & reconnect)", fillcolor="#dbeafe", color="#2563eb", URL="\ref vso::test_client::ClientModel"];
    }

    subgraph cluster_l2 {
        label="Layer 2: Transport Abstraction & OS I/O Tests (GoogleTest)";
        style="rounded,dashed";
        color="#10b981";
        fontcolor="#6272a4";
        tr_test [label="TransportTest\nInMemoryTransport (chunking) | TcpServer/Client (come-and-go, auto-reconnect)\nSerialTransport (macOS PTY bidirectional stream)", fillcolor="#d1fae5", color="#059669", URL="\ref vso_transport"];
    }

    subgraph cluster_l1 {
        label="Layer 1: Pure C11 Wire Protocol & Framing Unit Tests (GoogleTest)";
        style="rounded,dashed";
        color="#f59e0b";
        fontcolor="#6272a4";
        cobs_test  [label="CobsTest\n0x00 stuffing, 254B runs,\ncapacity & invalid inputs", fillcolor="#fef3c7", color="#d97706", URL="\ref cobs.h"];
        crc_test   [label="Crc16Test\nCCITT-FALSE check vector,\nincremental, 1-bit flip", fillcolor="#fef3c7", color="#d97706", URL="\ref crc16.h"];
        frame_test [label="FrameTest\n1-byte RX streaming,\nCRC error & oversize recovery", fillcolor="#fef3c7", color="#d97706", URL="\ref frame.h"];
        codec_test [label="CodecTest\nUQ1.15 clamping, UTF-8 names,\nall message round-trips", fillcolor="#fef3c7", color="#d97706", URL="\ref codec.h"];
    }

    int_tcp -> srv_test [style=dotted, arrowhead=none];
    int_pty -> tr_test  [style=dotted, arrowhead=none];
    cli_test -> srv_test [style=dotted, arrowhead=none];
    srv_test -> tr_test [style=dotted, arrowhead=none];
    tr_test -> frame_test [style=dotted, arrowhead=none];
}
@enddot

---

## In-Process Deterministic Harness (Layers 1–3)

Host audio backends (`CoreAudio` on macOS, `WASAPI` on Windows) depend on hardware devices,
OS permissions (TCC), and active media playback, and are unavailable on headless Linux CI
runners. To test every edge case deterministically and cleanly under **AddressSanitizer**
and **ThreadSanitizer**, Layer 3 tests wire the real production `vso::server::VmxBridge`,
`vso::server::ServerSession`, and `vso::test_client::ClientModel` over
`vso::transport::InMemoryTransport` and a controllable [`FakeVmx`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/FakeVmx.h) mixer:

@dot "In-Process Deterministic Test Harness"
digraph inprocess_harness {
    rankdir=LR;
    fontname="Helvetica";
    node [fontname="Helvetica", fontsize=11, shape=box, style="rounded,filled", margin="0.16,0.10"];
    edge [fontname="Helvetica", fontsize=10, color="#475569"];

    fake [label="FakeVmx\n(Deterministic AudioDevice\n& AudioSession triggers)", fillcolor="#fef3c7", color="#d97706", URL="https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/FakeVmx.h"];
    bridge [label="VmxBridge\n(Real handle map,\nobservers, peak batching)", fillcolor="#dbeafe", color="#2563eb", URL="\ref vso::server::VmxBridge"];
    session [label="ServerSession\n(Real handshake, snapshots,\nheartbeats, ACK/NACK)", fillcolor="#dbeafe", color="#2563eb", URL="\ref vso::server::ServerSession"];
    mem [label="InMemoryTransport\n(Linked pair + 1-byte chunking\n+ raw fault injection)", fillcolor="#d1fae5", color="#059669", URL="\ref vso::transport::InMemoryTransport"];
    client [label="ClientModel\n(or raw frame driver\nin ServerSessionTest)", fillcolor="#f3e8ff", color="#9333ea", URL="\ref vso::test_client::ClientModel"];

    fake -> bridge [label="vmx callbacks", dir=both];
    bridge -> session [label="vso_message_t", dir=both];
    session -> mem [label="COBS frames", dir=both];
    mem -> client [label="chunked bytes", dir=both];
}
@enddot

Key fault-injection capabilities exercised by this harness:
- **1-byte RX fragmentation:** `vso::transport::InMemoryTransport::setMaxReceiveChunkSize()`
  delivers every wire byte individually to verify streaming COBS + CRC-16 reassembly in
  `vso_frame_decoder_feed()`.
- **Corrupted wire bytes & oversize bursts:** `vso::transport::InMemoryTransport::injectIncomingBytes()`
  feeds flipped CRC bits and garbage streams to verify `vso_frame_decoder_t` self-synchronizes
  at the next `VSO_FRAME_DELIMITER` (`0x00`) boundary.
- **Simulated link drops & client reboots:** `vso::transport::InMemoryTransport::disconnect()` /
  `vso::transport::InMemoryTransport::connect()` and unsolicited `VSO_MSG_CLIENT_HELLO` frames
  exercise `vso::server::ServerSession::sessionEpoch()` increments, peak-sampling gating via
  `vso::server::VmxBridge::setActivePeakSamplingPeriod()`, and atomic snapshot resynchronization.

---

## Two-Process Black-Box Integration Tests (Layer 4)

Layer 4 spawns the actual compiled `server` (`server/main.cpp`) and `test_client` (`test_client/main.cpp`)
executables as independent OS processes to verify CLI parsing, OS socket/PTY I/O, process termination
(`SIGKILL`), and cross-process protocol handshakes end-to-end.

@dot "Two-Process Integration Topologies"
digraph twoprocess_topologies {
    rankdir=LR;
    fontname="Helvetica";
    node [fontname="Helvetica", fontsize=11, shape=box, style="rounded,filled", margin="0.16,0.10"];
    edge [fontname="Helvetica", fontsize=10, color="#475569"];

    subgraph cluster_tcp {
        label="Integration.TwoProcessTcpLifecycle (Linux, macOS, Windows)";
        style="rounded";
        color="#3b82f6";
        fontcolor="#1d4ed8";

        srv_tcp [label="server process\n--mock-mixer --tcp 0\n(stays alive across client restarts)", fillcolor="#dbeafe", color="#2563eb", URL="\ref server/main.cpp"];
        sock [label="OS Loopback TCP\n127.0.0.1:<ephemeral>", shape=ellipse, fillcolor="#e2e8f0", color="#64748b", URL="\ref vso::transport::TcpServerTransport"];
        cli_tcp [label="test_client --headless\n(Run 1 -> SIGKILL -> Run 2)\nstdin cmds / stdout EVENTs", fillcolor="#f3e8ff", color="#9333ea", URL="\ref vso::test_client::runHeadless()"];

        srv_tcp -> sock [dir=both];
        sock -> cli_tcp [dir=both];
    }

    subgraph cluster_pty {
        label="Integration.TwoProcessSerialPty (macOS)";
        style="rounded";
        color="#10b981";
        fontcolor="#047857";

        srv_pty [label="server process\n--mock-mixer --serial /dev/ttysA", fillcolor="#dbeafe", color="#2563eb", URL="\ref server/main.cpp"];
        pty_bridge [label="Python PTY Bridge\nos.openpty() A <-> B\n(raw byte pump)", shape=ellipse, fillcolor="#d1fae5", color="#059669", URL="\ref vso::transport::SerialTransport"];
        cli_pty [label="test_client --headless\n--serial /dev/ttysB", fillcolor="#f3e8ff", color="#9333ea", URL="\ref vso::test_client::runHeadless()"];

        srv_pty -> pty_bridge [dir=both];
        pty_bridge -> cli_pty [dir=both];
    }
}
@enddot

---

## Detailed Test Suite Inventory

| Suite & Source File | Target Library / Binary | Purpose & Key Scenarios Verified |
| :--- | :--- | :--- |
| **CobsTest** ([`tests/unit/CobsTest.cpp`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/CobsTest.cpp)) | `vso_protocol` (`cobs.h`) | Exercises `vso_cobs_encode()` and `vso_cobs_decode()` on empty input, single/consecutive `0x00` bytes, mixed payloads, exact 254-byte and >254-byte non-zero runs, malformed decode rejection, and tight output capacity bounds. |
| **Crc16Test** ([`tests/unit/Crc16Test.cpp`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/Crc16Test.cpp)) | `vso_protocol` (`crc16.h`) | Exercises `vso_crc16()` and `vso_crc16_update()` against the standard `"123456789"` → `0x29B1` check vector, empty input seed (`VSO_CRC16_INIT`), incremental vs. one-shot equivalence, and single-bit flip detection. |
| **FrameTest** ([`tests/unit/FrameTest.cpp`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/FrameTest.cpp)) | `vso_protocol` (`frame.h`) | Exercises `vso_frame_encode()`, `vso_frame_decoder_init()`, and `vso_frame_decoder_feed()` on single-byte streaming round-trips, back-to-back frames with idle `VSO_FRAME_DELIMITER` bytes, CRC corruption rejection + next-frame recovery, oversize garbage burst recovery, and short-packet rejection. |
| **CodecTest** ([`tests/unit/CodecTest.cpp`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/CodecTest.cpp)) | `vso_protocol` (`codec.h`, `vmx_serial_if.h`) | Exercises `vso_uq1_15_from_float()`, `vso_uq1_15_to_float()`, `vso_uq1_15_clamp()`, `vso_copy_name()`, `vso_encode_packet()`, and `vso_decode_packet()` for UTF-8-safe truncation, round-trip encode/decode of every `vso_msg_type_t` (including `VSO_MAX_PEAK_BATCH_ENTRIES`), and strict rejection of invalid versions, trailing bytes, invalid enums, and bad bitmasks. |
| **TransportTest** ([`tests/unit/TransportTest.cpp`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/TransportTest.cpp)) | `vso_transport` (`vso::transport`) | Exercises `vso::transport::InMemoryTransport` bidirectional delivery and 1-byte chunking; `vso::transport::TcpServerTransport` / `vso::transport::TcpClientTransport` connect → send → drop → re-accept come-and-go lifecycle and auto-reconnect; and `vso::transport::SerialTransport` bidirectional streaming over macOS POSIX PTYs. |
| **ServerSessionTest** ([`tests/unit/ServerSessionTest.cpp`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/ServerSessionTest.cpp)) | `vso_server` (`vso::server`) | Exercises `vso::server::VmxBridge` and `vso::server::ServerSession` on `VSO_MSG_CLIENT_HELLO` → `VSO_MSG_SERVER_HELLO` + snapshot (`vso::server::VmxBridge::buildSnapshot()`) under 1-byte chunking; live deltas (`VSO_MSG_DEVICE_UPDATED`, `VSO_MSG_SESSION_UPDATED`); client commands (`vso::server::VmxBridge::executeCommand()`) with `VSO_MSG_ACK`/`VSO_MSG_NACK` (including stale handles returning `VSO_STATUS_ERR_NOT_FOUND`); `VSO_MSG_PEAK_BATCH` coalescing (`vso::server::VmxBridge::drainPeakBatches()`) and pause-on-disconnect gating; `VSO_MSG_PING`/`VSO_MSG_PONG`, heartbeat timeout disconnect, and unsolicited `VSO_MSG_CLIENT_HELLO` reboot resync. |
| **ClientModelTest** ([`tests/unit/ClientModelTest.cpp`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/unit/ClientModelTest.cpp)) | `vso_test_client` (`vso::test_client`) | Exercises `vso::server::ServerSession` ↔ `vso::test_client::ClientModel` end-to-end mirror synchronization (`vso::test_client::ClientSnapshot`), command round-trips, live peak meter updates, `vso::test_client::ClientModel::rehandshake()` epoch bump, and transport disconnect → reconnect state recovery. |
| **Integration.TwoProcessTcpLifecycle** ([`tests/integration/test_tcp_lifecycle.py`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/integration/test_tcp_lifecycle.py)) | `server/main.cpp` + `test_client/main.cpp` | Real OS two-process lifecycle over ephemeral localhost TCP (`vso::transport::TcpServerTransport` ↔ `vso::transport::TcpClientTransport`): handshake, snapshot sync, device/session volume & mute commands, `vso::test_client::ClientModel::rehandshake()`, abrupt client `SIGKILL`, server survival, and clean second client launch (`epoch=2`). |
| **Integration.TwoProcessSerialPty** ([`tests/integration/test_serial_pty.py`](https://github.com/kohsh/vmx-serial-observer/blob/main/tests/integration/test_serial_pty.py)) | `server/main.cpp` + `test_client/main.cpp` | macOS end-to-end `vso::transport::SerialTransport` verification across two bridged POSIX PTYs (`server --serial` ↔ `test_client --serial`): handshake, snapshot, volume command round-trip, and clean shutdown. |

---

## Continuous Integration & Sanitizers

Every push and pull request runs 12 CI matrix jobs in [`.github/workflows/ci.yml`](https://github.com/kohsh/vmx-serial-observer/blob/main/.github/workflows/ci.yml) plus the
automated Doxygen documentation check in [`.github/workflows/docs.yml`](https://github.com/kohsh/vmx-serial-observer/blob/main/.github/workflows/docs.yml):

| CI Job Group | Platforms / Presets | What It Enforces |
| :--- | :--- | :--- |
| **Host Build & Test** | Ubuntu (GCC), macOS (AppleClang), Windows (MSVC) × `host-debug` & `host-release` | Zero warnings (`-Wall -Wextra -Wpedantic -Werror -Wshadow` / `/W4 /WX`) and all unit + two-process integration tests passing. |
| **Sanitizers** | Ubuntu & macOS × `host-asan` (ASan + UBSan) & `host-tsan` (TSan) | Memory safety, undefined-behavior freedom, and race-free concurrency across Asio I/O, `vso::server::VmxBridge`, `vso::server::ServerSession`, and `vso::test_client::ClientModel` (including two-process integration tests under sanitizers). |
| **Firmware Build** | Ubuntu (`arm-none-eabi-gcc`) × `firmware-debug` & `firmware-release` | Ensures shared `vso_protocol` C11 code and STM32F411CE firmware (`client/main.c`) cross-compile cleanly with zero regressions. |
| **Documentation** | Ubuntu (`doxygen` + `graphviz`) | Strict `WARN_AS_ERROR = FAIL_ON_WARNINGS` HTML build and automatic deployment to GitHub Pages. |
