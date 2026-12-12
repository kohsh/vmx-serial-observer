# ==== Sources =================================================================

set(vmxdeck_client_core_sources
  client_state.c
  client_proto.c
  client_app.c
  font5x7.c
  gfx.c
  client_ui.c
  include/vmxdeck/client_core/client_state.h
  include/vmxdeck/client_core/client_proto.h
  include/vmxdeck/client_core/client_app.h
  include/vmxdeck/client_core/gfx.h
  include/vmxdeck/client_core/client_ui.h
)

# ==== Target Definition =======================================================

add_library(vmxdeck_client_core STATIC ${vmxdeck_client_core_sources})
add_library(vmxdeck::client_core ALIAS vmxdeck_client_core)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_client_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_client_core
  PUBLIC
    vmxdeck::wire_protocol
)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_client_core PUBLIC c_std_11)
vmxdeck_enable_strict_c_warnings(vmxdeck_client_core)
