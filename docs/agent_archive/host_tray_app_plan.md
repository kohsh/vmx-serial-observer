# Host Tray App Plan

Status: **all four phases done (2026-12-11),** except Phase 4's optional device view. Each phase below lists where it differs from its outline.

Phase 1 differs from this plan in these places:
- `TcpServerTransport` is kept for its existing users. The CLI serves TCP through `TcpListener`.
- A fixed serial port is reported as present for as long as the watcher runs. `SerialTransport`'s reconnect loop does the waiting, so no platform code checks whether a path exists.
- `ServerSession` no longer logs "ServerSession started on"; whoever starts the session logs it, once per source. It reports link and handshake changes through `ServerSessionConfig::statusCallback`.
- `ClientHost` shares one epoch counter (`ServerSessionConfig::epochSource`) between its sessions, so epochs keep counting across clients as they did with one session.
- The CLI gained `--max-clients`.

## Goals

Run the host server as a taskbar / menu bar app on Windows and macOS:
- An OS-native, polished UI with per-device and per-app volume and mute, and live peak meters, backed by **one volume mixer observer of its own**.
- The app hosts the observer bridge for hardware and network clients, shows each client's connection status (waiting, connecting, connected, error), and serves **several clients at once**: VSO devices over serial, and clients over TCP.
- TCP stays, for testing (Renode, the test client) and for clients on the local network. Later, a web mixer page served by the host, for an old phone or tablet.
- Network clients (TCP and, later, WebSocket) can be **switched off** in the UI, since the wire protocol has no authentication yet.
- The apps can **launch at login** (an option).
- The native layers are written in Swift (macOS) and C# (Windows). They bind **directly to the C++ libraries in this repository** (Swift's C++ interop; a C++/CLI or C++/WinRT layer on Windows), with no flat C API in between. Each app owns its binding.
- The existing headless `server` CLI keeps working, rebuilt on the same reusable pieces, and gains multiple clients too.

Not in scope: remembering per-app volume across app restarts. It needs a stable per-app key that vmx doesn't expose yet (its session ids change whenever an app restarts), and vmx is not being changed for now. Windows already remembers per-app volume itself.

## Approach: One Mixer, One Observer per Consumer

Every consumer gets its own volume mixer observer on the same mixer:
- **`LocalMixerObserver` (new):** the app UI's observer. It keeps a UI-grade model with full names, app icon paths, PIDs and plain float volumes.
- **`VmxBridge` (existing), one per connected client:** each serial or TCP client gets its own `VmxBridge` and `ServerSession`, so each keeps its own handles, snapshot ids, peak period and heartbeat. The wire-format code stays essentially as it is, and the wire protocol does not change.

vmx already supports this: `VolumeMixer`, `AudioDevice` and `AudioSession` each hold a list of observers, and every observer receives every event and peak sample. A change made from any knob, any network client or the UI goes to the OS mixer, and vmx reports it to every observer, so all consumers stay in step with no sync code between them.

Two things are shared, and the plan has to provide them:
1. **One `vmx::VolumeMixer` per process.** Two mixer instances would, on macOS, create two CoreAudio process taps per app, each needing the System Audio Recording permission and each applying volume and mute. The host process creates the mixer once and hands it to every observer (`main.cpp` already does this for `VmxBridge`).
2. **The peak sampling rate.** `setPeakSamplingPeriod()` applies to the whole mixer. Today `VmxBridge` sets it directly, and forces it to 0 when it stops, which would cut off every other consumer's meters whenever one client disconnected. A small arbiter replaces those direct calls: each observer holds a peak-rate request, and the mixer runs at the fastest requested period, stopping when there are none.

Accepted costs:
- The two observer types each implement the attach/detach bookkeeping (watch new devices and sessions, drop removed ones), roughly 300 lines. If the copies drift apart, that walk can be pulled into a shared helper later. It is not done up front.
- Each client adds one observer set on the mixer. That's cheap for the handful of clients expected; the host caps the client count (default 8).

## Where the Server Stands

