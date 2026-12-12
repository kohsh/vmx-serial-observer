# Build Architecture

Unified CMake build architecture spanning **C11 STM32F411CE FreeRTOS firmware** (`VSO_TARGET=firmware`) and **C++20 host executables, libraries, and test suites** (`VSO_TARGET=host`), connected through five shared portable C11 subsystems and strict `PUBLIC`/`PRIVATE`/`INTERFACE` include boundaries.

---

## Repository Layout: `src/` and `apps/`

The top level separates code by **which toolchain builds it**:

| Directory | What lives there | Built by | Rules it follows |
| :--- | :--- | :--- | :--- |
| `src/` | Every C11 and C++20 library and executable, including the command-line programs (`server`, `server_test_client`, `client_front_panel_sim`) and the firmware (`client`) | CMake, through the presets | One directory per target; public headers in `include/vso/<lib>/`; the CMake file layout below; `vso.py --run format` and `--run lint`; Doxygen modules |
| `tests/` | The C++ unit and integration tests of `src/`, and their CTest drivers | CMake | As `src/` |
| `apps/` | The native desktop front ends: `apps/macos/` (Swift package) and `apps/windows/` (.NET projects) | Their platform's own toolchain (SwiftPM; `dotnet` / MSBuild), driven by CMake through the `macos-app` and `windows-app` presets | Their language's conventions and tests (swift-testing, xUnit), run by CTest |

Rules for `apps/`:

1. **An app sits on top of the stack.** It reaches the C++ code only through `vso::app_core` (`AppCore.h`), and only through a language binding: Swift's C++ interop for the macOS app, the C++/CLI bridge for the Windows app. Nothing in `src/` or `tests/` may depend on anything in `apps/`.
2. **CMake is the entry point; the native toolchain does the work.** Each app directory has a `CMakeLists.txt` that only drives that toolchain: it builds what the app links first (`libvso_app_core.dylib` or `VsoBridge.dll`, under `<build>/app_sdk/`), then runs SwiftPM or `dotnet` on the app's own build files (`Package.swift`, the `.csproj` files), and registers the app's test suites with CTest. So `cmake --build --preset macos-app` (or `windows-app`) builds the whole app and `ctest --preset macos-app` (or `windows-app`) tests it; `vso.py`, `tools/macos/build_app.sh` and CI only call these presets. The app's build files still work on their own (Xcode or Visual Studio can open them) once the preset has built the library they link.

   | Preset | Builds (default target) | Run target | CTest tests |
   | :--- | :--- | :--- | :--- |
   | `macos-app` | `vso_macos_app`: `vso_app_core_sdk`, then `tools/macos/swift.sh build` (state in `<build>/swift`), then `tools/macos/bundle_app.sh`, which assembles and signs `<build>/VSO Mixer.app` (identity: `VSO_MACOS_SIGN_IDENTITY`, else `$VSO_SIGN_IDENTITY`, else "VSO Local Signing" if it exists, else ad hoc) | `run_macos_app` (opens the app) | `macOS.VsoKitTests` (`swift test`) |
   | `windows-app` | `vso_windows_app`: `vso_bridge`, then `dotnet publish` of `VsoMixer` into `<build>/VsoMixer` | `run_windows_app` (starts the app) | `Windows.VsoBridgeTests`, `Windows.VsoKitTests` (`dotnet test`); `Windows.Snapshot.Flyout`, `Windows.Snapshot.Settings` (the published app renders each window to `<build>/snapshots/`) |
3. **A C++ shim used by only one app lives with that app.** `apps/windows/VsoBridge/` is a real C++ target (`vso_bridge`, C++/CLI) because MSVC builds it, but it exists only for the Windows app and is wired to the C# projects (`apps/windows/VsoBridge.props`), so it stays next to them. `apps/windows/CMakeLists.txt` adds it; the top-level `CMakeLists.txt` adds the app directories only when `VSO_BUILD_APP_SDK` is on (on Windows, with a Visual Studio generator). A C++ library that more than one front end could use belongs in `src/` instead (as `vso::app_core` does).
4. **The `src/` tooling does not reach into `apps/`.** clang-format, clang-tidy and Doxygen cover `src/` and `tests/` only: clang-format cannot parse C++/CLI (`^` handles), so `apps/windows/VsoBridge/` is formatted by hand in the same style, and the C# projects build with `TreatWarningsAsErrors` and `EnforceCodeStyleInBuild` (`apps/windows/Directory.Build.props`).

A command-line program therefore goes in `src/`, even though it is an application: "app" here means a front end built by its own toolchain.

**One CMake entry point per platform.** With the presets, CMake builds every target of the development platform: the host presets build the libraries, programs and tests, including the web mixer's `.wasm` (see `VSO_BUILD_WEB_CLIENT`); the firmware presets build `client.elf`; `web` builds and tests the C libraries in WebAssembly; and `macos-app` or `windows-app` builds and tests the desktop app.

## Dual-Toolchain Dispatch & CMake Pipeline

