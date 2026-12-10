# `vso::board_spec`: header-only display geometry of the active board package.
#
# Toolchain-agnostic INTERFACE library, registered for both host and firmware
# builds. It exposes `<vso/board/spec.h>` from
# `src/client/boards/<VSO_BOARD>/include/` and nothing else: no HAL, OS or
# driver headers, so host targets such as `client_front_panel_sim` can size
# themselves from the board without depending on firmware code.

# ==== Options & Cache Variables ===============================================

set(_vso_board_spec_include_dir
  "${CMAKE_CURRENT_SOURCE_DIR}/../client/boards/${VSO_BOARD}/include"
)

if(NOT EXISTS "${_vso_board_spec_include_dir}/vso/board/spec.h")
  message(FATAL_ERROR
    "Unsupported VSO_BOARD '${VSO_BOARD}' "
    "(missing src/client/boards/${VSO_BOARD}/include/vso/board/spec.h)")
endif()

# ==== Target Definition =======================================================

add_library(vso_board_spec INTERFACE)
add_library(vso::board_spec ALIAS vso_board_spec)

# ==== Include Directories =====================================================

target_include_directories(vso_board_spec
  INTERFACE
    ${_vso_board_spec_include_dir}
)