- **One client at a time.** `TcpServerTransport` accepts one connection and rejects any other while it is open. `SerialTransport` serves one port, and the auto-detect resolver picks the single best match. `ServerSession` is one transport, one client.
- **The peak rate is set by a consumer.** `VmxBridge` calls `setPeakSamplingPeriod()` in three places, and `ServerSession` drives it through `setActivePeakSamplingPeriod()`.
- **The auto-detecting, wait-for-device serial logic lives in the CLI.** `createAutoSerialTransport()` in `TransportFactory.cpp` (part of the CLI-only `vso_server_app`) holds the port resolver and the "waiting for device" logging. The status is only ever printed, never exposed.
- **There is no connection status model.** `ServerSession::state()` is just `Disconnected` / `Connected`, and the serial transport doesn't report "waiting for a port" vs "port open, no client yet".
- **The mock mixer is internal to the CLI** (`MockVolumeMixer` etc.), though the apps will want it for previews and UI tests.

## Target Shape

```
                          vmx::core
                              │
                  vso::mixer_host ── MixerHost: owns the one vmx::VolumeMixer
                  (+ vso::mixer_mock)  (real or mock) and arbitrates peak rate
                              │
          ┌───────────────────┴──────────────────────────┐
   vso::server_core                               vso::local_mixer
   VmxBridge + ServerSession                      LocalMixerObserver (UI):
   (one pair per client)                          model, pull API, commands
          │                                              │
   vso::host_service                                     │
   ClientHost: serial port watcher + TCP listener        │
   (+ WebSocket in Phase 4), one connection per          │
   client, per-source and per-client status              │
          │                                              │
   ┌──────┴──────────┬───────────────────────────────────┴─────┐
 server (CLI)   macOS menu bar app                   Windows tray app
               (Swift, C++ interop)            (C#, C++/CLI or C++/WinRT)
```

## Design

### `vso::mixer_host`: the shared mixer

New library in `src/mixer_host/`, linking `vmx::core`.
- `MixerHost` creates and owns the process's single `vmx::VolumeMixer` (`vmx::createVolumeMixer()`, or a mock from `vso::mixer_mock`) and gives out `std::shared_ptr` access to it.
- `requestPeakPeriod(ms)` returns a move-only `PeakRateRequest` (RAII: destroying it withdraws the request; `update(ms)` changes it). The mixer runs at the smallest non-zero requested period, or 0 when none remain.
- The mock mixer moves to its own `vso::mixer_mock` library, so the CLI, the tests and the apps' preview modes share it.

### `vso::server_core`: the per-client observer

- `VmxBridge` takes a `MixerHost` instead of a bare mixer, and holds its own `PeakRateRequest` in place of its three direct `setPeakSamplingPeriod()` calls. Its observers, handle allocation, `buildSnapshot()`, `drainPeakBatches()` and `executeCommand()` are unchanged.
- Several `VmxBridge`s can run on one mixer at once; starting or stopping one doesn't affect the others.
- `ServerSession` is unchanged apart from following that.
- **Acceptance:** for a scripted mock-mixer scenario, the wire message stream is byte-identical before and after.

### `vso::server_transport`: many connections

- **`TcpListener` (new):** accepts any number of connections up to a cap, and hands each one out as its own `ITransport` (built on the existing `TcpStreamSession`). It replaces `TcpServerTransport`, whose single-client behaviour becomes "cap of 1".
- **`SerialPortWatcher` (new):** polls `enumerateSerialPorts()` + the VSO name matching and reports every matching port as it appears and disappears. The host opens a `SerialTransport` for each one, pinned to that port. A fixed `--serial <path>` is just a watcher for one path.
- **Status hooks:** `SerialTransport` reports "port opened", and `ServerSession` reports handshake completion, rather than either being inferred from log text.
- The TCP bind address stays `127.0.0.1` by default; serving the local network means binding `0.0.0.0` (or a chosen interface).

### `vso::host_service`: the client host