A single top-level [`CMakeLists.txt`](https://github.com/kohsh/vmx-serial-observer/blob/main/CMakeLists.txt) and [`CMakePresets.json`](https://github.com/kohsh/vmx-serial-observer/blob/main/CMakePresets.json) drive every host and embedded build artifact. Before calling `project()`, the root configuration inspects `VSO_TARGET` (`host` or `firmware`) together with backend and feature selectors:

| CMake Variable / Option | Default | Scope | Purpose |
| :--- | :--- | :---: | :--- |
| `VSO_TARGET` | `host` | Root | Selects native host toolchain (`host`), cross-compiled bare-metal firmware (`firmware`), or WebAssembly (`web`: Emscripten, found by `cmake/VsoWebTarget.cmake`; builds only `vso::wire_protocol`, `vso::client_core` and the browser glue). |
| `VSO_HAL_BACKEND` | `stm32f4` | `firmware` | Selects the concrete `vso::client_hal` implementation and target CPU/FPU ABI (`VsoFirmwareTarget.cmake`). |
| `VSO_OS_BACKEND` | `freertos` | `firmware` | Selects the concrete `vso::client_os` kernel wrapper (`src/client_os/CMakeLists.txt`). |
| `VSO_BOARD` | `stm32f411ce_blackpill` | `host` / `firmware` | Selects the Board Support Package under `src/client/boards/<VSO_BOARD>/`. Host builds read only its display spec (`vso::board_spec`). |
| `VSO_BUILD_SERVER_TEST_CLIENT` | `ON` | `host` | Enables `vso::server_test_client`, `server_test_client`, `ClientModelTest`, and Tier 4 Python integration tests. |
| `VSO_BUILD_CLIENT_FRONT_PANEL_SIM` | `ON` | `host` | Enables `vso::client_front_panel_sim`, `client_front_panel_sim` (SDL2), and `ClientFrontPanelSimTest`. |
| `VSO_BUILD_TESTS` | `ON` | `host` | Enables `tests/CMakeLists.txt` (`vso_unit_tests` + two-process CTest drivers). |
| `VSO_BUILD_WEB_CLIENT` | `AUTO` | `host` | `AUTO` or `ON`: build the web client's `.wasm` in an inner Emscripten build of this tree (`vso_web_client_inner`, an `ExternalProject` in `<build>/web_client`, using Ninja or Makefiles) before `vso_web_assets` embeds it. `AUTO` does so when Emscripten is found (`EMSCRIPTEN_ROOT`, `$EMSDK` or `emcc` on PATH), `ON` fails without it, `OFF` uses `VSO_WEB_DIST_DIR`. |
| `VSO_WEB_DIST_DIR` | `<source>/build/web` | `host` | Build directory of the `web` preset, used for the `.wasm` when it is not built inside the host build (`VSO_BUILD_WEB_CLIENT` off, or no Emscripten). Without a `.wasm` there either, the page explains how to add it. |
| `VSO_BUILD_APP_SDK` | `OFF` | `host` (macOS, Windows) | Adds this platform's desktop app (see Repository Layout above). macOS: `vso_app_core_sdk` (`libvso_app_core.dylib` and the headers `AppCore.h` reaches, merged into `<build>/app_sdk/`) and `apps/macos/` (`vso_macos_app`, `run_macos_app`, the Swift tests). Windows (Visual Studio generator): `apps/windows/` (`vso_bridge`, `vso_windows_app`, `run_windows_app`, the C# and snapshot tests; without `dotnet`, `vso_windows_app` only says to install the .NET 10 SDK). The `macos-app` and `windows-app` presets turn it on (Release; macOS 26 deployment target; no C++ tests or tools). |

*(Click any box in the diagrams below to jump directly to its module or topic documentation.)*

@dot "Dual-Toolchain & Backend Dispatch Pipeline"
digraph dual_toolchain_dispatch {
    rankdir=TB;
    fontname="Helvetica";
    node [fontname="Helvetica", fontsize=11, shape=box, style="rounded,filled", margin="0.18,0.10"];
    edge [fontname="Helvetica", fontsize=10, color="#475569"];

    presets [label="CMakePresets.json\nhost-debug | host-release | host-asan | host-tsan\nmacos-app | windows-app | web\nfirmware-debug | firmware-release", fillcolor="#f1f5f9", color="#64748b"];
    root [label="CMakeLists.txt\nVSO_TARGET = host | firmware", fillcolor="#e0f2fe", color="#0284c7"];

    presets -> root;

    subgraph cluster_host_pipe {
        label="VSO_TARGET = host (Linux / macOS / Windows)";
        style="rounded,dashed";
        color="#3b82f6";
        fontcolor="#1d4ed8";

        host_lang [label="Native Toolchain\nLANGUAGES C CXX (+ OBJC OBJCXX on APPLE)\nOptional flags: ASan+UBSan or TSan", fillcolor="#dbeafe", color="#2563eb"];
        host_dirs [label="src/CMakeLists.txt (Host Branch)\nShared C11 + C++20 host libraries & apps\n+ tests/CMakeLists.txt (if VSO_BUILD_TESTS)", fillcolor="#dbeafe", color="#2563eb"];
        host_lang -> host_dirs;
    }

    subgraph cluster_fw_pipe {
        label="VSO_TARGET = firmware (STM32F411CE ARM Cortex-M4F)";
        style="rounded,dashed";
        color="#db2777";
        fontcolor="#9d174d";

        vs_bridge [label="cmake/VsoFirmwareVsBridge.cmake\n(Windows Visual Studio generator only)\nDelegates client target -> inner Ninja build", fillcolor="#fef3c7", color="#d97706"];
        arm_tc [label="cmake/VsoArmToolchain.cmake\nResolves arm-none-eabi-gcc:\nSTM32_TOOLCHAIN_PATH -> PATH -> OS globs -> FetchContent 13.2.rel1", fillcolor="#fce7f3", color="#db2777"];
        fw_tgt [label="cmake/VsoFirmwareTarget.cmake\nvso_configure_firmware_toolchain() -> stm32-cmake\nvso_configure_firmware_target_abi() -> -mthumb -mcpu=cortex-m4 -mfpu=fpv4-sp-d16", fillcolor="#fce7f3", color="#db2777"];
        fw_dirs [label="src/CMakeLists.txt (Firmware Branch)\nShared C11 + client_os (FreeRTOS) + client (VSO_BOARD)\n-> build/<preset>/src/client/client.elf", fillcolor="#fce7f3", color="#db2777", URL="\ref vso_client_firmware"];

        vs_bridge -> arm_tc [label="spawns inner Ninja", style=dashed];
        arm_tc -> fw_tgt;
        fw_tgt -> fw_dirs;
    }

    root -> host_lang [label="VSO_TARGET=host"];
    root -> vs_bridge [label="firmware + VS generator"];
    root -> arm_tc [label="firmware + Ninja / Makefiles"];
}
@enddot

Key mechanics in the `cmake/` bootstrap scripts:
- **`cmake/VsoFirmwareTarget.cmake`:** Keeps every portable C11 `CMakeLists.txt` completely free of MCU flags by setting `CMAKE_TOOLCHAIN_FILE` to `stm32-cmake` before `project(...)`, then propagating Cortex-M4F hard-float ABI flags (`-mthumb -mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard`) and `VSO_FREERTOS_PORT=GCC_ARM_CM4F` across all firmware targets.
- **`cmake/VsoArmToolchain.cmake`:** Resolves `arm-none-eabi-gcc` automatically across `STM32_TOOLCHAIN_PATH`, `PATH`, standard Windows/macOS/Linux installation paths, or a prebuilt Arm GNU Toolchain `13.2.rel1` download via `FetchContent`.
- **`cmake/VsoFirmwareVsBridge.cmake`:** Because MSBuild cannot invoke `arm-none-eabi-gcc` directly, configuring a firmware preset with the Visual Studio generator creates a lightweight solution whose `client` target drives an inner Ninja build in `${CMAKE_BINARY_DIR}/ninja` and copies `client.elf` back to `${CMAKE_BINARY_DIR}/src/client/client.elf`.
- **`cmake/VsoWarnings.cmake`:** Single source of the project warning policy, loaded right after `project()`. First-party targets call `vso_enable_strict_c_warnings(<target>)` or `vso_enable_strict_cxx_warnings(<target> [BASIC])`; targets that also compile vendor or runtime-stub files (`vso_client_hal` on firmware, `vso_board`, `client`) use `vso_enable_strict_c_warnings_on_sources(<sources>)` so STM32CubeF4 and newlib stubs stay unflagged. `BASIC` drops `-Wmissing-declarations` / `-Wdeprecated` for GoogleTest `TEST()` bodies and SDL's `main()`. Both C++ sets add `-Wmissing-designated-field-initializers` where the compiler has it (Clang 19 and later), so a Clang build rejects a designated initializer that leaves out a member with no default, as GCC's `-Wextra` does; spell such members out as `.member = {}`. MSVC always gets `/W4 /WX`. The same helpers make the target's linker warnings errors (`vso_enable_fatal_link_warnings(<target>)`, called directly for `client`), and `vso_silence_third_party_warnings(<target>...)` turns compiler warnings off for fetched code we build but don't own (SDL2).

### Warnings Are Errors

No build or check passes with a warning in it. Each tool enforces this itself, so a local build fails exactly where CI would:

| Tool | Where it is set | Notes |
| :--- | :--- | :--- |
| C / C++ compilers | `cmake/VsoWarnings.cmake` (`-Werror`, `/WX`) | First-party targets only; vendor and fetched code is never passed to the helpers, and SDL2 is built with warnings off |
| Linkers | `cmake/VsoWarnings.cmake` (`-fatal_warnings`, `--fatal-warnings`, `/WX`) | Executables and shared libraries of first-party targets, firmware included |
| CMake itself | the hidden `vso-base` configure preset (`errors`: `dev`, `deprecated`), inherited by every preset; the inner web client build passes `-Werror=dev -Werror=deprecated` | Covers fetched dependencies' CMake files too, except CMake 4.5's "strict" checks (which author warnings as errors turn on): dependencies are added with `vso_make_third_party_available()`, which turns those off for their CMake files only |
| clang-tidy | `WarningsAsErrors: '*'` in every `.clang-tidy` | `vso.py --run lint` and the code-quality CI job fail on any finding |
| Doxygen | `WARN_AS_ERROR = FAIL_ON_WARNINGS` | |
| Swift | `-Xswiftc -warnings-as-errors` in `apps/macos/CMakeLists.txt` | Compiler only: SwiftPM adds Xcode search paths that don't exist with just the Command Line Tools, and the linker warns about them |
| C# | `TreatWarningsAsErrors` in `apps/windows/Directory.Build.props` | |

A warning that can't be fixed in this repository gets a narrow, explained exception (a `NOLINT` naming the check and the reason, a disabled check with a comment in `.clang-tidy`) rather than a looser setting. GitHub's own actions still print Node deprecation notices (`download-artifact`, `deploy-pages`); those come from the actions, and go away when GitHub updates them.

### CMake File Layout

Every target-defining `CMakeLists.txt` uses the same labelled sections, in this order, omitting any it does not need:

1. `# ==== Options & Cache Variables ====`
2. `# ==== Dependencies (FetchContent / find_package) ====`
3. `# ==== Sources ====`: named source lists, with platform-selected files appended here via `if(WIN32)` / `elseif(APPLE)` / `else()` (never `#ifdef`s in shared sources; see [Host C++ File Organization & Platform Selection](https://github.com/kohsh/vmx-serial-observer/blob/main/docs/coding_style.md#4-host-c-file-organization--platform-selection))
4. `# ==== Target Definition ====`
5. `# ==== Include Directories ====`
6. `# ==== Link Libraries ====`
7. `# ==== Compile Features & Options ====`: `target_compile_features()` plus one `vso_enable_strict_*_warnings()` call per target
8. `# ==== Tests / Install / Custom Commands ====`

Files that choose between host and firmware backends (`src/client_hal`, `src/client_os`) keep this order and branch inside each section. The root `CMakeLists.txt` adds `Toolchain (must precede project())`, `Project`, and `Subdirectories` sections, and the `cmake/*.cmake` modules hold only functions and macros, so the layout does not apply to them.

---

## Component Dependency Graph (Bottom-Up & Testing Offshoots)

Reading strictly from **bottom (`Tier 0`) to top (`Tier 5`)**, external `FetchContent`/system dependencies feed into thin **C11 interfaces** and leaf **protocol/transport** libraries, which compose into testable **UI-free core libraries**, branch into **final host/firmware executables**, and feed directly into the three **testing & emulation offshoots** (`61` GoogleTest unit cases + `2` two-process CTests + `7`-check Renode HIL):

![VMX Serial Observer Bottom-Up Component Dependency Graph](docs/build_dependency_graph.svg)

*(Regenerate via `python3 tools/docs/generate_build_graph.py` — enforces orthogonal routing, semicircle line jumps, strictly 4 legend-matched link styles, and zero overlaps.)*

How to read the bottom-up tiers and the **four** connecting line types (with explicit direct CMake links shown directly into each consumer):
- **Solid blue lines (`PUBLIC`):** Public headers and link interfaces propagate upward to dependent targets (for example, `vso::wire_protocol` into `vso::client_core` / `vso::server_core` / `vso::server_test_client`, `vso::client_hal_if` & `vso::client_os_if` into `vso::client_drivers` / `vso::client_hal` / `vso::client_os`, and `vmx::core` into `vso::mixer_host` / `vso::mixer_mock` / `vso::server_core`, and `vso::mixer_host` into `vso::local_mixer` / `vso::server_core` / `vso::host_service`).
- **Dotted amber lines (`INTERFACE`):** Header-only / linker-flag contracts (`STM32CubeF4 & CMSIS` -> `vso::client_hal_startup`) and black-box runtime/emulation interfaces (`client.elf`, `client_front_panel_sim`, `server`, `server_test_client` exercised by **Tier 4 Two-Process Integration** and **Tier 5 Renode Full-ELF HIL**).
- **Dashed pink lines (`PRIVATE`):** Implementation-only libraries, third-party SDKs (`STM32CubeF4`, `FreeRTOS-Kernel`, `Standalone Asio`, `SDL2`, `FTXUI`, `CLI11 & fmt`), `vso::client_hal` inside `vso::client_drivers` / `vso::board`, direct executable composition (`client.elf` linking `vso::board`, `vso::client_os`, `vso::client_drivers`, `vso::client_core`, `vso::client_hal_startup`), and external runtime test runners (`Renode v1.17.1`, `Python 3 & CTest`). They terminate strictly inside their consuming target and never leak upward.
- **Muted dashed violet lines (`PRIVATE (unit test)`):** Explicit `PRIVATE` test links from `vso_unit_tests` (plus `GoogleTest v1.17.0`) into the eleven testable Tiers 1–3 UI-free core targets (`vso::wire_protocol`, `vso::server_transport`, `vso::mixer_host`, `vso::mixer_mock`, `vso::client_drivers`, `vso::client_core`, `vso::local_mixer`, `vso::client_front_panel_sim`, `vso::server_core`, `vso::host_service`, `vso::server_test_client`), dimmed and routed outside production corridors so production dependencies remain prominent.

Notice four deliberate boundary separations enforced in CMake:
1. **`vso::client_core` feeds `client.elf` directly (`PRIVATE`), not through `vso::board`:** `vso::board` binds interrupt targets at boot via `vsoBoardBindIrqTargets()` (`board.h`) without touching `system_context.h` or `vso::client_core`, and `vso::client_os` receives pre-scheduler tick/delay hooks via `vsoOsCreate()` with zero HAL dependency.
2. **`vso::client_drivers` umbrella (`vso_client_drivers`):** Exposes `PUBLIC` header interfaces (`vso::client_hal_if` and, for `st7789`/`serial_uart`/`serial_usb`, `vso::client_os_if`) while keeping concrete `vso::client_hal` (`stm32f4/` on firmware or `host_hal_stub.c` on host) `PRIVATE`.
3. **`vso::client_front_panel_sim` (`vso_client_front_panel_sim_core`):** Builds as a standalone host utility library with zero firmware, `vso::client_core` or `vso::wire_protocol` dependencies. Its panel size (`kLcdWidth` / `kLcdHeight` in `PanelProtocol.h`) comes from the active board's `vso::board_spec`, the same header the firmware sizes its strip buffers from.
4. **`vso::board_spec`:** Header-only `INTERFACE` library registered for both toolchains. It exposes only `src/client/boards/<VSO_BOARD>/include/vso/board/spec.h`: plain display-geometry constants (`VSO_BOARD_DISPLAY_WIDTH`, `_HEIGHT`, `_STRIP_H`, ...) with no HAL, OS or driver types. `VSO_BOARD` is therefore a cache variable on host builds too, where only this spec is read. `vso::client_core` stays board-agnostic and never includes it: `client` copies the constants into a `vsoUiDisplaySpec_t` that it passes to `vsoUiRender()`, so the UI layout is computed at run time from whatever panel the board declares.

---

## Project-Tree Visibility & Header Encapsulation Walls

Every CMake library separates its exported public header directory (`target_include_directories(... PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)`) from internal `.c`/`.cpp`/config headers (`PRIVATE`). Heavyweight third-party SDKs and platform headers are linked **`PRIVATE`** inside wrapper targets so they never appear on the compiler include path of downstream libraries, applications, or unit tests.

Inside the C++20 host libraries the same idea goes one level further: one class per `.h`/`.cpp` pair, thin `main.cpp` files, heavy includes confined to the fewest translation units, and platform code split into CMake-selected `_windows` / `_macos` / `_linux` / `_posix` source files instead of `#ifdef`s. See [Host C++ File Organization & Platform Selection](https://github.com/kohsh/vmx-serial-observer/blob/main/docs/coding_style.md#4-host-c-file-organization--platform-selection) in the coding style guide.

@dot "Header Visibility & Third-Party Isolation Walls"
digraph visibility_walls {
    rankdir=LR;
    fontname="Helvetica";
    node [fontname="Helvetica", fontsize=10, shape=box, style="rounded,filled", margin="0.14,0.08"];
    edge [fontname="Helvetica", fontsize=9];

    subgraph cluster_fw_walls {
        label="Firmware Encapsulation Walls (Zero Vendor SDK / RTOS / Pinout Leakage)";
        style="rounded";
        color="#db2777";
        fontcolor="#9d174d";

        sdk [label="STM32CubeF4 HAL & CMSIS\n+ stm32f4/config/stm32f4xx_hal_conf.h", fillcolor="#fee2e2", color="#dc2626"];
        rtos [label="FreeRTOS-Kernel V11.3.3\n+ freertos/config/FreeRTOSConfig.h", fillcolor="#fee2e2", color="#dc2626"];
        pinout [label="board_config.c\n(Black Pill GPIO/AF/TIM pin map)", fillcolor="#fee2e2", color="#dc2626"];

        hal_pub [label="vso::client_hal_if (PUBLIC)\ninclude/vso/client_hal/*.h", fillcolor="#fef9c3", color="#ca8a04", URL="\ref vso_client_hal"];
        os_pub [label="vso::client_os_if (PUBLIC)\ninclude/vso/client_os/os.h", fillcolor="#ecfccb", color="#65a30d", URL="\ref vso_client_os"];
        board_pub [label="board.h (vso::board contract)\nvsoBoardGetConfig()", fillcolor="#fbcfe8", color="#be185d", URL="\ref vso_client_firmware"];

        app_code [label="Portable C11 Drivers + Client App\nclient_drivers/*.c | client_core/*.c\nclient/main.c | system_context.c | tasks/*.c", fillcolor="#dcfce7", color="#16a34a", URL="\ref vso_client_firmware"];

        sdk -> hal_pub [label="PRIVATE inside vso_client_hal\n(WALLED OFF)", color="#dc2626", style=dashed];
        rtos -> os_pub [label="PRIVATE inside vso_client_os\n(WALLED OFF)", color="#dc2626", style=dashed];
        pinout -> board_pub [label="PRIVATE inside vso_board\n(WALLED OFF)", color="#dc2626", style=dashed];

        hal_pub -> app_code [label="visible", color="#16a34a"];
        os_pub -> app_code [label="visible", color="#16a34a"];
        board_pub -> app_code [label="visible to client", color="#16a34a"];
    }

    subgraph cluster_host_walls {
        label="Host Encapsulation Walls (Asio / UI / CLI Isolation)";
        style="rounded";
        color="#2563eb";
        fontcolor="#1d4ed8";

        asio [label="Standalone Asio 1.36.0\n+ Threads / ws2_32 / IOKit", fillcolor="#fee2e2", color="#dc2626"];
        ftxui [label="FTXUI v6.1.9\n(Interactive TUI)", fillcolor="#fee2e2", color="#dc2626"];
        sdl2 [label="SDL2 2.32.10\n(Desktop Window/Renderer)", fillcolor="#fee2e2", color="#dc2626"];
        cli_fmt [label="CLI11 v2.7.2 + fmt 12.2.1", fillcolor="#fee2e2", color="#dc2626"];

        tr_pub [label="vso::server_transport (PUBLIC)\ninclude/vso/server_transport/*.h", fillcolor="#dbeafe", color="#2563eb", URL="\ref vso_server_transport"];
        core_libs [label="vso::server_core | vso::host_service\nvso::server_test_client | vso::client_front_panel_sim\nvso_unit_tests", fillcolor="#dcfce7", color="#16a34a", URL="\ref vso_server"];
        exes [label="server | server_test_client\nclient_front_panel_sim", fillcolor="#e0e7ff", color="#4f46e5", URL="\ref vso_server_test_client"];

        asio -> tr_pub [label="PRIVATE inside server_transport\n(WALLED OFF)", color="#dc2626", style=dashed];
        tr_pub -> core_libs [label="visible", color="#16a34a"];
        ftxui -> exes [label="PRIVATE inside server_test_client", color="#dc2626", style=dashed];
        sdl2 -> exes [label="PRIVATE inside client_front_panel_sim", color="#dc2626", style=dashed];
        cli_fmt -> exes [label="PRIVATE inside server & test_client", color="#dc2626", style=dashed];
        core_libs -> exes [label="visible", color="#16a34a"];
    }
}
@enddot

### Project-Tree Visibility Matrix

Every component below can only `#include` headers from its own private paths plus the transitive `PUBLIC` / `INTERFACE` trees of its linked dependencies:

| Component / Target | Own Public Tree (`PUBLIC` / `INTERFACE`) | Own Private Tree (`PRIVATE`) | Transitive Visible Trees (`PUBLIC` Links) | Explicitly Invisible / Walled-Off Trees |
| :--- | :--- | :--- | :--- | :--- |
| **`vso::wire_protocol`** | `src/wire_protocol/include` | `src/wire_protocol/` | C11 standard library only | Everything else in `src/` and all external deps |
| **`vso::client_core`** | `src/client_core/include` | `src/client_core/` | `src/wire_protocol/include` | `client_hal`, `client_os`, `client_drivers`, STM32CubeF4, FreeRTOS, host code |
| **`vso::client_hal_if`** | `src/client_hal/include` | — | C11 standard library only | `stm32f4/`, `host/`, STM32CubeF4 HAL & CMSIS |
| **`vso::client_hal`** *(host)* | `src/client_hal/include` | `src/client_hal/host/` | — | `stm32f4/`, STM32CubeF4, `client_os`, `client_core` |
| **`vso::client_hal`** *(firmware)* | `src/client_hal/include` | `src/client_hal/stm32f4/`, `stm32f4/config/`, `HAL::STM32::F4`, `CMSIS::STM32::F4`, `STM32::F411xE` | — | `client_os`, `FreeRTOS`, `client_core`, `client_drivers` (HAL never leaks `STM32` upward) |
| **`vso::client_os_if`** | `src/client_os/include` | — | C11 standard library only | `freertos/`, FreeRTOS kernel headers |
| **`vso::client_os`** *(firmware)* | `src/client_os/include` | `src/client_os/freertos/`, `freertos/config/`, `freertos_kernel` | — *(pre-scheduler timing callbacks injected via `vsoOsCreate()`)* | `client_hal`, STM32CubeF4 HAL/CMSIS, `client_drivers`, `client_core`, `board.h` |
| **`vso::driver_{led,backlight,encoder}`** | `src/client_drivers/include` | `src/client_drivers/`, `PRIVATE vso::client_hal` | `src/client_hal/include` (`vso::client_hal_if`) | Concrete `vso::client_hal` backend internals, `client_os`, `client_core`, STM32CubeF4, FreeRTOS, `src/client/` |
| **`vso::driver_{st7789,serial_uart,serial_usb}`** | `src/client_drivers/include` | `src/client_drivers/`, `PRIVATE vso::client_hal` | `src/client_hal/include` (`vso::client_hal_if`), `src/client_os/include` (`vso::client_os_if`) | Concrete `vso::client_hal` backend internals, `client_core`, STM32CubeF4, FreeRTOS, `src/client/` |
| **`vso::board`** (`stm32f411ce_blackpill`) | — *(strictly `PRIVATE` links; `board.h` resolved by `client`)* | `src/client/boards/stm32f411ce_blackpill/` (`board_config.c`), `src/client/` (`board.h`), `PRIVATE vso::client_hal`, `PRIVATE vso::client_drivers` | — | `vso::client_core`, `vso::client_os_if`, STM32CubeF4 HAL/CMSIS (`stm32f4xx.h` is **not** visible), FreeRTOS kernel headers (`FreeRTOS.h` / `task.h` are **not** visible) |
| **`client`** (`client.elf`) | — | `src/client/` (`board.h`, `system_context.h`, `tasks/*.h`), `PRIVATE` links below | Direct access to `client_hal/include`, `client_os/include`, `client_drivers/include`, `client_core/include`, `wire_protocol/include`, CMSIS startup (`vso::client_hal_startup`) | `board_config.c` pin values (private to `vso::board`), `stm32f4/`, `freertos/`, STM32CubeF4 HAL headers, FreeRTOS kernel headers |
| **`vso::server_transport`** | `src/server_transport/include` | `src/server_transport/`, `asio_standalone`, OS socket/serial libs (`ws2_32`, `setupapi`, `IOKit`) | C++20 stdlib + OS APIs encapsulated inside `.cpp` | `wire_protocol`, `vmx`, `CLI11`, `fmt`, `FTXUI`, `SDL2` |
| **`vso::mixer_mock`** | `src/mixer_mock/include` | `src/mixer_mock/` (`MockVolumeMixer.cpp`, private `MockAudioDevice.*` / `MockAudioSession.*`) | `vmx::core` | `asio_standalone`, `CLI11`, `fmt`, `wire_protocol`, `server_*`, `client_*` |
| **`vso::mixer_host`** | `src/mixer_host/include` | `src/mixer_host/` (`MixerHost.cpp`, `PeakRateRequest.cpp`, private `PeakRateArbiter.*`) | `vmx::core` | `asio_standalone`, `CLI11`, `fmt`, `wire_protocol`, `mixer_mock`, `server_*`, `client_*` |
| **`vso::local_mixer`** | `src/local_mixer/include` | `src/local_mixer/` (`LocalMixerObserver.cpp`, private `LocalMixerState.*`, `MixerAdapter.*`, `DeviceAdapter.*`, `SessionAdapter.*`, `LocalMixerConversions.h`) | `mixer_host/include`, `vmx::core` | `asio_standalone`, `CLI11`, `fmt`, `wire_protocol`, `mixer_mock`, `server_*`, `client_*` |
| **`vso::host_service`** | `src/host_service/include` | `src/host_service/` (`ClientHost.cpp`, private `HostStatusModel.*`, `HostWorker.*`) | `server/include`, `server_transport/include`, `mixer_host/include`, `wire_protocol/include` (private, for `usb_identity.h`) | `asio_standalone`, `CLI11`, `fmt`, `mixer_mock`, `local_mixer`, `client_*` |
| **`vso::app_core`** | `src/app_core/include` | `src/app_core/` (`AppCore.cpp`) | `host_service/include`, `local_mixer/include` (and what they expose) | `asio_standalone`, `CLI11`, `fmt`, `client_*`; `mixer_mock` stays private |
| **`vso::server_core`** | `src/server/include` | `src/server/` (`VmxBridge.cpp`, private `VmxBridge{Mixer,Device,Session}Observer.*`, `ServerSession.cpp`) | `vmx::core`, `mixer_host/include`, `wire_protocol/include`, `server_transport/include` | `asio_standalone`, `CLI11`, `fmt`, `server_test_client`, `client_*` |
| **`vso_server_app`** *(internal)* | — *(private headers next to sources)* | `src/server/` (`ServerOptions`, `HostConfig`, `PortListing`, `Logging`, `ShutdownSignal_*`, `LocalTime_*`), `CLI11::CLI11` (only in `ServerOptions.cpp`), `fmt::fmt` | `src/server/include`, `host_service/include`, `vmx::core`, `wire_protocol/include`, `server_transport/include` | `asio_standalone`, `FTXUI`, `SDL2`, `client_*` |
| **`server`** *(exe)* | — | `src/server/main.cpp`, `fmt::fmt` | `vso_server_app` (private headers by relative include), `src/server/include`, `vmx::core`, `wire_protocol/include`, `server_transport/include` | `CLI11`, `asio_standalone`, `FTXUI`, `SDL2`, `client_*` |
| **`vso::server_test_client`** (`*_core`) | `src/server_test_client/include` | `src/server_test_client/ClientModel.cpp`, private `LocalTime_*` | `wire_protocol/include`, `server_transport/include` | `FTXUI`, `CLI11`, `fmt`, `asio_standalone`, `vmx`, `vso::server_core` |
| **`vso_server_test_client_app`** *(internal)* | — *(private headers next to sources)* | `src/server_test_client/` (`TestClientOptions`, `HeadlessRunner`, `InteractiveRunner`, `InteractiveView`, `InteractiveInput`, `InteractiveState.h`, `MixerRows`), `FTXUI`, `CLI11` (only in `TestClientOptions.cpp`), `fmt` | `src/server_test_client/include`, `wire_protocol/include`, `server_transport/include` | `asio_standalone`, `vmx`, `vso::server_core`, `SDL2` |
| **`server_test_client`** *(exe)* | — | `src/server_test_client/main.cpp`, `fmt` | `vso_server_test_client_app` (private headers by relative include), `src/server_test_client/include`, `wire_protocol/include`, `server_transport/include` | `asio_standalone`, `vmx`, `vso::server_core`, `SDL2` |
| **`vso::client_front_panel_sim`** (`*_core`) | `src/client_front_panel_sim/include` | `src/client_front_panel_sim/`, `Threads`, `ws2_32` | C++20 stdlib, `<vso/board/spec.h>` (`vso::board_spec`) | `client_core`, `wire_protocol`, `SDL2`, `asio_standalone`, `vmx`, `server*` |
| **`client_front_panel_sim`** *(exe)* | — | `src/client_front_panel_sim/main.cpp`, `SDL2` | `src/client_front_panel_sim/include` | `client_core`, `wire_protocol`, `asio_standalone`, `FTXUI`, `server*` |
| **`vso_unit_tests`** *(exe)* | — | `tests/`, `GTest::gtest_main`, `GTest::gmock` | `src/server/` and `src/server_test_client/` private headers of `vso_server_app` / `vso_server_test_client_app` (explicit `PRIVATE` include paths), public include trees of `server_core`, `server_transport`, `wire_protocol`, `client_core`, `client_drivers`, `client_hal_if`, `client_os_if`, `server_test_client`, `client_front_panel_sim` | `asio_standalone`, `FTXUI`, `SDL2`, `CLI11`, `fmt`, private `.cpp`/internal `src/client/` firmware files |

---

## Complete Target & FetchContent Inventory

### CMake Targets Across Host & Firmware

| CMake Target | Alias | Kind | Language | `VSO_TARGET` | Direct `target_link_libraries` | Source Directory |
| :--- | :--- | :---: | :---: | :---: | :--- | :--- |
| `vso_wire_protocol` | `vso::wire_protocol` | `STATIC` | C11 | `host` & `firmware` | — | `src/wire_protocol/` |
| `vso_client_core` | `vso::client_core` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::wire_protocol` | `src/client_core/` |
| `vso_client_hal_if` | `vso::client_hal_if` | `INTERFACE` | C11 | `host` & `firmware` | — | `src/client_hal/include/` |
| `vso_client_hal` | `vso::client_hal` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal_if`; firmware adds `PRIVATE HAL::STM32::F4*`, `CMSIS::STM32::F4`, `STM32::F411xE` | `src/client_hal/` |
| `vso_client_hal_startup` | `vso::client_hal_startup` | `INTERFACE` | ASM / C | `firmware` | `INTERFACE CMSIS::STM32::F411CE`, `STM32::NoSys` | `src/client_hal/` |
| `vso_client_os_if` | `vso::client_os_if` | `INTERFACE` | C11 | `host` & `firmware` | — | `src/client_os/include/` |
| `vso_client_os` | `vso::client_os` | `STATIC` | C11 | `firmware` | `PUBLIC vso::client_os_if`; `PRIVATE freertos_kernel` | `src/client_os/` |
| `vso_driver_led` | `vso::driver_led` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal_if`; `PRIVATE vso::client_hal` | `src/client_drivers/` |
| `vso_driver_backlight` | `vso::driver_backlight` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal_if`; `PRIVATE vso::client_hal` | `src/client_drivers/` |
| `vso_driver_encoder` | `vso::driver_encoder` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal_if`; `PRIVATE vso::client_hal` | `src/client_drivers/` |
| `vso_driver_st7789` | `vso::driver_st7789` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal_if`, `vso::client_os_if`; `PRIVATE vso::client_hal` | `src/client_drivers/` |
| `vso_driver_serial_uart` | `vso::driver_serial_uart` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal_if`, `vso::client_os_if`; `PRIVATE vso::client_hal` | `src/client_drivers/` |
| `vso_driver_serial_usb` | `vso::driver_serial_usb` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal_if`, `vso::client_os_if`; `PRIVATE vso::client_hal` | `src/client_drivers/` |
| `vso_client_drivers` | `vso::client_drivers` | `INTERFACE` | C11 | `host` & `firmware` | `INTERFACE` all 6 `vso::driver_*` targets | `src/client_drivers/` |
| `vso_board_spec` | `vso::board_spec` | `INTERFACE` | C11 header | `host` / `firmware` | — | `src/board_spec/` → `src/client/boards/<VSO_BOARD>/include/` |
| `vso_board` | `vso::board` | `OBJECT` | C11 | `firmware` | `PRIVATE vso::client_hal`, `vso::client_drivers` | `src/client/boards/<VSO_BOARD>/` |
| `client` (`client.elf`) | — | `EXECUTABLE` | C11 + ASM | `firmware` | `PRIVATE vso::board`, `vso::board_spec`, `vso::wire_protocol`, `vso::client_core`, `vso::client_drivers`, `vso::client_hal`, `vso::client_os`, `vso::client_hal_startup` | `src/client/` |
| `asio_standalone` | — | `INTERFACE` | C++ | `host` | `INTERFACE ws2_32`, `mswsock` (on `WIN32`) | `src/server_transport/` |
| `vso_server_transport` | `vso::server_transport` | `STATIC` | C++20 | `host` | `PRIVATE asio_standalone`, `Threads::Threads`, `setupapi` (Win) / `IOKit`+`CoreFoundation` (macOS) | `src/server_transport/` |
| `vso_mixer_mock` | `vso::mixer_mock` | `STATIC` | C++20 | `host` | `PUBLIC vmx::core` | `src/mixer_mock/` |
| `vso_mixer_host` | `vso::mixer_host` | `STATIC` | C++20 | `host` | `PUBLIC vmx::core` | `src/mixer_host/` |
| `vso_local_mixer` | `vso::local_mixer` | `STATIC` | C++20 | `host` | `PUBLIC vso::mixer_host` | `src/local_mixer/` |
| `vso_host_service` | `vso::host_service` | `STATIC` | C++20 | `host` | `PUBLIC vso::server_core`, `vso::server_transport`, `vso::web_service`, `vso::mixer_host`; `PRIVATE vso::wire_protocol`, `Threads::Threads` | `src/host_service/` |
| `vso_web_client` | `vso::web_client` | `STATIC` | C11 | `host` / `web` | `PUBLIC vso::client_core` | `src/web_client/` |
| `vso_web_client_wasm` | — | `vso_web_client.wasm` (standalone, no imports) | C11 | `web` | `PRIVATE vso::client_core`; exports the `web_client.h` API and its memory | `src/web_client/` |
| `vso_web_service` | `vso::web_service` | `STATIC` | C++20 | `host` | `PUBLIC vso::server_transport`; `PRIVATE crow_headers` (Crow on `asio_standalone`), `Threads::Threads` | `src/web_service/` |
| `vso_web_assets` | `vso::web_assets` | `STATIC` | C++20 | `host` | `PUBLIC vso::web_service`; generated `web_assets_data.inc` (target `vso_web_assets_data`, `tools/cmake/embed_files.cmake`, run on every build) | `src/web_assets/` |
| `vso_app_core` | `vso::app_core` | `STATIC` | C++20 | `host` | `PUBLIC vso::local_mixer`, `vso::host_service`; `PRIVATE vso::mixer_mock`, `vso::web_assets` | `src/app_core/` |
| `vso_app_core_sdk` | — | `SHARED` (`libvso_app_core.dylib`) | C++20 | `host` (macOS, `VSO_BUILD_APP_SDK`) | Same sources and links as `vso_app_core`; a post-build step (`tools/cmake/copy_headers.cmake`) merges its public include directories into `<build>/app_sdk/include` | `src/app_core/` |
| `vso_macos_app` | — | custom (`VSO Mixer.app`) | Swift 6 (SwiftPM) | `host` (macOS, `VSO_BUILD_APP_SDK`) | depends on `vso_app_core_sdk`; runs `tools/macos/swift.sh build` and `tools/macos/bundle_app.sh`; `run_macos_app` opens the result | `apps/macos/` |
| `vso_windows_app` | — | custom (`VsoMixer/` folder) | C# (.NET 10, WinUI 3) | `host` (Windows, `VSO_BUILD_APP_SDK`) | depends on `vso_bridge`; runs `dotnet publish` of `apps/windows/VsoMixer`; `run_windows_app` starts the result | `apps/windows/` |
| `vso_web_client_inner` | — | `ExternalProject` (inner `VSO_TARGET=web` build) | C11 | `host` (`VSO_BUILD_WEB_CLIENT`, Emscripten found) | builds `vso_web_client_wasm` in `<build>/web_client`; `vso_web_assets_data` depends on it | `src/web_assets/` |
| `vso_bridge` | — | `SHARED` (`VsoBridge.dll`, a .NET 10 assembly) | C++20, C++/CLI (`/clr:netcore`) | `host` (Windows, `VSO_BUILD_APP_SDK`, Visual Studio generator) | `PRIVATE vso::app_core`; output in `<build>/app_sdk/bin` with `Ijwhost.dll`, referenced by the C# projects through `apps/windows/VsoBridge.props` | `apps/windows/VsoBridge/` |
| `vso_server_core` | `vso::server_core` | `STATIC` | C++20 | `host` | `PUBLIC vmx::core`, `vso::mixer_host`, `vso::wire_protocol`, `vso::server_transport` | `src/server/` |
| `vso_server_app` | — | `STATIC` | C++20 | `host` | `PUBLIC vso::server_core`, `vso::host_service`, `vso::mixer_mock`; `PRIVATE CLI11::CLI11`, `fmt::fmt` | `src/server/` |
| `server` | — | `EXECUTABLE` | C++20 | `host` | `PRIVATE vso_server_app`, `fmt::fmt` | `src/server/` |
| `vso_server_test_client_core` | `vso::server_test_client` | `STATIC` | C++20 | `host` | `PUBLIC vso::wire_protocol`, `vso::server_transport` | `src/server_test_client/` |
| `vso_server_test_client_app` | — | `STATIC` | C++20 | `host` | `PUBLIC vso::server_test_client`; `PRIVATE CLI11::CLI11`, `fmt::fmt`, `ftxui::component` | `src/server_test_client/` |
| `server_test_client` | — | `EXECUTABLE` | C++20 | `host` | `PRIVATE vso_server_test_client_app`, `fmt::fmt` | `src/server_test_client/` |
| `vso_client_front_panel_sim_core` | `vso::client_front_panel_sim` | `STATIC` | C++20 | `host` | `PUBLIC vso::board_spec`; `PRIVATE Threads::Threads`, `ws2_32` (Win) | `src/client_front_panel_sim/` |
| `client_front_panel_sim` | — | `EXECUTABLE` | C++20 | `host` | `PRIVATE vso::client_front_panel_sim`, `SDL2::SDL2` / `SDL2::SDL2-static`, `SDL2::SDL2main` | `src/client_front_panel_sim/` |
| `vso_unit_tests` | — | `EXECUTABLE` | C++20 | `host` | `PRIVATE vso::server_core`, `vso::app_core`, `vso::host_service`, `vso::local_mixer`, `vso::mixer_host`, `vso::mixer_mock`, `vso_server_app`, `vso::server_transport`, `vso::wire_protocol`, `vso::client_core`, `vso::client_drivers`, `GTest::gtest_main`, `GTest::gmock`, optional `vso::server_test_client` + `vso_server_test_client_app` / `vso::client_front_panel_sim` | `tests/` |

### External `FetchContent` & System Dependencies

| Dependency | Pinned Version / Tag | Resolved By | Encapsulating Target(s) | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **Asio (Standalone)** | `asio-1-36-0` | `src/server_transport/CMakeLists.txt` | `asio_standalone` (`PRIVATE` in `vso_server_transport`) | Asynchronous TCP, serial, and timer I/O (`ASIO_STANDALONE`, `ASIO_NO_DEPRECATED`). |
| **Crow** | `v1.3.5` | `src/web_service/CMakeLists.txt` | `crow_headers` (`PRIVATE` in `vso_web_service`; header-only, its own CMake project not built) | HTTP server for the web mixer page and the `/ws` WebSocket endpoint, on the same standalone Asio (`CROW_DISABLE_STATIC_DIR`). |
| **CLI11** | `v2.7.2` | `cmake/VsoHostDeps.cmake` (called by `src/CMakeLists.txt`) | `PRIVATE` in `server` and `server_test_client` | Command-line option parsing. |
| **fmt** | `12.2.1` | `cmake/VsoHostDeps.cmake` (called by `src/CMakeLists.txt`) | `PRIVATE` in `server` and `server_test_client` | Formatted console logging and TUI output (`FMT_SYSTEM_HEADERS=ON`). |
| **vmx** | `v0.2.0` | `cmake/VsoHostDeps.cmake` | `PUBLIC` in `vso_mixer_mock`, `vso_mixer_host` and `vso_server_core` (`vmx::core`) | Cross-platform CoreAudio (macOS `OBJC`/`OBJCXX`) / WASAPI (Windows) audio session control. |
| **FTXUI** | `v6.1.9` | `src/server_test_client/CMakeLists.txt` | `PRIVATE` in `server_test_client` (`ftxui::component`) | Interactive terminal UI; cleanly excluded from `vso_server_test_client_core`. |
| **SDL2** | `2.32.10` *(fallback)* | `src/client_front_panel_sim/CMakeLists.txt` | `PRIVATE` in `client_front_panel_sim` | Reuses system `find_package(SDL2 QUIET)` when installed, or fetches prebuilt VC (Win) / builds static SDL2 (Unix). |
| **GoogleTest / GoogleMock** | `v1.17.0` | `tests/CMakeLists.txt` | `PRIVATE` in `vso_unit_tests` | Unit test runner and mock assertions. |
| **stm32-cmake** | `8cafff4e6fc97bbdee786129fcd79180d757014e` | `cmake/VsoFirmwareTarget.cmake` | Firmware toolchain (`stm32_gcc.cmake`) | Provides `stm32/f4`, `stm32_fetch_cmsis`, `stm32_fetch_hal`, linker script & size reporting. |
| **CMSIS & STM32CubeF4** | Managed via `stm32-cmake` | `src/client_hal/CMakeLists.txt` | `PRIVATE` in `vso_client_hal` + `vso_client_hal_startup` | Vendor register headers (`STM32F411xE`) and HAL drivers remain invisible above `vso::client_hal`. |
| **FreeRTOS-Kernel** | `V11.3.3` | `src/client_os/CMakeLists.txt` | `PRIVATE` in `vso_client_os` (`freertos_kernel`) | `GCC_ARM_CM4F` port with `FREERTOS_HEAP=4` and `freertos/config/FreeRTOSConfig.h`. |
| **Arm GNU Toolchain** | `13.2.rel1` *(fallback)* | `cmake/VsoArmToolchain.cmake` | Compiler toolchain (`arm-none-eabi-gcc`) | Auto-discovered first; downloaded only when absent locally. |
| **Ninja** | `v1.12.1` *(Win VS fallback)* | `cmake/VsoFirmwareVsBridge.cmake` | Inner firmware build generator on VS | Reuses PATH / Visual Studio bundled Ninja before fetching `ninja-win.zip`. |
