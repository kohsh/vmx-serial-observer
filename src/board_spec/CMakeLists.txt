# `vmxdeck::board_spec`: header-only display geometry of the active board package.
#
# Toolchain-agnostic INTERFACE library, registered for both host and firmware
# builds. It exposes `<vmxdeck/board/spec.h>` from
# `src/client/boards/<VMXDECK_BOARD>/include/` and nothing else: no HAL, OS or
# driver headers, so host targets such as `client_front_panel_sim` can size
# themselves from the board without depending on firmware code.

# ==== Options & Cache Variables ===============================================

set(_vmxdeck_board_spec_include_dir
  "${CMAKE_CURRENT_SOURCE_DIR}/../client/boards/${VMXDECK_BOARD}/include"
)

if(NOT EXISTS "${_vmxdeck_board_spec_include_dir}/vmxdeck/board/spec.h")
  message(FATAL_ERROR
    "Unsupported VMXDECK_BOARD '${VMXDECK_BOARD}' "
    "(missing src/client/boards/${VMXDECK_BOARD}/include/vmxdeck/board/spec.h)")
endif()

# ==== Target Definition =======================================================

add_library(vmxdeck_board_spec INTERFACE)
add_library(vmxdeck::board_spec ALIAS vmxdeck_board_spec)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_board_spec
  INTERFACE
    ${_vmxdeck_board_spec_include_dir}
)