New library in `src/host_service/`.
- **`ClientHost`** takes the `MixerHost` and runs the client sources that are enabled: the serial watcher (auto or a fixed path) and/or a TCP listener (bind address, port). For each new client it creates a `ClientConnection`: the transport, a `VmxBridge` and a `ServerSession`.
- **Sources switch on and off at run time.** Turning the network sources off closes their listeners and disconnects their clients, leaving serial clients untouched. This is what the apps' "network clients" setting drives.
- **Status model, per source and per client:**
  - Serial source: `Stopped`, `WaitingForDevice`, or serving.
  - TCP source: `Off`, `Listening` (address and port), or `Error`.
  - Each client: `PortOpen` / `Accepted` (link up, no handshake yet), `Connected` (with endpoint, USB description for serial, session epoch, `ServerSessionStats`), and `Disconnected` (reason).
- Changes come through the same pull + wake pattern as `LocalMixerObserver`: `takeEvents()`, `snapshot()` (the sources and the client list) and a wake callback.
- Config covers which sources are on, serial port and baud, TCP bind address and port, client cap, default peak period and heartbeat timeout.

### `vso::local_mixer`: the UI observer

New library in `src/local_mixer/`.
- **Model types** are plain value structs: `LocalDevice {id, name, state, isDefault, volume (float 0..1), muted}` and `LocalSession {id, deviceId, processId, name, iconPath, state, canControl, isSystemSounds, volume, muted}`. Keys are vmx's string ids.
- **Pull API.** `takeEvents()` returns the ordered changes since the last call (each carrying the full new record), `takePeaks()` returns the latest peak per device and session, and `snapshot()` returns the full current state. An optional wake callback (`std::function<void()>`) says "something is queued". This is what the bindings want: Swift can't implement C++ virtual interfaces, and a native UI must update its views on the main thread anyway, so it does wake → hop to the main thread → drain, and polls peaks at display refresh rate.
- **Peaks on demand:** `setPeakPeriod(ms)` updates its `PeakRateRequest`, so the app only samples peaks while its panel is open.
- **Commands:** `setDeviceVolume(id, float)`, `setDeviceMute`, `setSessionVolume`, `setSessionMute`, returning a status.
- Its public types are kept binding-friendly: value structs, `std::string`, `std::vector`, enums, no templates or inheritance in the API.

### The CLI

`server` becomes a thin host: one `MixerHost` (real or mock) and a `ClientHost`.
- `--tcp` and `--serial` may now be given together, and both serve several clients. Status changes are printed as the log lines it prints today.
- **Acceptance:** for today's invocations with one client, `--help`, `--list-ports`, exit codes and the log lines are byte-identical; the 7-check Renode E2E passes.

## Phase 1: Refactor (one commit each, full gate before each)

| Task | Change |
| :-- | :-- |
| H1 | **Pin current behaviour.** Add a test that drives `VmxBridge` + `ServerSession` over `InMemoryTransport` with a scripted `MockVolumeMixer` scenario and records the exact wire stream, plus captured CLI output. No production change. |
| H2 | **`vso::mixer_mock`.** Move `MockVolumeMixer` / `MockAudioDevice` / `MockAudioSession` out of `vso_server_app` into their own library. Behaviour unchanged. |
| H3 | **`vso::mixer_host`.** `MixerHost` and `PeakRateRequest`. Tests for the arbitration: fastest request wins, withdrawing a request lowers the rate, no requests means 0. Nothing uses it yet. |
| H4 | **`VmxBridge` on `MixerHost`.** Replace the direct `setPeakSamplingPeriod()` calls with a `PeakRateRequest`; `main.cpp` creates the `MixerHost`. H1's wire stream must be byte-identical. Add a test with two bridges on one mixer: both see every change, and stopping one leaves the other's peaks running. |
| H5 | **`vso::local_mixer`.** `LocalMixerObserver` with its model, pull + wake API, commands and peak request. Tests against the mock mixer, including running beside `VmxBridge`s on the same mixer. Run under ASan and TSan. |
| H6 | **`TcpListener`.** Multiple TCP connections, each its own `ITransport`, with a cap. Tests: several clients at once, one disconnecting leaves the rest, the cap rejects the extra. `TcpServerTransport` users move over. |
| H7 | **`SerialPortWatcher` and status hooks.** Report VSO ports appearing and disappearing; "port opened" from `SerialTransport`; handshake completion from `ServerSession`. Tests with PTYs (as today) and `InMemoryTransport`. |
| H8 | **`vso::host_service`.** `ClientHost`, `ClientConnection`, run-time source switching and the status model, taking over the auto-detect resolver from the CLI. Tests: a serial client and two TCP clients at once; a change made by one is seen by the others; switching TCP off drops only the TCP clients; unplug/replug returns to waiting and back. Run under ASan and TSan. |
| H9 | **CLI on the new pieces.** `main.cpp` composes `MixerHost` + `ClientHost`; `--tcp` and `--serial` together; multiple clients. H1's captured output must still match, and the Renode E2E must pass. |
| H10 | **Docs.** `build_architecture.md` (target table, dependency graph, header walls), `testing_strategy.md`, README components and server usage; Doxygen 0 warnings. |

