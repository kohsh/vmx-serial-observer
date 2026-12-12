cmake_minimum_required(VERSION 3.21)

# ==== Options & Cache Variables ===============================================

set(VSO_TARGET "host" CACHE STRING "Build target toolchain (host, firmware or web)")
set_property(CACHE VSO_TARGET PROPERTY STRINGS "host" "firmware" "web")

if(NOT VSO_TARGET MATCHES "^(host|firmware|web)$")
  message(FATAL_ERROR "VSO_TARGET must be 'host', 'firmware' or 'web' (got '${VSO_TARGET}').")
endif()

# Board package (src/client/boards/<VSO_BOARD>). Host builds read only its
# toolchain-agnostic display spec (`vso::board_spec`).
set(VSO_BOARD "stm32f411ce_blackpill" CACHE STRING "Board package (src/client/boards/<VSO_BOARD>)")

if(VSO_TARGET STREQUAL "firmware")
  set(VSO_HAL_BACKEND "stm32f4"               CACHE STRING "Firmware HAL backend implementation (stm32f4)")
  set(VSO_OS_BACKEND  "freertos"              CACHE STRING "Firmware OS backend implementation (freertos)")
elseif(VSO_TARGET STREQUAL "web")
  option(VSO_BUILD_TESTS       "Build the WebAssembly unit tests (run under Node)" ON)
else()
  option(VSO_BUILD_SERVER_TEST_CLIENT "Build host server_test_client application" ON)
  option(VSO_BUILD_CLIENT_FRONT_PANEL_SIM "Build SDL2 virtual front-panel GUI for Renode emulation" ON)
  option(VSO_BUILD_TESTS       "Build host unit and integration tests" ON)
  option(VSO_BUILD_APP_SDK     "Build the app SDK the native apps link: libvso_app_core and its headers (macOS), VsoBridge.dll (Windows)" OFF)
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
elseif(VSO_TARGET STREQUAL "web")
  include("${CMAKE_CURRENT_LIST_DIR}/cmake/VsoWebTarget.cmake")
  vso_configure_web_toolchain()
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
  # Objective-C++ sources (the macOS mixer backend) take the C++ flags, so
  # the sanitizer presets instrument them too.
  set(CMAKE_OBJCXX_FLAGS_INIT "${CMAKE_CXX_FLAGS}")
  enable_language(OBJC OBJCXX)
endif()

# Visual Studio builds a project's files one at a time unless told otherwise
# (Ninja already runs one compiler per file). /MP compiles them in parallel.
if(MSVC AND CMAKE_GENERATOR MATCHES "Visual Studio")
  string(APPEND CMAKE_C_FLAGS " /MP")
  string(APPEND CMAKE_CXX_FLAGS " /MP")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/cmake/VsoWarnings.cmake")

# ==== Subdirectories ==========================================================

add_subdirectory(src)

# The desktop apps: CMake builds the C++ they link, then drives their own
# toolchains (SwiftPM, dotnet). Their tests (Swift, C#) run under CTest.
if(VSO_TARGET STREQUAL "host" AND VSO_BUILD_APP_SDK)
  enable_testing()
  if(APPLE)
    add_subdirectory(apps/macos)
  elseif(WIN32)
    # The C++/CLI bridge needs the Visual Studio generator (Ninja cannot
    # build /clr:netcore assemblies).
    if(NOT CMAKE_GENERATOR MATCHES "Visual Studio")
      message(FATAL_ERROR "VSO_BUILD_APP_SDK on Windows needs a Visual Studio generator")
    endif()
    add_subdirectory(apps/windows)
  endif()
endif()

if(VSO_TARGET STREQUAL "host" AND VSO_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
if(VSO_TARGET STREQUAL "web" AND VSO_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests/wasm)
endif()
