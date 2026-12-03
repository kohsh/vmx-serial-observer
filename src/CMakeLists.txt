# Toolchain-agnostic C11 protocol library (compiled for both host and firmware)
add_subdirectory(protocol)

if(VSO_TARGET STREQUAL "host")
  add_subdirectory(transport)
  add_subdirectory(server)
elseif(VSO_TARGET STREQUAL "firmware")
  add_subdirectory(client)
endif()
