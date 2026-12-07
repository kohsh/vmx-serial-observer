# Build Architecture

Unified CMake build architecture spanning **C11 STM32F411CE FreeRTOS firmware** (`VSO_TARGET=firmware`) and **C++20 host executables, libraries, and test suites** (`VSO_TARGET=host`), connected through five shared portable C11 subsystems and strict `PUBLIC`/`PRIVATE`/`INTERFACE` include boundaries.

---

## Dual-Toolchain Dispatch & CMake Pipeline

A single top-level [`CMakeLists.txt`](https://github.com/kohsh/vmx-serial-observer/blob/main/CMakeLists.txt) and [`CMakePresets.json`](https://github.com/kohsh/vmx-serial-observer/blob/main/CMakePresets.json) drive every host and embedded build artifact. Before calling `project()`, the root configuration inspects `VSO_TARGET` (`host` or `firmware`) together with backend and feature selectors:

| CMake Variable / Option | Default | Scope | Purpose |
| :--- | :--- | :---: | :--- |
| `VSO_TARGET` | `host` | Root | Selects native host toolchain (`host`) vs. cross-compiled bare-metal firmware (`firmware`). |
| `VSO_HAL_BACKEND` | `stm32f4` | `firmware` | Selects the concrete `vso::client_hal` implementation and target CPU/FPU ABI (`VsoFirmwareTarget.cmake`). |
| `VSO_OS_BACKEND` | `freertos` | `firmware` | Selects the concrete `vso::client_os` kernel wrapper (`src/client_os/CMakeLists.txt`). |
| `VSO_BOARD` | `stm32f411ce_blackpill` | `firmware` | Selects the Board Support Package under `src/client/boards/<VSO_BOARD>/`. |
| `VSO_BUILD_SERVER_TEST_CLIENT` | `ON` | `host` | Enables `vso::server_test_client`, `server_test_client`, `ClientModelTest`, and Tier 4 Python integration tests. |
| `VSO_BUILD_CLIENT_FRONT_PANEL_SIM` | `ON` | `host` | Enables `vso::client_front_panel_sim`, `client_front_panel_sim` (SDL2), and `ClientFrontPanelSimTest`. |
| `VSO_BUILD_TESTS` | `ON` | `host` | Enables `tests/CMakeLists.txt` (`vso_unit_tests` + two-process CTest drivers). |

*(Click any box in the diagrams below to jump directly to its module or topic documentation.)*

@dot "Dual-Toolchain & Backend Dispatch Pipeline"
digraph dual_toolchain_dispatch {
    rankdir=TB;
    fontname="Helvetica";
    node [fontname="Helvetica", fontsize=11, shape=box, style="rounded,filled", margin="0.18,0.10"];
    edge [fontname="Helvetica", fontsize=10, color="#475569"];

    presets [label="CMakePresets.json\nhost-debug | host-release | host-asan | host-tsan\nfirmware-debug | firmware-release", fillcolor="#f1f5f9", color="#64748b"];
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

---

## Component Dependency Graph (What Feeds Into What)

The five portable **C11** subdirectories in `src/` compile on **both** host and firmware presets, feeding up into either the **C++20 host executables & test harness** (`host`) or the **bare-metal FreeRTOS `client.elf` binary** (`firmware`).

@dot "End-to-End Build Dependency Graph"
digraph build_dependency_graph {
    rankdir=TB;
    compound=true;
    fontname="Helvetica";
    node [fontname="Helvetica", fontsize=10, shape=box, style="rounded,filled", margin="0.14,0.08"];
    edge [fontname="Helvetica", fontsize=9, color="#475569"];

    subgraph cluster_shared {
        label="Shared Portable C11 Layer (Compiled on Both VSO_TARGET=host and VSO_TARGET=firmware)";
        style="rounded";
        color="#d97706";
        fontcolor="#b45309";

        wp [label="vso::wire_protocol\n(vso_wire_protocol STATIC)\ncobs | crc16 | frame | codec", fillcolor="#fef3c7", color="#d97706", URL="\ref vso_wire_protocol"];
        cc [label="vso::client_core\n(vso_client_core STATIC)\nstate | proto | app | gfx | font | ui", fillcolor="#ffedd5", color="#ea580c", URL="\ref vso_client_core"];
        hal_if [label="vso::client_hal_if\n(vso_client_hal_if INTERFACE)\ngpio | pwm | quad_timer | spi | system | timebase | uart | usb_pcd", fillcolor="#fef9c3", color="#ca8a04", URL="\ref vso_client_hal"];
        hal_impl [label="vso::client_hal (vso_client_hal STATIC)\nhost: host/host_hal_stub.c\nfirmware: stm32f4/stm32_*.c (+ PRIVATE HAL::STM32::F4)", fillcolor="#fef9c3", color="#ca8a04", URL="\ref vso_client_hal"];
        os_if [label="vso::client_os_if\n(vso_client_os_if INTERFACE)\nos.h", fillcolor="#ecfccb", color="#65a30d", URL="\ref vso_client_os"];

        drv_simple [label="vso::driver_led | vso::driver_backlight | vso::driver_encoder\n(3 standalone STATIC libs -> vso::client_drivers)", fillcolor="#fed7aa", color="#c2410c", URL="\ref vso_client_drivers"];
        drv_os [label="vso::driver_st7789 | vso::driver_serial_uart | vso::driver_serial_usb\n(3 standalone STATIC libs -> vso::client_drivers)", fillcolor="#fed7aa", color="#c2410c", URL="\ref vso_client_drivers"];

        cc -> wp [label="PUBLIC"];
        hal_impl -> hal_if [label="PUBLIC"];
        drv_simple -> hal_impl [label="PUBLIC"];
        drv_os -> hal_impl [label="PUBLIC"];
        drv_os -> os_if [label="PUBLIC"];
    }

    subgraph cluster_firmware {
        label="Firmware Build Only (VSO_TARGET=firmware -> arm-none-eabi-gcc)";
        style="rounded";
        color="#db2777";
        fontcolor="#9d174d";

        os_impl [label="vso::client_os (STATIC)\nfreertos/os_freertos.c\n(+ PRIVATE freertos_kernel)", fillcolor="#fce7f3", color="#db2777", URL="\ref vso_client_os"];
        hal_startup [label="vso::client_hal_startup (INTERFACE)\nCMSIS::STM32::F411CE | STM32::NoSys", fillcolor="#fce7f3", color="#db2777", URL="\ref vso_client_hal"];
        board [label="vso::board (OBJECT)\nboards/stm32f411ce_blackpill/\nboard_config | board_irqs | syscalls | sysmem", fillcolor="#fbcfe8", color="#be185d", URL="\ref vso_client_firmware"];
        client_elf [label="client (client.elf EXECUTABLE)\nmain.c | system_context.c\ntasks/task_{protocol,input,display}.c", fillcolor="#f9a8d4", color="#9d174d", URL="\ref vso_client_firmware"];

        os_impl -> os_if [label="PUBLIC"];
        os_impl -> hal_if [label="PRIVATE"];
        board -> hal_if [label="PUBLIC"];
        board -> os_if [label="PUBLIC"];
        board -> cc [label="PUBLIC"];
        board -> drv_simple [label="PUBLIC vso::client_drivers"];
        board -> drv_os [label="PUBLIC vso::client_drivers"];

        client_elf -> board [label="PRIVATE"];
        client_elf -> wp [label="PRIVATE"];
        client_elf -> cc [label="PRIVATE"];
        client_elf -> drv_simple [label="PRIVATE"];
        client_elf -> drv_os [label="PRIVATE"];
        client_elf -> hal_impl [label="PRIVATE"];
        client_elf -> os_impl [label="PRIVATE"];
        client_elf -> hal_startup [label="PRIVATE"];
    }

    subgraph cluster_host {
        label="Host Build Only (VSO_TARGET=host -> C++20 Native Toolchain)";
        style="rounded";
        color="#2563eb";
        fontcolor="#1d4ed8";

        transport [label="vso::server_transport (STATIC)\nInMemory | TcpServer | TcpClient | Serial | Discovery\n(+ PRIVATE asio_standalone)", fillcolor="#dbeafe", color="#2563eb", URL="\ref vso_server_transport"];
        srv_core [label="vso::server_core (STATIC)\nVmxBridge | ServerSession\n(+ PUBLIC vmx::core)", fillcolor="#bfdbfe", color="#1d4ed8", URL="\ref vso_server"];
        srv_exe [label="server (EXECUTABLE)\nserver/main.cpp\n(+ PRIVATE CLI11, fmt)", fillcolor="#93c5fd", color="#1e40af", URL="\ref vso_server"];

        cli_core [label="vso::server_test_client (STATIC)\nvso_server_test_client_core\nClientModel", fillcolor="#e0e7ff", color="#4f46e5", URL="\ref vso_server_test_client"];
        cli_exe [label="server_test_client (EXECUTABLE)\nHeadlessRunner | InteractiveRunner\n(+ PRIVATE FTXUI, CLI11, fmt)", fillcolor="#c7d2fe", color="#4338ca", URL="\ref vso_server_test_client"];

        sim_core [label="vso::client_front_panel_sim (STATIC)\nvso_client_front_panel_sim_core\nPanelProtocol | KnobController | RenodeBridgeClient", fillcolor="#d1fae5", color="#059669", URL="\ref vso_client_front_panel_sim"];
        sim_exe [label="client_front_panel_sim (EXECUTABLE)\nmain.cpp (+ PRIVATE SDL2)", fillcolor="#a7f3d0", color="#047857", URL="\ref vso_client_front_panel_sim"];

        unit_tests [label="vso_unit_tests (EXECUTABLE)\n55 GoogleTest cases\n(+ PRIVATE GTest::gtest_main, gmock)", fillcolor="#ede9fe", color="#7c3aed", URL="\ref testing_strategy"];
        int_tests [label="Tier 4 Python CTests + Tier 5 Renode HIL\nTwoProcessTcpLifecycle | TwoProcessSerialPty\nsim/renode/run_e2e.py & sim/run_emulator.py", fillcolor="#f3e8ff", color="#9333ea", URL="\ref testing_strategy"];

        srv_core -> wp [label="PUBLIC"];
        srv_core -> transport [label="PUBLIC"];
        srv_exe -> srv_core [label="PRIVATE"];

        cli_core -> wp [label="PUBLIC"];
        cli_core -> transport [label="PUBLIC"];
        cli_exe -> cli_core [label="PRIVATE"];

        sim_core -> cc [label="PUBLIC"];
        sim_exe -> sim_core [label="PRIVATE"];

        unit_tests -> srv_core [label="PRIVATE"];
        unit_tests -> cc [label="PRIVATE"];
        unit_tests -> drv_simple [label="PRIVATE"];
        unit_tests -> drv_os [label="PRIVATE"];
        unit_tests -> cli_core [label="PRIVATE"];
        unit_tests -> sim_core [label="PRIVATE"];

        srv_exe -> int_tests [label="runtime", style=dotted];
        cli_exe -> int_tests [label="runtime", style=dotted];
        sim_exe -> int_tests [label="runtime", style=dotted];
    }

    client_elf -> int_tests [label="Tier 5 Renode ELF", style=dotted, color="#db2777"];
}
@enddot

Notice two intentional architectural bridges in the dependency graph:
1. **`vso::client_drivers` umbrella (`vso_client_drivers`):** Links the six individually compiled driver static libraries (`vso::driver_led`, `vso::driver_backlight`, `vso::driver_encoder`, `vso::driver_st7789`, `vso::driver_serial_uart`, `vso::driver_serial_usb`) together while allowing host unit tests (`ClientDriversTest`) or embedded apps to inspect or link drivers cleanly against `vso::client_hal` (`host_hal_stub.c` on host) and header-only `vso::client_os_if`.
2. **`vso::client_front_panel_sim` (`vso_client_front_panel_sim_core`):** Links `vso::client_core` (`PUBLIC`) on the host so the virtual front-panel bridge reuses canonical wire/UI constants (display geometry, backlight bounds, button/knob mappings) without depending on SDL2 or Renode at unit-test time.

---

## Project-Tree Visibility & Header Encapsulation Walls

Every CMake library separates its exported public header directory (`target_include_directories(... PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)`) from internal `.c`/`.cpp`/config headers (`PRIVATE`). Heavyweight third-party SDKs and platform headers are linked **`PRIVATE`** inside wrapper targets so they never appear on the compiler include path of downstream libraries, applications, or unit tests.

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
        pinout [label="board_pinout.h\n(Black Pill GPIO/AF/TIM pin map)", fillcolor="#fee2e2", color="#dc2626"];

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
        core_libs [label="vso::server_core | vso::server_test_client\nvso::client_front_panel_sim | vso_unit_tests", fillcolor="#dcfce7", color="#16a34a", URL="\ref vso_server"];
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
| **`vso::client_os`** *(firmware)* | `src/client_os/include` | `src/client_os/freertos/`, `freertos/config/`, `freertos_kernel`, `src/client_hal/include` | — | STM32CubeF4 HAL/CMSIS, `client_drivers`, `client_core`, `board.h` |
| **`vso::driver_{led,backlight,encoder}`** | `src/client_drivers/include` | `src/client_drivers/` | `src/client_hal/include` | `client_os`, `client_core`, STM32CubeF4, FreeRTOS, `src/client/` |
| **`vso::driver_{st7789,serial_uart,serial_usb}`** | `src/client_drivers/include` | `src/client_drivers/` | `src/client_hal/include`, `src/client_os/include` | `client_core`, STM32CubeF4, FreeRTOS, `src/client/` |
| **`vso::board`** (`stm32f411ce_blackpill`) | Inherits `PUBLIC` links below (`board.h` is resolved via `-Isrc/client`) | `src/client/boards/stm32f411ce_blackpill/` (`board_pinout.h`), `src/client/` | `client_hal/include`, `client_os/include`, `client_drivers/include`, `client_core/include`, `wire_protocol/include` | STM32CubeF4 HAL/CMSIS (`stm32f4xx.h` is **not** visible), FreeRTOS kernel headers (`FreeRTOS.h` / `task.h` are **not** visible) |
| **`client`** (`client.elf`) | — | `src/client/` (`board.h`, `system_context.h`, `tasks/*.h`) | `client_hal/include`, `client_os/include`, `client_drivers/include`, `client_core/include`, `wire_protocol/include`, CMSIS startup (`vso::client_hal_startup`) | `board_pinout.h` (private to `vso::board`), `stm32f4/`, `freertos/`, STM32CubeF4 HAL headers, FreeRTOS kernel headers |
| **`vso::server_transport`** | `src/server_transport/include` | `src/server_transport/`, `asio_standalone`, OS socket/serial libs (`ws2_32`, `setupapi`, `IOKit`) | C++20 stdlib + OS APIs encapsulated inside `.cpp` | `wire_protocol`, `vmx`, `CLI11`, `fmt`, `FTXUI`, `SDL2` |
| **`vso::server_core`** | `src/server/include` | `src/server/` (`VmxBridge.cpp`, `ServerSession.cpp`) | `vmx::core`, `wire_protocol/include`, `server_transport/include` | `asio_standalone`, `CLI11`, `fmt`, `server_test_client`, `client_*` |
| **`server`** *(exe)* | — | `src/server/main.cpp`, `CLI11::CLI11`, `fmt::fmt` | `src/server/include`, `vmx::core`, `wire_protocol/include`, `server_transport/include` | `asio_standalone`, `FTXUI`, `SDL2`, `client_*` |
| **`vso::server_test_client`** (`*_core`) | `src/server_test_client/include` | `src/server_test_client/ClientModel.cpp` | `wire_protocol/include`, `server_transport/include` | `FTXUI`, `CLI11`, `fmt`, `asio_standalone`, `vmx`, `vso::server_core` |
| **`server_test_client`** *(exe)* | — | `src/server_test_client/` (`main.cpp`, `HeadlessRunner.*`, `InteractiveRunner.*`), `FTXUI`, `CLI11`, `fmt` | `src/server_test_client/include`, `wire_protocol/include`, `server_transport/include` | `asio_standalone`, `vmx`, `vso::server_core`, `SDL2` |
| **`vso::client_front_panel_sim`** (`*_core`) | `src/client_front_panel_sim/include` | `src/client_front_panel_sim/`, `Threads`, `ws2_32` | `client_core/include`, `wire_protocol/include` | `SDL2`, `asio_standalone`, `vmx`, `server*` |
| **`client_front_panel_sim`** *(exe)* | — | `src/client_front_panel_sim/main.cpp`, `SDL2` | `src/client_front_panel_sim/include`, `client_core/include`, `wire_protocol/include` | `asio_standalone`, `FTXUI`, `server*` |
| **`vso_unit_tests`** *(exe)* | — | `tests/`, `GTest::gtest_main`, `GTest::gmock`, `ws2_32` | Public include trees of `server_core`, `client_core`, `client_drivers`, `client_hal`, `client_os_if`, `wire_protocol`, `server_transport`, `server_test_client`, `client_front_panel_sim` | `asio_standalone`, `FTXUI`, `SDL2`, `CLI11`, `fmt`, private `.cpp`/internal `src/client/` firmware files |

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
| `vso_client_os` | `vso::client_os` | `STATIC` | C11 | `firmware` | `PUBLIC vso::client_os_if`; `PRIVATE vso::client_hal_if`, `freertos_kernel` | `src/client_os/` |
| `vso_driver_led` | `vso::driver_led` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal` | `src/client_drivers/` |
| `vso_driver_backlight` | `vso::driver_backlight` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal` | `src/client_drivers/` |
| `vso_driver_encoder` | `vso::driver_encoder` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal` | `src/client_drivers/` |
| `vso_driver_st7789` | `vso::driver_st7789` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal`, `vso::client_os_if` | `src/client_drivers/` |
| `vso_driver_serial_uart` | `vso::driver_serial_uart` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal`, `vso::client_os_if` | `src/client_drivers/` |
| `vso_driver_serial_usb` | `vso::driver_serial_usb` | `STATIC` | C11 | `host` & `firmware` | `PUBLIC vso::client_hal`, `vso::client_os_if` | `src/client_drivers/` |
| `vso_client_drivers` | `vso::client_drivers` | `INTERFACE` | C11 | `host` & `firmware` | `INTERFACE` all 6 `vso::driver_*` targets | `src/client_drivers/` |
| `vso_board` | `vso::board` | `OBJECT` | C11 | `firmware` | `PUBLIC vso::client_hal_if`, `vso::client_os_if`, `vso::client_drivers`, `vso::client_core` | `src/client/boards/<VSO_BOARD>/` |
| `client` (`client.elf`) | — | `EXECUTABLE` | C11 + ASM | `firmware` | `PRIVATE vso::board`, `vso::wire_protocol`, `vso::client_core`, `vso::client_drivers`, `vso::client_hal`, `vso::client_os`, `vso::client_hal_startup` | `src/client/` |
| `asio_standalone` | — | `INTERFACE` | C++ | `host` | `INTERFACE ws2_32`, `mswsock` (on `WIN32`) | `src/server_transport/` |
| `vso_server_transport` | `vso::server_transport` | `STATIC` | C++20 | `host` | `PRIVATE asio_standalone`, `Threads::Threads`, `setupapi` (Win) / `IOKit`+`CoreFoundation` (macOS) | `src/server_transport/` |
| `vso_server_core` | `vso::server_core` | `STATIC` | C++20 | `host` | `PUBLIC vmx::core`, `vso::wire_protocol`, `vso::server_transport` | `src/server/` |
| `server` | — | `EXECUTABLE` | C++20 | `host` | `PRIVATE vso::server_core`, `CLI11::CLI11`, `fmt::fmt` | `src/server/` |
| `vso_server_test_client_core` | `vso::server_test_client` | `STATIC` | C++20 | `host` | `PUBLIC vso::wire_protocol`, `vso::server_transport` | `src/server_test_client/` |
| `server_test_client` | — | `EXECUTABLE` | C++20 | `host` | `PRIVATE vso::server_test_client`, `CLI11::CLI11`, `fmt::fmt`, `ftxui::component` | `src/server_test_client/` |
| `vso_client_front_panel_sim_core` | `vso::client_front_panel_sim` | `STATIC` | C++20 | `host` | `PUBLIC vso::client_core`; `PRIVATE Threads::Threads`, `ws2_32` (Win) | `src/client_front_panel_sim/` |
| `client_front_panel_sim` | — | `EXECUTABLE` | C++20 | `host` | `PRIVATE vso::client_front_panel_sim`, `SDL2::SDL2` / `SDL2::SDL2-static`, `SDL2::SDL2main` | `src/client_front_panel_sim/` |
| `vso_unit_tests` | — | `EXECUTABLE` | C++20 | `host` | `PRIVATE vso::server_core`, `vso::client_core`, `vso::client_drivers`, `GTest::gtest_main`, `GTest::gmock`, optional `vso::server_test_client` / `vso::client_front_panel_sim` | `tests/` |

### External `FetchContent` & System Dependencies

| Dependency | Pinned Version / Tag | Resolved By | Encapsulating Target(s) | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **Asio (Standalone)** | `asio-1-36-0` | `src/server_transport/CMakeLists.txt` | `asio_standalone` (`PRIVATE` in `vso_server_transport`) | Asynchronous TCP, serial, and timer I/O (`ASIO_STANDALONE`, `ASIO_NO_DEPRECATED`). |
| **CLI11** | `v2.7.2` | `src/server/CMakeLists.txt` | `PRIVATE` in `server` and `server_test_client` | Command-line option parsing. |
| **fmt** | `12.2.1` | `src/server/CMakeLists.txt` | `PRIVATE` in `server` and `server_test_client` | Formatted console logging and TUI output (`FMT_SYSTEM_HEADERS=ON`). |
| **vmx** | `v0.2.0` | `src/server/CMakeLists.txt` | `PUBLIC` in `vso_server_core` (`vmx::core`) | Cross-platform CoreAudio (macOS `OBJC`/`OBJCXX`) / WASAPI (Windows) audio session control. |
| **FTXUI** | `v6.1.9` | `src/server_test_client/CMakeLists.txt` | `PRIVATE` in `server_test_client` (`ftxui::component`) | Interactive terminal UI; cleanly excluded from `vso_server_test_client_core`. |
| **SDL2** | `2.32.10` *(fallback)* | `src/client_front_panel_sim/CMakeLists.txt` | `PRIVATE` in `client_front_panel_sim` | Reuses system `find_package(SDL2 QUIET)` when installed, or fetches prebuilt VC (Win) / builds static SDL2 (Unix). |
| **GoogleTest / GoogleMock** | `v1.17.0` | `tests/CMakeLists.txt` | `PRIVATE` in `vso_unit_tests` | Unit test runner and mock assertions. |
| **stm32-cmake** | `8cafff4e6fc97bbdee786129fcd79180d757014e` | `cmake/VsoFirmwareTarget.cmake` | Firmware toolchain (`stm32_gcc.cmake`) | Provides `stm32/f4`, `stm32_fetch_cmsis`, `stm32_fetch_hal`, linker script & size reporting. |
| **CMSIS & STM32CubeF4** | Managed via `stm32-cmake` | `src/client_hal/CMakeLists.txt` | `PRIVATE` in `vso_client_hal` + `vso_client_hal_startup` | Vendor register headers (`STM32F411xE`) and HAL drivers remain invisible above `vso::client_hal`. |
| **FreeRTOS-Kernel** | `V11.3.3` | `src/client_os/CMakeLists.txt` | `PRIVATE` in `vso_client_os` (`freertos_kernel`) | `GCC_ARM_CM4F` port with `FREERTOS_HEAP=4` and `freertos/config/FreeRTOSConfig.h`. |
| **Arm GNU Toolchain** | `13.2.rel1` *(fallback)* | `cmake/VsoArmToolchain.cmake` | Compiler toolchain (`arm-none-eabi-gcc`) | Auto-discovered first; downloaded only when absent locally. |
| **Ninja** | `v1.12.1` *(Win VS fallback)* | `cmake/VsoFirmwareVsBridge.cmake` | Inner firmware build generator on VS | Reuses PATH / Visual Studio bundled Ninja before fetching `ninja-win.zip`. |
