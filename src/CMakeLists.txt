# ==== Dependencies (FetchContent / find_package) ==============================

if(VSO_TARGET STREQUAL "host")
  include("${CMAKE_CURRENT_LIST_DIR}/../cmake/VsoHostDeps.cmake")
  vso_fetch_shared_host_deps()
endif()

# ==== Subdirectories ==========================================================

# Toolchain-agnostic C11 libraries (compiled for host and firmware; the web
# target needs only the protocol and the client core)
add_subdirectory(board_spec)
add_subdirectory(wire_protocol)
add_subdirectory(client_core)
if(VSO_TARGET STREQUAL "web")
  return()
endif()
add_subdirectory(client_hal)
add_subdirectory(client_os)
add_subdirectory(client_drivers)

if(VSO_TARGET STREQUAL "host")
  add_subdirectory(server_transport)
  add_subdirectory(mixer_mock)
  add_subdirectory(mixer_host)
  add_subdirectory(local_mixer)
  add_subdirectory(server)
  add_subdirectory(host_service)
  add_subdirectory(app_core)
  if(VSO_BUILD_SERVER_TEST_CLIENT)
    add_subdirectory(server_test_client)
  endif()
  if(VSO_BUILD_CLIENT_FRONT_PANEL_SIM)
    add_subdirectory(client_front_panel_sim)
  endif()
elseif(VSO_TARGET STREQUAL "firmware")
  add_subdirectory(client)
endif()
