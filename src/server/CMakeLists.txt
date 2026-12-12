# Targets:
# - vso_server_core (`vso::server_core`): VmxBridge + ServerSession.
# - vso_server_app: internal building blocks of the `server` executable
#   (options, logging, shutdown signals, transport factory), a
#   separate static library so vso_unit_tests can exercise them; its headers
#   stay private next to the sources.
# - server: the host daemon executable.

# ==== Dependencies (FetchContent / find_package) ==============================

# vmx is fetched with the shared host dependencies (cmake/VsoHostDeps.cmake).

# ==== Sources =================================================================

set(vso_server_core_sources
  VmxBridge.cpp
  VmxBridgeDeviceObserver.cpp
  VmxBridgeDeviceObserver.h
  VmxBridgeMixerObserver.cpp
  VmxBridgeMixerObserver.h
  VmxBridgeOwnerLink.cpp
  VmxBridgeOwnerLink.h
  VmxBridgeSessionObserver.cpp
  VmxBridgeSessionObserver.h
  ServerSession.cpp
  include/vso/server/VmxBridge.h
  include/vso/server/ServerSession.h
  include/vso/server/ServerSessionStats.h
)

set(vso_server_app_sources
  HostConfig.cpp
  HostConfig.h
  Logging.cpp
  Logging.h
  LocalTime.h
  PortListing.cpp
  PortListing.h
  ServerOptions.cpp
  ServerOptions.h
  ShutdownSignal.h
)

if (WIN32)
  list(APPEND vso_server_app_sources
    LocalTime_windows.cpp
    ShutdownSignal_windows.cpp
  )
else()
  list(APPEND vso_server_app_sources
    LocalTime_posix.cpp
    ShutdownSignal_posix.cpp
  )
endif()

# ==== Target Definition =======================================================

add_library(vso_server_core STATIC ${vso_server_core_sources})
add_library(vso::server_core ALIAS vso_server_core)

add_library(vso_server_app STATIC ${vso_server_app_sources})

add_executable(server
  main.cpp
)

# ==== Include Directories =====================================================

target_include_directories(vso_server_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_server_core
  PUBLIC vmx::core
  PUBLIC vso::mixer_host
  PUBLIC vso::wire_protocol
  PUBLIC vso::server_transport
)

target_link_libraries(vso_server_app
  PUBLIC vso::server_core
  PUBLIC vso::host_service
  PUBLIC vso::web_assets
  PUBLIC vso::mixer_mock
  PRIVATE CLI11::CLI11
  PRIVATE fmt::fmt
)

target_link_libraries(server
  PRIVATE vso_server_app
  PRIVATE fmt::fmt
)

if (APPLE)
  # Embed Info.plist (NSAudioCaptureUsageDescription) into the executable.
  target_link_options(server PRIVATE
    "LINKER:-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_SOURCE_DIR}/Info.plist"
  )
  set_property(TARGET server APPEND PROPERTY
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist"
  )
endif()

# ==== Compile Features & Options ==============================================

target_compile_features(vso_server_core PUBLIC cxx_std_20)
vso_enable_strict_cxx_warnings(vso_server_core)

target_compile_features(vso_server_app PUBLIC cxx_std_20)
vso_enable_strict_cxx_warnings(vso_server_app)

target_compile_features(server PRIVATE cxx_std_20)
vso_enable_strict_cxx_warnings(server)

# ==== Tests / Install / Custom Commands =======================================

if (APPLE)
  add_custom_command(TARGET server POST_BUILD
    COMMAND codesign --force --sign - $<TARGET_FILE:server>
    COMMENT "Ad-hoc signing server to bind embedded Info.plist"
  )
endif()
