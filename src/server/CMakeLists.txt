include(FetchContent)

# --- Fetch vmx ----------------------------------------------------------------
FetchContent_Declare(
  vmx
  GIT_REPOSITORY https://github.com/kohsh/vmx.git
  GIT_TAG        v0.2.0
)
FetchContent_MakeAvailable(vmx)
# ------------------------------------------------------------------------------

add_library(vso_server_core STATIC
  VmxBridge.cpp
  VmxBridgeDeviceObserver.cpp
  VmxBridgeDeviceObserver.h
  VmxBridgeMixerObserver.cpp
  VmxBridgeMixerObserver.h
  VmxBridgeSessionObserver.cpp
  VmxBridgeSessionObserver.h
  ServerSession.cpp
  include/vso/server/VmxBridge.h
  include/vso/server/ServerSession.h
)

add_library(vso::server_core ALIAS vso_server_core)

target_include_directories(vso_server_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(vso_server_core
  PUBLIC vmx::core
  PUBLIC vso::wire_protocol
  PUBLIC vso::server_transport
)

target_compile_features(vso_server_core
  PUBLIC cxx_std_20
)

if (MSVC)
  target_compile_options(vso_server_core
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(vso_server_core
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
  )
endif()

# Internal building blocks of the `server` executable (options, logging,
# shutdown signals, transport factory, mock mixer). A separate static library so
# vso_unit_tests can exercise them; its headers stay private next to the sources.
add_library(vso_server_app STATIC
  Logging.cpp
  Logging.h
  LocalTime.h
  MockAudioDevice.cpp
  MockAudioDevice.h
  MockAudioSession.cpp
  MockAudioSession.h
  MockVolumeMixer.cpp
  MockVolumeMixer.h
  ServerOptions.cpp
  ServerOptions.h
  ShutdownSignal.h
  TransportFactory.cpp
  TransportFactory.h
)

if (WIN32)
  target_sources(vso_server_app PRIVATE
    LocalTime_windows.cpp
    ShutdownSignal_windows.cpp
  )
else()
  target_sources(vso_server_app PRIVATE
    LocalTime_posix.cpp
    ShutdownSignal_posix.cpp
  )
endif()

target_link_libraries(vso_server_app
  PUBLIC vso::server_core
  PRIVATE CLI11::CLI11
  PRIVATE fmt::fmt
)

target_compile_features(vso_server_app
  PUBLIC cxx_std_20
)

if (MSVC)
  target_compile_options(vso_server_app
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(vso_server_app
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
  )
endif()

add_executable(server
  main.cpp
)

target_link_libraries(server
  PRIVATE vso_server_app
  PRIVATE fmt::fmt
)

target_compile_features(server
  PRIVATE cxx_std_20
)

if (MSVC)
  target_compile_options(server
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(server
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
  )
endif()

if (APPLE)
  target_link_options(server PRIVATE
    "LINKER:-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_SOURCE_DIR}/Info.plist"
  )
  set_property(TARGET server APPEND PROPERTY
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist"
  )
  add_custom_command(TARGET server POST_BUILD
    COMMAND codesign --force --sign - $<TARGET_FILE:server>
    COMMENT "Ad-hoc signing server to bind embedded Info.plist"
  )
endif()
