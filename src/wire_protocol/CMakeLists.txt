# ==== Sources =================================================================

set(vso_wire_protocol_sources
  cobs.c
  crc16.c
  frame.c
  codec.c
  include/vso/wire_protocol/vmx_serial_if.h
  include/vso/wire_protocol/cobs.h
  include/vso/wire_protocol/crc16.h
  include/vso/wire_protocol/frame.h
  include/vso/wire_protocol/codec.h
  include/vso/wire_protocol/usb_identity.h
)

# ==== Target Definition =======================================================

add_library(vso_wire_protocol STATIC ${vso_wire_protocol_sources})
add_library(vso::wire_protocol ALIAS vso_wire_protocol)

# ==== Include Directories =====================================================

target_include_directories(vso_wire_protocol
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_wire_protocol PUBLIC c_std_11)
vso_enable_strict_c_warnings(vso_wire_protocol)
