# Targets:
# - vso_wasm_tests: the unit tests of the portable C libraries
#   (wire_protocol, client_core's UI), compiled to WebAssembly with
#   Emscripten and run under Node, to show the code behaves the same in the
#   browser as on the host and the firmware.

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
FetchContent_MakeAvailable(googletest)

# ==== Sources =================================================================

# The same sources as vso_unit_tests: only the suites with no host-only
# dependencies.
set(vso_wasm_test_sources
  ../unit/CobsTest.cpp
  ../unit/Crc16Test.cpp
  ../unit/FrameTest.cpp
  ../unit/CodecTest.cpp
  ../unit/ClientUiTest.cpp
  ../unit/ClientUiGoldenTest.cpp
)

# ==== Target Definition =======================================================

add_executable(vso_wasm_tests ${vso_wasm_test_sources})

# ==== Link Libraries ==========================================================

target_link_libraries(vso_wasm_tests
  PRIVATE vso::wire_protocol
  PRIVATE vso::client_core
  PRIVATE GTest::gtest_main
)

# The UI golden test keeps a 320x240 framebuffer (150 KB) on the stack, which
# fits a host thread's stack but not Emscripten's 64 KB default.
target_link_options(vso_wasm_tests PRIVATE
  "-sSTACK_SIZE=1048576"
  "-sALLOW_MEMORY_GROWTH=1"
  "-sEXIT_RUNTIME=1"
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_wasm_tests PRIVATE cxx_std_20)
vso_enable_strict_cxx_warnings(vso_wasm_tests BASIC)

# ==== Tests / Install / Custom Commands =======================================

# Emscripten's toolchain sets CMAKE_CROSSCOMPILING_EMULATOR to Node, so this
# runs `node vso_wasm_tests.js`.
add_test(NAME wasm_unit_tests COMMAND vso_wasm_tests)
set_tests_properties(wasm_unit_tests PROPERTIES LABELS "unit;wasm" TIMEOUT 120)
