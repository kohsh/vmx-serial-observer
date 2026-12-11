# Targets:
# - vso_web_client (`vso::web_client`): the browser mixer's protocol engine,
#   `vso::client_core` behind a small C API. Built for the host (unit tests
#   against the real ServerSession) and for the web.
# - vso_web_client_wasm (web only): vso_web_client.wasm, a standalone
#   WebAssembly module (no Emscripten JavaScript runtime) exporting that API
#   and its memory, for the page's own small loader.

# ==== Sources =================================================================

set(vso_web_client_sources
  web_client.c
  include/vso/web_client/web_client.h
)

# The C API the page calls, kept in step with web_client.h.
set(vso_web_client_exports
  vsoWebClientCreate vsoWebClientDestroy
  vsoWebClientLinkUp vsoWebClientLinkDown
  vsoWebClientRxBuffer vsoWebClientRxCapacity vsoWebClientFeed vsoWebClientTick
  vsoWebClientTxData vsoWebClientTxSize vsoWebClientTxClear
  vsoWebClientRevision vsoWebClientLinkState vsoWebClientEpoch
  vsoWebClientDeviceCount vsoWebClientDeviceHandle vsoWebClientDeviceName
  vsoWebClientDeviceVolume vsoWebClientDevicePeak vsoWebClientDeviceMuted
  vsoWebClientDeviceIsDefault
  vsoWebClientSessionCount vsoWebClientSessionHandle vsoWebClientSessionDevice
  vsoWebClientSessionName vsoWebClientSessionVolume vsoWebClientSessionPeak
  vsoWebClientSessionMuted vsoWebClientSessionControllable
  vsoWebClientSessionIsSystemSounds
  vsoWebClientSetVolume vsoWebClientSetMute vsoWebClientSetPeakPeriod
)

# ==== Target Definition =======================================================

add_library(vso_web_client STATIC ${vso_web_client_sources})
add_library(vso::web_client ALIAS vso_web_client)

if (VSO_TARGET STREQUAL "web")
  add_executable(vso_web_client_wasm web_client.c)
  set_target_properties(vso_web_client_wasm PROPERTIES
    OUTPUT_NAME vso_web_client
    SUFFIX      ".wasm"
  )
endif()

# ==== Include Directories =====================================================

target_include_directories(vso_web_client
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if (TARGET vso_web_client_wasm)
  target_include_directories(vso_web_client_wasm
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
endif()

# ==== Link Libraries ==========================================================

target_link_libraries(vso_web_client
  PUBLIC vso::client_core
)

if (TARGET vso_web_client_wasm)
  target_link_libraries(vso_web_client_wasm PRIVATE vso::client_core)
  list(TRANSFORM vso_web_client_exports PREPEND "_" OUTPUT_VARIABLE _exports)
  list(JOIN _exports "," _exports)
  target_link_options(vso_web_client_wasm PRIVATE
    "--no-entry"
    "-sSTANDALONE_WASM=1"
    "-sEXPORTED_FUNCTIONS=${_exports}"
    "-sALLOW_MEMORY_GROWTH=0"
    "-sINITIAL_MEMORY=1048576"
    "-sSTACK_SIZE=65536"
  )
endif()

# ==== Compile Features & Options ==============================================

target_compile_features(vso_web_client PUBLIC c_std_11)
vso_enable_strict_c_warnings(vso_web_client)

if (TARGET vso_web_client_wasm)
  target_compile_features(vso_web_client_wasm PRIVATE c_std_11)
  vso_enable_strict_c_warnings(vso_web_client_wasm)
endif()
