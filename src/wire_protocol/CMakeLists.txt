# ==== Sources =================================================================

set(vmxdeck_wire_protocol_sources
  cobs.c
  crc16.c
  frame.c
  codec.c
  include/vmxdeck/wire_protocol/vmx_serial_if.h
  include/vmxdeck/wire_protocol/cobs.h
  include/vmxdeck/wire_protocol/crc16.h
  include/vmxdeck/wire_protocol/frame.h
  include/vmxdeck/wire_protocol/codec.h
  include/vmxdeck/wire_protocol/usb_identity.h
)

# ==== Target Definition =======================================================

add_library(vmxdeck_wire_protocol STATIC ${vmxdeck_wire_protocol_sources})
add_library(vmxdeck::wire_protocol ALIAS vmxdeck_wire_protocol)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_wire_protocol
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_wire_protocol PUBLIC c_std_11)
vmxdeck_enable_strict_c_warnings(vmxdeck_wire_protocol)
