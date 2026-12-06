cmake_minimum_required(VERSION 3.21)

set(VSO_TARGET "host" CACHE STRING "Build target toolchain (host or firmware)")
set_property(CACHE VSO_TARGET PROPERTY STRINGS "host" "firmware")

if(NOT VSO_TARGET STREQUAL "host" AND NOT VSO_TARGET STREQUAL "firmware")
  message(FATAL_ERROR "VSO_TARGET must be either 'host' or 'firmware' (got '${VSO_TARGET}').")
endif()

#
# If building firmware, fetch stm32-cmake and set the toolchain file
# before declaring the project.
#
if(VSO_TARGET STREQUAL "firmware")
  set(VSO_HAL_BACKEND "stm32f4" CACHE STRING "Firmware HAL backend implementation (stm32f4)")
  set(VSO_OS_BACKEND  "freertos" CACHE STRING "Firmware OS backend implementation (freertos)")

  if(CMAKE_GENERATOR MATCHES "Visual Studio")
    include("${CMAKE_CURRENT_LIST_DIR}/cmake/VsoFirmwareVsBridge.cmake")
    vso_configure_firmware_vs_bridge()
    return()
  endif()

  include("${CMAKE_CURRENT_LIST_DIR}/cmake/VsoArmToolchain.cmake")
  vso_resolve_arm_toolchain()

  include(FetchContent)
  FetchContent_Declare(
    stm32-cmake
    GIT_REPOSITORY https://github.com/ObKo/stm32-cmake/
    GIT_TAG        8cafff4e6fc97bbdee786129fcd79180d757014e
    GIT_PROGRESS   TRUE
  )
  FetchContent_MakeAvailable(stm32-cmake)

  set(CMAKE_TOOLCHAIN_FILE ${stm32-cmake_SOURCE_DIR}/cmake/stm32_gcc.cmake)
  set(_vso_languages C ASM)
else()
  set(_vso_languages C CXX)
endif()

project(
  vmx-serial-observer
  VERSION 0.0.1
  LANGUAGES ${_vso_languages}
)

if(VSO_TARGET STREQUAL "host")
  if(APPLE)
    enable_language(OBJC OBJCXX)
  endif()
  option(VSO_BUILD_SERVER_TEST_CLIENT "Build host server_test_client application" ON)
  option(VSO_BUILD_CLIENT_FRONT_PANEL_SIM "Build SDL2 virtual front-panel GUI for Renode emulation" ON)
  option(VSO_BUILD_TESTS       "Build host unit and integration tests" ON)
endif()

add_subdirectory(src)

if(VSO_TARGET STREQUAL "host" AND VSO_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
