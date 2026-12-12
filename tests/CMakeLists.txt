# ==== Dependencies (FetchContent / find_package) ==============================

include(FetchContent)
include(GoogleTest)

set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK ON CACHE BOOL "" FORCE)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG        v1.17.0
)
vmxdeck_make_third_party_available(googletest)

# ==== Sources =================================================================

set(vmxdeck_unit_test_sources
  unit/CobsTest.cpp
  unit/Crc16Test.cpp
  unit/FrameTest.cpp
  unit/CodecTest.cpp
  unit/TcpListenerTest.cpp
  unit/TransportTest.cpp
  unit/EndpointRecorder.h
  unit/FakeVmx.h
  unit/MockWireClient.h
  unit/HostConfigTest.cpp
  unit/LocalMixerObserverTest.cpp
  unit/MixerHostTest.cpp
  unit/MockVolumeMixerTest.cpp
  unit/ServerSessionTest.cpp
  unit/SerialPortWatcherTest.cpp
  unit/ServerWireGoldenTest.cpp
  unit/VmxBridgeSharingTest.cpp
  unit/ServerOptionsTest.cpp
  unit/AppCoreTest.cpp
  unit/ClientCoreTest.cpp
  unit/ClientUiGoldenTest.cpp
  unit/ClientUiTest.cpp
  unit/ClientDriversTest.cpp
  unit/WebAssetsTest.cpp
  unit/WebClientTest.cpp
  unit/WebListenerTest.cpp
  support/PseudoTerminal.h
  support/TestSocket.h
  support/WebSocketTestClient.cpp
  support/WebSocketTestClient.h
)

# Platform-specific test helpers: tests stay #ifdef-free and query the helper
# (e.g. PseudoTerminal::isSupported()) to decide at runtime whether to skip.
if (APPLE)
  list(APPEND vmxdeck_unit_test_sources support/PseudoTerminal_macos.cpp)
else()
  list(APPEND vmxdeck_unit_test_sources support/PseudoTerminal_unsupported.cpp)
endif()

if (WIN32)
  list(APPEND vmxdeck_unit_test_sources support/TestSocket_windows.cpp)
else()
  list(APPEND vmxdeck_unit_test_sources support/TestSocket_posix.cpp)
endif()

if (VMXDECK_BUILD_SERVER_TEST_CLIENT)
  list(APPEND vmxdeck_unit_test_sources
    unit/ClientHostTest.cpp
  unit/ClientModelTest.cpp
    unit/TestClientOptionsTest.cpp
  )
endif()

if (VMXDECK_BUILD_CLIENT_FRONT_PANEL_SIM)
  list(APPEND vmxdeck_unit_test_sources unit/ClientFrontPanelSimTest.cpp)
endif()

# ==== Target Definition =======================================================

add_executable(vmxdeck_unit_tests
  ${vmxdeck_unit_test_sources}
)

# ==== Include Directories =====================================================

# The app libraries keep their headers private next to their sources (see
# docs/coding_style.md, "Public vs private headers"); tests reach them through
# these explicit paths. Order matters: both directories contain a LocalTime.h.
if (VMXDECK_BUILD_SERVER_TEST_CLIENT)
  target_include_directories(vmxdeck_unit_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/src/server_test_client
  )
endif()

target_include_directories(vmxdeck_unit_tests
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
  PRIVATE ${PROJECT_SOURCE_DIR}/src/server
)

# ==== Link Libraries ==========================================================

# Most dependent first: then CMake puts each static library on the link line
# once (Apple's linker warns about repeats).
set(vmxdeck_unit_test_libraries
  vmxdeck::app_core
  vmxdeck::local_mixer
  vmxdeck_server_app
  vmxdeck::host_service
  vmxdeck::server_core
  vmxdeck::mixer_host
  vmxdeck::mixer_mock
  vmxdeck::web_client
  vmxdeck::client_core
  vmxdeck::web_assets
  vmxdeck::web_service
  vmxdeck::client_drivers
)
if (VMXDECK_BUILD_SERVER_TEST_CLIENT)
  list(APPEND vmxdeck_unit_test_libraries
    vmxdeck_server_test_client_app
    vmxdeck::server_test_client
  )
endif()
list(APPEND vmxdeck_unit_test_libraries
  vmxdeck::server_transport
  vmxdeck::wire_protocol
  asio_standalone
)
if (VMXDECK_BUILD_CLIENT_FRONT_PANEL_SIM)
  list(APPEND vmxdeck_unit_test_libraries vmxdeck::client_front_panel_sim)
endif()

target_link_libraries(vmxdeck_unit_tests
  PRIVATE ${vmxdeck_unit_test_libraries}
  PRIVATE GTest::gtest_main
  PRIVATE GTest::gmock
)

if (WIN32)
  target_link_libraries(vmxdeck_unit_tests PRIVATE ws2_32)
endif()

# ==== Compile Features & Options ==============================================

# BASIC: GoogleTest TEST() bodies are free functions without prior
# declarations.
target_compile_features(vmxdeck_unit_tests PRIVATE cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_unit_tests BASIC)

# ==== Tests / Install / Custom Commands =======================================

gtest_discover_tests(vmxdeck_unit_tests
  PROPERTIES
    LABELS "unit"
    TIMEOUT 30
)

# Two-process integration tests (server + server_test_client over TCP / PTY).
if (VMXDECK_BUILD_SERVER_TEST_CLIENT)
  find_package(Python3 COMPONENTS Interpreter)
  if (Python3_FOUND)
    add_test(
      NAME Integration.TwoProcessTcpLifecycle
      COMMAND ${Python3_EXECUTABLE}
              ${CMAKE_CURRENT_SOURCE_DIR}/integration/test_tcp_lifecycle.py
              $<TARGET_FILE:server>
              $<TARGET_FILE:server_test_client>
    )
    set_tests_properties(Integration.TwoProcessTcpLifecycle PROPERTIES
      LABELS "integration"
      TIMEOUT 60
      RUN_SERIAL TRUE
    )

    if (APPLE)
      add_test(
        NAME Integration.TwoProcessSerialPty
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/integration/test_serial_pty.py
                $<TARGET_FILE:server>
                $<TARGET_FILE:server_test_client>
      )
      set_tests_properties(Integration.TwoProcessSerialPty PROPERTIES
        LABELS "integration"
        TIMEOUT 60
        RUN_SERIAL TRUE
      )
    endif()
  endif()
endif()

# The web mixer page against a real `server --web` (Node 22+ plays the
# browsers). Skipped (77) when the server was built without the web
# client's .wasm, i.e. the `web` preset was not built first.
find_program(VMXDECK_NODE_EXECUTABLE node)
if (VMXDECK_NODE_EXECUTABLE)
  add_test(
    NAME Integration.WebMixer
    COMMAND ${VMXDECK_NODE_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/integration/test_web_mixer.mjs
            $<TARGET_FILE:server>
  )
  set_tests_properties(Integration.WebMixer PROPERTIES
    LABELS "integration"
    TIMEOUT 60
    RUN_SERIAL TRUE
    SKIP_RETURN_CODE 77
  )
endif()
