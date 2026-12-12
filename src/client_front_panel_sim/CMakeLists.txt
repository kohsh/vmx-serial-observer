# Targets:
# - vmxdeck_client_front_panel_sim_core (`vmxdeck::client_front_panel_sim`): SDL2-free
#   core library, always built on host so protocol, knob logic, and the
#   loopback Renode bridge client are unit-tested on every OS/sanitizer preset.
# - client_front_panel_sim: interactive SDL2 desktop application wrapping it.

# ==== Dependencies (FetchContent / find_package) ==============================

find_package(Threads REQUIRED)

# SDL2 for the interactive desktop application (the core library needs none).
# Reuse an existing system SDL2 installation when available; otherwise fetch
# SDL2 automatically via CMake FetchContent so client_front_panel_sim always
# builds on Linux, macOS, and Windows without manual dependency installation.
find_package(SDL2 QUIET)

if(NOT SDL2_FOUND)
  include(FetchContent)

  set(_vmxdeck_sdl2_version "2.32.10")
  set(_vmxdeck_fc_ts_args "")
  if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.24")
    set(_vmxdeck_fc_ts_args DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  endif()

  if(WIN32)
    message(STATUS "SDL2 not found locally; fetching prebuilt SDL2 ${_vmxdeck_sdl2_version} (VC) via FetchContent.")
    FetchContent_Declare(
      sdl2_prebuilt
      URL "https://github.com/libsdl-org/SDL/releases/download/release-${_vmxdeck_sdl2_version}/SDL2-devel-${_vmxdeck_sdl2_version}-VC.zip"
      ${_vmxdeck_fc_ts_args}
    )
    vmxdeck_make_third_party_available(sdl2_prebuilt)

    find_package(SDL2 REQUIRED CONFIG
      PATHS
        "${sdl2_prebuilt_SOURCE_DIR}/cmake"
        "${sdl2_prebuilt_SOURCE_DIR}"
      NO_DEFAULT_PATH
    )
  else()
    message(STATUS "SDL2 not found locally; fetching and building static SDL2 ${_vmxdeck_sdl2_version} via FetchContent.")
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
    set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
    set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
    set(SDL_HAPTIC OFF CACHE BOOL "" FORCE)
    set(SDL_JOYSTICK OFF CACHE BOOL "" FORCE)
    set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
    set(SDL_DISKAUDIO OFF CACHE BOOL "" FORCE)
    set(SDL_DUMMYAUDIO OFF CACHE BOOL "" FORCE)
    set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
    set(SDL_VIRTUAL_JOYSTICK OFF CACHE BOOL "" FORCE)
    set(SDL_VULKAN OFF CACHE BOOL "" FORCE)
    set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
    set(SDL_DIRECTX OFF CACHE BOOL "" FORCE)
    # Its ccache block asks for CMake < 3.10, a deprecation warning (an error
    # with our presets).
    set(SDL_CCACHE OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(
      sdl2
      URL "https://github.com/libsdl-org/SDL/releases/download/release-${_vmxdeck_sdl2_version}/SDL2-${_vmxdeck_sdl2_version}.tar.gz"
      ${_vmxdeck_fc_ts_args}
    )
    vmxdeck_make_third_party_available(sdl2)
    vmxdeck_silence_third_party_warnings(SDL2-static SDL2main)

    if(TARGET SDL2-static)
      get_target_property(_vmxdeck_sdl2_inc SDL2-static INTERFACE_INCLUDE_DIRECTORIES)
      if(_vmxdeck_sdl2_inc)
        set_target_properties(SDL2-static PROPERTIES
          INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_vmxdeck_sdl2_inc}"
        )
      endif()
    endif()
  endif()
endif()

if(TARGET SDL2::SDL2)
  set(_vmxdeck_sdl2_target SDL2::SDL2)
elseif(TARGET SDL2::SDL2-static)
  set(_vmxdeck_sdl2_target SDL2::SDL2-static)
else()
  message(FATAL_ERROR "SDL2 target (SDL2::SDL2 or SDL2::SDL2-static) not available.")
endif()

# ==== Sources =================================================================

set(vmxdeck_client_front_panel_sim_core_sources
  PanelProtocol.cpp
  PanelLayout.cpp
  KnobController.cpp
  RenodeBridgeClient.cpp
  include/vmxdeck/client_front_panel_sim/PanelProtocol.h
  include/vmxdeck/client_front_panel_sim/KnobController.h
  include/vmxdeck/client_front_panel_sim/PanelLayout.h
  include/vmxdeck/client_front_panel_sim/RenodeBridgeClient.h
  BridgeSocket.h
)

# Platform socket operations for RenodeBridgeClient (no #ifdefs in shared code).
if(WIN32)
  list(APPEND vmxdeck_client_front_panel_sim_core_sources BridgeSocket_windows.cpp)
else()
  list(APPEND vmxdeck_client_front_panel_sim_core_sources BridgeSocket_posix.cpp)
endif()

# ==== Target Definition =======================================================

add_library(vmxdeck_client_front_panel_sim_core STATIC
  ${vmxdeck_client_front_panel_sim_core_sources}
)
add_library(vmxdeck::client_front_panel_sim ALIAS vmxdeck_client_front_panel_sim_core)

add_executable(client_front_panel_sim
  main.cpp
)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_client_front_panel_sim_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_client_front_panel_sim_core
  PUBLIC
    vmxdeck::board_spec
  PRIVATE
    Threads::Threads
)

if(WIN32)
  target_link_libraries(vmxdeck_client_front_panel_sim_core PRIVATE ws2_32)
endif()

target_link_libraries(client_front_panel_sim
  PRIVATE
    vmxdeck::client_front_panel_sim
    ${_vmxdeck_sdl2_target}
)

if(TARGET SDL2::SDL2main)
  target_link_libraries(client_front_panel_sim PRIVATE SDL2::SDL2main)
endif()

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_client_front_panel_sim_core PUBLIC cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_client_front_panel_sim_core)

# BASIC: SDL's main() redefinition is a free function without a prior
# declaration.
target_compile_features(client_front_panel_sim PRIVATE cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(client_front_panel_sim BASIC)

# ==== Tests / Install / Custom Commands =======================================

if(WIN32)
  add_custom_command(TARGET client_front_panel_sim POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E
      $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:client_front_panel_sim>>,copy_if_different,true>
      $<TARGET_RUNTIME_DLLS:client_front_panel_sim>
      $<TARGET_FILE_DIR:client_front_panel_sim>
    COMMAND_EXPAND_LISTS
    COMMENT "Copying runtime DLLs (SDL2.dll) next to client_front_panel_sim"
  )
endif()
