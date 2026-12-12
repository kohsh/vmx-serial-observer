# Targets:
# - vmxdeck_web_client (`vmxdeck::web_client`): the browser mixer's protocol engine,
#   `vmxdeck::client_core` behind a small C API. Built for the host (unit tests
#   against the real ServerSession) and for the web.
# - vmxdeck_web_client_wasm (web only): vmxdeck_web_client.wasm, a standalone
#   WebAssembly module (no Emscripten JavaScript runtime) exporting that API
#   and its memory, for the page's own small loader.

# ==== Sources =================================================================

set(vmxdeck_web_client_sources
  web_client.c
  include/vmxdeck/web_client/web_client.h
)

# The C API the page calls, kept in step with web_client.h.
set(vmxdeck_web_client_exports
  vmxDeckWebClientCreate vmxDeckWebClientDestroy
  vmxDeckWebClientLinkUp vmxDeckWebClientLinkDown
  vmxDeckWebClientRxBuffer vmxDeckWebClientRxCapacity vmxDeckWebClientFeed vmxDeckWebClientTick
  vmxDeckWebClientTxData vmxDeckWebClientTxSize vmxDeckWebClientTxClear
  vmxDeckWebClientRevision vmxDeckWebClientLinkState vmxDeckWebClientEpoch
  vmxDeckWebClientDeviceCount vmxDeckWebClientDeviceHandle vmxDeckWebClientDeviceName
  vmxDeckWebClientDeviceVolume vmxDeckWebClientDevicePeak vmxDeckWebClientDeviceMuted
  vmxDeckWebClientDeviceIsDefault
  vmxDeckWebClientSessionCount vmxDeckWebClientSessionHandle vmxDeckWebClientSessionDevice
  vmxDeckWebClientSessionName vmxDeckWebClientSessionVolume vmxDeckWebClientSessionPeak
  vmxDeckWebClientSessionMuted vmxDeckWebClientSessionControllable
  vmxDeckWebClientSessionIsSystemSounds
  vmxDeckWebClientSetVolume vmxDeckWebClientSetMute vmxDeckWebClientSetPeakPeriod
)

# ==== Target Definition =======================================================

add_library(vmxdeck_web_client STATIC ${vmxdeck_web_client_sources})
add_library(vmxdeck::web_client ALIAS vmxdeck_web_client)

if (VMXDECK_TARGET STREQUAL "web")
  add_executable(vmxdeck_web_client_wasm web_client.c)
  set_target_properties(vmxdeck_web_client_wasm PROPERTIES
    OUTPUT_NAME vmxdeck_web_client
    SUFFIX      ".wasm"
  )
endif()

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_web_client
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if (TARGET vmxdeck_web_client_wasm)
  target_include_directories(vmxdeck_web_client_wasm
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
endif()

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_web_client
  PUBLIC vmxdeck::client_core
)

if (TARGET vmxdeck_web_client_wasm)
  target_link_libraries(vmxdeck_web_client_wasm PRIVATE vmxdeck::client_core)
  list(TRANSFORM vmxdeck_web_client_exports PREPEND "_" OUTPUT_VARIABLE _exports)
  list(JOIN _exports "," _exports)
  target_link_options(vmxdeck_web_client_wasm PRIVATE
    "--no-entry"
    "-sSTANDALONE_WASM=1"
    "-sEXPORTED_FUNCTIONS=${_exports}"
    "-sALLOW_MEMORY_GROWTH=0"
    "-sINITIAL_MEMORY=1048576"
    "-sSTACK_SIZE=65536"
  )
endif()

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_web_client PUBLIC c_std_11)
vmxdeck_enable_strict_c_warnings(vmxdeck_web_client)

if (TARGET vmxdeck_web_client_wasm)
  target_compile_features(vmxdeck_web_client_wasm PRIVATE c_std_11)
  vmxdeck_enable_strict_c_warnings(vmxdeck_web_client_wasm)
endif()
