include(FetchContent)
include(GoogleTest)

# --- Fetch GoogleTest ---------------------------------------------------------
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK ON CACHE BOOL "" FORCE)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG        v1.17.0
)
FetchContent_MakeAvailable(googletest)
# ------------------------------------------------------------------------------

set(vso_unit_test_sources
  unit/CobsTest.cpp
  unit/Crc16Test.cpp
  unit/FrameTest.cpp
  unit/CodecTest.cpp
  unit/TransportTest.cpp
  unit/FakeVmx.h
  unit/ServerSessionTest.cpp
  unit/ServerOptionsTest.cpp
  unit/ClientCoreTest.cpp
  unit/ClientUiTest.cpp
  unit/ClientDriversTest.cpp
  support/PseudoTerminal.h
  support/TestSocket.h
)

# Platform-specific test helpers: tests stay #ifdef-free and query the helper
# (e.g. PseudoTerminal::isSupported()) to decide at runtime whether to skip.
if (APPLE)
  list(APPEND vso_unit_test_sources support/PseudoTerminal_macos.cpp)
else()
  list(APPEND vso_unit_test_sources support/PseudoTerminal_unsupported.cpp)
endif()

if (WIN32)
  list(APPEND vso_unit_test_sources support/TestSocket_windows.cpp)
else()
  list(APPEND vso_unit_test_sources support/TestSocket_posix.cpp)
endif()

if (VSO_BUILD_SERVER_TEST_CLIENT)
  list(APPEND vso_unit_test_sources
    unit/ClientModelTest.cpp
    unit/TestClientOptionsTest.cpp
  )
endif()

if (VSO_BUILD_CLIENT_FRONT_PANEL_SIM)
  list(APPEND vso_unit_test_sources unit/ClientFrontPanelSimTest.cpp)
endif()

add_executable(vso_unit_tests
  ${vso_unit_test_sources}
)

target_link_libraries(vso_unit_tests
  PRIVATE vso::server_core
  PRIVATE vso_server_app
  PRIVATE vso::server_transport
  PRIVATE vso::wire_protocol
  PRIVATE vso::client_core
  PRIVATE vso::client_drivers
  PRIVATE GTest::gtest_main
  PRIVATE GTest::gmock
)

if (VSO_BUILD_SERVER_TEST_CLIENT)
  target_link_libraries(vso_unit_tests
    PRIVATE vso::server_test_client
    PRIVATE vso_server_test_client_app
  )
  # Private headers of vso_server_test_client_app (see the src/server note).
  target_include_directories(vso_unit_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/src/server_test_client
  )
endif()

if (VSO_BUILD_CLIENT_FRONT_PANEL_SIM)
  target_link_libraries(vso_unit_tests PRIVATE vso::client_front_panel_sim)
endif()

if (WIN32)
  target_link_libraries(vso_unit_tests PRIVATE ws2_32)
endif()

target_include_directories(vso_unit_tests
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

# vso_server_app keeps its headers private next to its sources (see
# docs/coding_style.md, "Public vs private headers"); tests reach them here.
target_include_directories(vso_unit_tests
  PRIVATE ${PROJECT_SOURCE_DIR}/src/server
)

target_compile_features(vso_unit_tests
  PRIVATE cxx_std_20
)

if (MSVC)
  target_compile_options(vso_unit_tests PRIVATE /W4 /WX)
else()
  target_compile_options(vso_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow)
endif()

gtest_discover_tests(vso_unit_tests
  PROPERTIES
    LABELS "unit"
    TIMEOUT 30
)

# --- Two-Process Integration Tests --------------------------------------------
if (VSO_BUILD_SERVER_TEST_CLIENT)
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
