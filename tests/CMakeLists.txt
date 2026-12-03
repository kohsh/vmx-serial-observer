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

add_executable(vso_unit_tests
  unit/CobsTest.cpp
  unit/Crc16Test.cpp
  unit/FrameTest.cpp
  unit/CodecTest.cpp
  unit/TransportTest.cpp
  unit/FakeVmx.h
  unit/ServerSessionTest.cpp
)

target_link_libraries(vso_unit_tests
  PRIVATE vso::server_core
  PRIVATE GTest::gtest_main
  PRIVATE GTest::gmock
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
    TIMEOUT 15
)