## Decisions for Phases 2–4 (2026-12-11)

- **macOS app:**
  - SwiftPM with Swift's C++ interop, built from the command line (no Xcode needed).
  - CMake builds the C++ libraries, and a script assembles the `.app` bundle.
  - Signed with a local self-signed code-signing certificate, so the audio permission survives rebuilds.
  - Needs **macOS 26 or later**.
- **Windows app:**
  - **WinUI 3** (Windows App SDK) in C#, with a C++/CLI (`/clr:netcore`) bridge to the C++ libraries.
  - It must also work well on **Windows 10**: Mica falls back to Acrylic or a solid backdrop, and no Windows 11-only APIs are used without a fallback.
  - Built on this Mac without a compiler. It is verified by a GitHub Actions Windows job on a separate pushed branch (not `main`).
- **Web client:**
  - Emscripten and Node come from Homebrew.
  - The page is a native HTML touch mixer (sliders, mutes, peak meters). The wasm build of `wire_protocol` and `client_core` speaks the protocol and keeps the state.
  - **Off by default.** It is turned on by an app setting or a CLI option, and then listens on the host's local network (`0.0.0.0` and a port), so a phone on the same Wi-Fi can reach it.

## Phase 2: macOS Menu Bar App (done 2026-12-11)

Done in `a081eb3`..`bd1682d`. It differs from the outline below in these places:
- The apps bind to one facade, `vso::app_core::AppCore` (M1), not to the three libraries. It owns the mixer, the observer and the `ClientHost`, takes plain-value settings, never throws, and wakes the app through a C function pointer. The Windows app will bind to it too.
- Swift links `libvso_app_core.dylib` (the `macos-app` preset), not the static libraries, so CMake resolves vmx's frameworks.
- The Command Line Tools for macOS 27 lack Swift's `CxxStdlib` overlay and the SwiftUI and swift-testing macro plugins' search paths. So VsoKit reads `std::string` and `std::vector` through small helpers, the test target adds the testing plugin path, and `tools/macos/swift.sh` builds against the macOS 26 SDK.
- CI: `ci-macos.yml`'s `macos-app` job (on `macos-26`) runs the Swift tests and builds the bundle, signed ad hoc.


- `apps/macos/`: SwiftUI with `MenuBarExtra` (window style) for the popover: device section; per-app rows with icon, name, slider, mute and peak meter; and a connections section listing the serial and TCP sources and each connected client with its status.
- Binds to `vso::mixer_host`, `vso::local_mixer` and `vso::host_service` through Swift's C++ interop. CMake builds the static libraries; the Swift side is an Xcode project or SwiftPM package (to decide when starting).
- **Settings window:**
  - launch at login, via `SMAppService`
  - serial (auto or a fixed port)
  - **network clients** on/off (TCP, and WebSocket once Phase 4 lands), port, and local-network vs this-Mac-only; off by default until the protocol has authentication
- The app bundle carries the `NSAudioCaptureUsageDescription` Info.plist and is signed, since the app (not the CLI) now needs the System Audio Recording permission. The UI shows when per-app control is unavailable because permission is missing.
- **CI:** added as the last task, once the app is done and ready for automation.

## Phase 3: Windows Tray App (done 2026-12-11)

