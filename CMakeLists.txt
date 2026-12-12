cmake_minimum_required(VERSION 3.21)

# ==== Options & Cache Variables ===============================================

set(VMXDECK_TARGET "host" CACHE STRING "Build target toolchain (host, firmware or web)")
set_property(CACHE VMXDECK_TARGET PROPERTY STRINGS "host" "firmware" "web")

if(NOT VMXDECK_TARGET MATCHES "^(host|firmware|web)$")
  message(FATAL_ERROR "VMXDECK_TARGET must be 'host', 'firmware' or 'web' (got '${VMXDECK_TARGET}').")
endif()

# Board package (src/client/boards/<VMXDECK_BOARD>). Host builds read only its
# toolchain-agnostic display spec (`vmxdeck::board_spec`).
set(VMXDECK_BOARD "stm32f411ce_blackpill" CACHE STRING "Board package (src/client/boards/<VMXDECK_BOARD>)")

if(VMXDECK_TARGET STREQUAL "firmware")
  set(VMXDECK_HAL_BACKEND "stm32f4"               CACHE STRING "Firmware HAL backend implementation (stm32f4)")
  set(VMXDECK_OS_BACKEND  "freertos"              CACHE STRING "Firmware OS backend implementation (freertos)")
elseif(VMXDECK_TARGET STREQUAL "web")
  option(VMXDECK_BUILD_TESTS       "Build the WebAssembly unit tests (run under Node)" ON)
else()
  option(VMXDECK_BUILD_SERVER_TEST_CLIENT "Build host server_test_client application" ON)
  option(VMXDECK_BUILD_CLIENT_FRONT_PANEL_SIM "Build SDL2 virtual front-panel GUI for Renode emulation" ON)
  option(VMXDECK_BUILD_TESTS       "Build host unit and integration tests" ON)
  option(VMXDECK_BUILD_APP_SDK     "Build the app SDK the native apps link: libvmxdeck_app_core and its headers (macOS), VmxDeckBridge.dll (Windows)" OFF)
endif()

# ==== Toolchain (must precede project()) ======================================

# Firmware builds fetch stm32-cmake and set the toolchain file before the
# project is declared. Visual Studio generators hand off to an inner Ninja
# build instead (see cmake/VmxDeckFirmwareVsBridge.cmake).
if(VMXDECK_TARGET STREQUAL "firmware")
  if(CMAKE_GENERATOR MATCHES "Visual Studio")
    include("${CMAKE_CURRENT_LIST_DIR}/cmake/VmxDeckFirmwareVsBridge.cmake")
    vmxdeck_configure_firmware_vs_bridge()
    return()
  endif()

  include("${CMAKE_CURRENT_LIST_DIR}/cmake/VmxDeckFirmwareTarget.cmake")
  vmxdeck_configure_firmware_toolchain()
elseif(VMXDECK_TARGET STREQUAL "web")
  include("${CMAKE_CURRENT_LIST_DIR}/cmake/VmxDeckWebTarget.cmake")
  vmxdeck_configure_web_toolchain()
else()
  set(_vmxdeck_languages C CXX)
endif()

# ==== Project =================================================================

project(
  vmx-deck
  VERSION 0.0.1
  LANGUAGES ${_vmxdeck_languages}
)

if(VMXDECK_TARGET STREQUAL "firmware")
  vmxdeck_configure_firmware_target_abi()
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

include("${CMAKE_CURRENT_LIST_DIR}/cmake/VmxDeckWarnings.cmake")

# ==== Subdirectories ==========================================================

add_subdirectory(src)

# The desktop apps: CMake builds the C++ they link, then drives their own
# toolchains (SwiftPM, dotnet). Their tests (Swift, C#) run under CTest.
if(VMXDECK_TARGET STREQUAL "host" AND VMXDECK_BUILD_APP_SDK)
  enable_testing()
  if(APPLE)
    add_subdirectory(apps/macos)
  elseif(WIN32)
    # The C++/CLI bridge needs the Visual Studio generator (Ninja cannot
    # build /clr:netcore assemblies).
    if(NOT CMAKE_GENERATOR MATCHES "Visual Studio")
      message(FATAL_ERROR "VMXDECK_BUILD_APP_SDK on Windows needs a Visual Studio generator")
    endif()
    add_subdirectory(apps/windows)
  endif()
endif()

if(VMXDECK_TARGET STREQUAL "host" AND VMXDECK_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
if(VMXDECK_TARGET STREQUAL "web" AND VMXDECK_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests/wasm)
endif()
