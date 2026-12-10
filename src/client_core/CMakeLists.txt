# ==== Sources =================================================================

set(vso_client_core_sources
  client_state.c
  client_proto.c
  client_app.c
  font5x7.c
  gfx.c
  client_ui.c
  include/vso/client_core/client_state.h
  include/vso/client_core/client_proto.h
  include/vso/client_core/client_app.h
  include/vso/client_core/gfx.h
  include/vso/client_core/client_ui.h
)

# ==== Target Definition =======================================================

add_library(vso_client_core STATIC ${vso_client_core_sources})
add_library(vso::client_core ALIAS vso_client_core)

# ==== Include Directories =====================================================

target_include_directories(vso_client_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_client_core
  PUBLIC
    vso::wire_protocol
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_client_core PUBLIC c_std_11)
vso_enable_strict_c_warnings(vso_client_core)