Done in `9a08376`..`c8c0d23`, written on a Mac and verified only by GitHub Actions on the `windows-app-ci` branch. It differs from the outline below in these places:
- **WinUI 3 over a C++/CLI bridge to `AppCore`**, as with the macOS app, not to the three libraries. `vso_bridge` (`apps/windows/VsoBridge/`, `/clr:netcore`, .NET 10) is a `VsoCore` handle with managed copies of the settings, snapshots and statuses; `AppCore`'s C wake callback reaches .NET through a weak `GCHandle`. To keep the bridge buildable, `AppCore.h` had to stop reaching `<mutex>` and `<thread>`, which C++/CLI rejects: the status types moved to `ClientHostStatus.h` and `ServerSessionStats.h`.
- **Three projects** in `apps/windows/`: `VsoBridge`; `VsoKit`, the UI-free model (settings store, launch at login, local URLs, status wording, the flyout's view model), unit-tested with xUnit; and `VsoMixer`, the WinUI 3 app (Windows App SDK 2.7, unpackaged and self-contained, so nothing is installed besides the folder).
- **The tray icon** is H.NotifyIcon.WinUI, drawn from the system icon font. **Launch at login** is the `HKCU` Run key, starting the app with `--startup` (tray only). Settings are JSON in `%LOCALAPPDATA%\VSO Mixer\`.
- **Windows 10:** the backdrop falls back from Mica to acrylic to a solid colour, the rounded-corner request is ignored there, and the icon glyphs exist in both Segoe Fluent Icons and Segoe MDL2 Assets. No Windows 11-only API is used without a fallback.
- **Testing:** `VsoBridge.Tests` and `VsoKit.Tests` (xUnit, on the mock mixer), and `VsoMixer --snapshot` / `--snapshot-settings`, which render the flyout and the settings window to PNGs in CI as a smoke test of the WinUI layer. Neither real WASAPI audio nor the tray interaction (clicks, focus) is exercised in CI; those need a run on a Windows desktop.
- **Findings on the way:** an unpackaged WinUI app needs `EnableMsixTooling` or it gets no `.pri` and cannot load its XAML; Windows CI also exposed a race in a `ClientHost` test and, on Ubuntu, a data race in stopping Crow from another thread (now stopped from its own loop) and GCC warnings that Clang now reports too (`-Wmissing-designated-field-initializers`).
- **CI for everything:** `ci-windows-app.yml` (bridge, C# tests, app, snapshots), plus the `web` job in `ci-ubuntu.yml` (Emscripten 7.0.5, the wasm tests, `Integration.WebMixer`) and the `macos-app` job in `ci-macos.yml`.


- `apps/windows/`: C# tray app with a flyout that matches the Windows 11 volume flyout style, plus the same connections section and settings as macOS. WinUI 3 or WPF is to decide when starting.
- Binds to the same libraries through a thin C++/CLI or C++/WinRT layer owned by the app.
- Launch at login through the registry Run key or a startup task.
- **CI:** added as the last task, once the app is done and ready for automation.

## Phase 4: Web Mixer Client (done 2026-12-11, except the optional device view)

Done in `c8ba786`..`4094e0d`. It differs from the outline below in these places:
- **The C code needed no changes.** `wire_protocol` and `client_core` build with Emscripten as they are, and their tests pass under Node. The only adjustment was in a test: `ClientUiGoldenTest` keeps a 150 KB framebuffer on the stack, so the wasm test binary gets a 1 MB stack.
- **Emscripten 7.0.5 and Node come from Homebrew** (not emsdk); `cmake/VsoWebTarget.cmake` finds them through `EMSCRIPTEN_ROOT`, `$EMSDK` or `em-config`. The `web` preset builds `vso_web_client.wasm`: a standalone 22 KB module with no imports, so its loader (`vso-client.mjs`) is all the JavaScript glue there is.
- **The glue is `vso::web_client`**, an instance-based C API over `client_core` (feed, tick, take bytes to send, read devices and sessions, set volume, mute and the peak period). The browser runs the same handshake, heartbeat, volume coalescing and peak hold as the firmware.
- **Crow v1.3.5 (BSD-3-Clause, maintained)** was used, header-only on the repository's standalone asio; the fallback was not needed. Two of its defaults had to be overridden: its own SIGINT and SIGTERM handlers (cleared, so `server` still stops on Ctrl+C), and the catch-all route ending its response twice (which broke keep-alive after a 404).
- **The web mixer has its own switch**, separate from TCP's "network clients", as decided: `server --web [port]` (8080 by default, `--web-bind` defaulting to `0.0.0.0`), `AppSettings::bWebEnabled`, and a Web Mixer section in the macOS settings window that lists the URLs to open.
- **The page and the `.wasm` are embedded** by `vso::web_assets` at build time, from the `web` preset's build directory (`VSO_WEB_DIST_DIR`); a host built without it serves a page that explains how to add it.
- **Testing:** `WebListenerTest`, `WebClientTest`, `WebAssetsTest`, `ClientHostTest` (a browser driven in-process), `AppCoreTest`, the Swift `WebMixerTests`, and `Integration.WebMixer`, where Node plays two browsers with the loader and `.wasm` that `server --web` serves.
- **Not done:** step 4, the optional device view (`client_ui` into a `<canvas>`). It stays here as future work.

A mixer page for an old phone or tablet on the local network, served by the host itself. It runs this repository's **C client code compiled to WebAssembly**, so the browser speaks the real wire protocol from the same source as the firmware, and is also a test of how reusable that code is.

**How reusable it looks.** Both libraries are plain C that use nothing beyond the standard C library, so neither needs source changes to build with Emscripten:
- `vso::wire_protocol` (COBS, CRC16, frame and codec), using only `stdint.h`, `stddef.h`, `stdbool.h` and `string.h`.
- `vso::client_core`, using only `wire_protocol` plus `string.h` and `stdio.h` (`snprintf`):
  - `client_proto`: handshake, snapshot and heartbeat
  - `client_state`: the mixer model
  - `client_app`: input to commands
  - `client_ui`: rendering to a framebuffer at any supported panel size

Any change the port does need is a finding to record, and goes in as its own commit.

**Server side.** Browsers can't open raw TCP sockets, so a new `vso::web_service` library serves the page's static files over HTTP and accepts **WebSocket** clients. Each WebSocket connection carries the same byte stream as serial or TCP, so it is just another `ITransport`, and `ClientHost` gives it a `VmxBridge` + `ServerSession` like any other client, under the same "network clients" switch.
- **Framework: Crow** is the likely fit. It is header-only C++ on standalone asio (which this repository already uses), with routing, static files and WebSockets, and is available through CMake `FetchContent`.
- Check its maintenance state and licence at the start of the phase. The fallback is cpp-httplib (HTTP) plus IXWebSocket.

**Browser side, built up in steps** (each a commit, each usable on its own):
1. **Toolchain.** A `web` CMake preset using the Emscripten toolchain file (emsdk installed locally, pinned version) that builds `wire_protocol` and `client_core` unchanged. The existing wire protocol and client tests are compiled with Emscripten and run under Node, to show the code behaves the same in WebAssembly.
2. **Glue.** A small C file exporting a browser-facing API: feed received bytes in, take bytes to send out, read the client state, and send input (select, volume, mute). `client_core` has no HAL or RTOS dependencies (the host-side unit tests already call it directly), so the glue only wires it to those calls. JavaScript does only the WebSocket I/O and the DOM.
3. **Mixer page.** A phone-friendly HTML mixer drawn from `client_state`: devices and apps, sliders, mute, peak meters, connection state.
4. **Device view (optional).** `client_ui` renders into a `<canvas>`, pixel-identical to the hardware panel, with on-screen knobs, i.e. a VSO device emulated in the browser.

The page and the `.wasm` file are embedded into the host binary at build time, so there is nothing to install alongside it.

## Open Decisions

1. **Authentication for network clients** (deferred). Network clients stay switchable, and off by default, until this is designed.
2. ~~**Emscripten in CI**~~ (Phase 4): done, as the `web` job in `ci-ubuntu.yml`.
