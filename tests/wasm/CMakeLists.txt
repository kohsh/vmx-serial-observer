# Targets:
# Tests:
# - vmxdeck_wasm_tests: the unit tests of the portable C libraries
#   (wire_protocol, client_core's UI), compiled to WebAssembly with
#   Emscripten and run under Node, to show the code behaves the same in the
#   browser as on the host and the firmware.
# - wasm_web_client_smoke: vmxdeck_web_client.wasm through the page's loader.

# ==== Dependencies (FetchContent / find_package) ==============================

include(FetchContent)

set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(gtest_disable_pthreads ON CACHE BOOL "" FORCE)
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG        v1.17.0
)
vmxdeck_make_third_party_available(googletest)

# ==== Sources =================================================================

# The same sources as vmxdeck_unit_tests: only the suites with no host-only
# dependencies.
set(vmxdeck_wasm_test_sources
  ../unit/CobsTest.cpp
  ../unit/Crc16Test.cpp
  ../unit/FrameTest.cpp
  ../unit/CodecTest.cpp
  ../unit/ClientUiTest.cpp
  ../unit/ClientUiGoldenTest.cpp
)

# ==== Target Definition =======================================================

add_executable(vmxdeck_wasm_tests ${vmxdeck_wasm_test_sources})

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_wasm_tests
  PRIVATE vmxdeck::wire_protocol
  PRIVATE vmxdeck::client_core
  PRIVATE GTest::gtest_main
)

# The UI golden test keeps a 320x240 framebuffer (150 KB) on the stack, which
# fits a host thread's stack but not Emscripten's 64 KB default.
target_link_options(vmxdeck_wasm_tests PRIVATE
  "-sSTACK_SIZE=1048576"
  "-sALLOW_MEMORY_GROWTH=1"
  "-sEXIT_RUNTIME=1"
)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_wasm_tests PRIVATE cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_wasm_tests BASIC)

# ==== Tests / Install / Custom Commands =======================================

# Emscripten's toolchain sets CMAKE_CROSSCOMPILING_EMULATOR to Node, so this
# runs `node vmxdeck_wasm_tests.js`.
add_test(NAME wasm_unit_tests COMMAND vmxdeck_wasm_tests)
set_tests_properties(wasm_unit_tests PROPERTIES LABELS "unit;wasm" TIMEOUT 120)

# The browser module, loaded by the page's own loader under Node.
add_test(
  NAME wasm_web_client_smoke
  COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR}
    ${CMAKE_CURRENT_SOURCE_DIR}/web_client_smoke.mjs
    $<TARGET_FILE:vmxdeck_web_client_wasm>
)
set_tests_properties(wasm_web_client_smoke PROPERTIES LABELS "unit;wasm" TIMEOUT 60)
