cmake_minimum_required(VERSION 3.21)

# ==== Options & Cache Variables ===============================================

set(VSO_TARGET "host" CACHE STRING "Build target toolchain (host or firmware)")
set_property(CACHE VSO_TARGET PROPERTY STRINGS "host" "firmware")

if(NOT VSO_TARGET STREQUAL "host" AND NOT VSO_TARGET STREQUAL "firmware")
  message(FATAL_ERROR "VSO_TARGET must be either 'host' or 'firmware' (got '${VSO_TARGET}').")
endif()

# Board package (src/client/boards/<VSO_BOARD>). Host builds read only its
# toolchain-agnostic display spec (`vso::board_spec`).
set(VSO_BOARD "stm32f411ce_blackpill" CACHE STRING "Board package (src/client/boards/<VSO_BOARD>)")

if(VSO_TARGET STREQUAL "firmware")
  set(VSO_HAL_BACKEND "stm32f4"               CACHE STRING "Firmware HAL backend implementation (stm32f4)")
  set(VSO_OS_BACKEND  "freertos"              CACHE STRING "Firmware OS backend implementation (freertos)")
else()
  option(VSO_BUILD_SERVER_TEST_CLIENT "Build host server_test_client application" ON)
  option(VSO_BUILD_CLIENT_FRONT_PANEL_SIM "Build SDL2 virtual front-panel GUI for Renode emulation" ON)
  option(VSO_BUILD_TESTS       "Build host unit and integration tests" ON)
  option(VSO_BUILD_APP_SDK     "Build the app SDK (libvso_app_core and its headers) that the macOS app links" OFF)
endif()

# ==== Toolchain (must precede project()) ======================================

# Firmware builds fetch stm32-cmake and set the toolchain file before the
# project is declared. Visual Studio generators hand off to an inner Ninja
# build instead (see cmake/VsoFirmwareVsBridge.cmake).
if(VSO_TARGET STREQUAL "firmware")
  if(CMAKE_GENERATOR MATCHES "Visual Studio")
    include("${CMAKE_CURRENT_LIST_DIR}/cmake/VsoFirmwareVsBridge.cmake")
    vso_configure_firmware_vs_bridge()
    return()
  endif()

  include("${CMAKE_CURRENT_LIST_DIR}/cmake/VsoFirmwareTarget.cmake")
  vso_configure_firmware_toolchain()
else()
  set(_vso_languages C CXX)
endif()

# ==== Project =================================================================

project(
  vmx-serial-observer
  VERSION 0.0.1
  LANGUAGES ${_vso_languages}
)

if(VSO_TARGET STREQUAL "firmware")
  vso_configure_firmware_target_abi()
elseif(APPLE)
  enable_language(OBJC OBJCXX)
endif()

include("${CMAKE_CURRENT_LIST_DIR}/cmake/VsoWarnings.cmake")

# ==== Subdirectories ==========================================================

add_subdirectory(src)

if(VSO_TARGET STREQUAL "host" AND VSO_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
