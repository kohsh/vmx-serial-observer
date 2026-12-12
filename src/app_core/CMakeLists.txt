# Targets:
# - vmxdeck_app_core (`vmxdeck::app_core`): AppCore, the one binding-friendly object
#   the native host apps (macOS Swift, Windows C++/CLI) bind to. It owns the
#   shared MixerHost, the app UI's LocalMixerObserver and the ClientHost.
# - vmxdeck_app_core_sdk (macOS, VMXDECK_BUILD_APP_SDK): libvmxdeck_app_core.dylib, the
#   same sources as one dylib so CMake resolves every dependency (vmx's
#   frameworks included), plus one merged tree of the headers AppCore.h
#   reaches, in ${CMAKE_BINARY_DIR}/app_sdk. The Swift package in
#   apps/macos links it.

# ==== Dependencies (FetchContent / find_package) ==============================

# All dependencies are first-party targets.

# ==== Sources =================================================================

set(vmxdeck_app_core_sources
  AppCore.cpp
  include/vmxdeck/app_core/AppCore.h
  include/vmxdeck/app_core/AppSettings.h
)

set(vmxdeck_app_core_sdk_dir "${CMAKE_BINARY_DIR}/app_sdk")

# ==== Target Definition =======================================================

add_library(vmxdeck_app_core STATIC ${vmxdeck_app_core_sources})
add_library(vmxdeck::app_core ALIAS vmxdeck_app_core)

if (APPLE AND VMXDECK_BUILD_APP_SDK)
  add_library(vmxdeck_app_core_sdk SHARED AppCore.cpp)
  set_target_properties(vmxdeck_app_core_sdk PROPERTIES
    OUTPUT_NAME              vmxdeck_app_core
    LIBRARY_OUTPUT_DIRECTORY "${vmxdeck_app_core_sdk_dir}/lib"
    INSTALL_NAME_DIR         "@rpath"
    BUILD_WITH_INSTALL_NAME_DIR ON
  )
endif()

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_app_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_app_core
  PUBLIC vmxdeck::local_mixer
  PUBLIC vmxdeck::host_service
  PRIVATE vmxdeck::mixer_mock
  PRIVATE vmxdeck::web_assets
)

if (TARGET vmxdeck_app_core_sdk)
  # The same sources and links as vmxdeck_app_core, built as one dylib.
  target_include_directories(vmxdeck_app_core_sdk
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
  target_link_libraries(vmxdeck_app_core_sdk
    PUBLIC vmxdeck::local_mixer
    PUBLIC vmxdeck::host_service
    PRIVATE vmxdeck::mixer_mock
    PRIVATE vmxdeck::web_assets
  )
endif()

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_app_core PUBLIC cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_app_core)

if (TARGET vmxdeck_app_core_sdk)
  target_compile_features(vmxdeck_app_core_sdk PUBLIC cxx_std_20)
  vmxdeck_enable_strict_cxx_warnings(vmxdeck_app_core_sdk)
endif()

# ==== Tests / Install / Custom Commands =======================================

if (TARGET vmxdeck_app_core_sdk)
  # Merge every public include directory AppCore.h reaches into one tree,
  # headers only, for Swift's C++ interop.
  add_custom_command(TARGET vmxdeck_app_core_sdk POST_BUILD
    COMMAND ${CMAKE_COMMAND}
      "-DINCLUDE_DIRS=$<JOIN:$<TARGET_PROPERTY:vmxdeck_app_core_sdk,INTERFACE_INCLUDE_DIRECTORIES>,|>"
      "-DDEST=${vmxdeck_app_core_sdk_dir}/include"
      -P "${PROJECT_SOURCE_DIR}/tools/cmake/copy_headers.cmake"
    COMMENT "Collecting the app SDK headers"
    VERBATIM
  )
endif()
