# WeAct STM32F411CEU6 Black Pill Board Support Package (BSP).
#
# Built as an OBJECT library so weak Cortex-M interrupt vector overrides
# (`board_irqs.c`) and newlib runtime stubs (`syscalls.c`, `sysmem.c`) are
# always linked into `client.elf`.

# ==== Sources =================================================================

# Project-owned sources built with strict warnings; the newlib stubs are not.
set(vmxdeck_board_strict_sources
  board_config.c
  board_irqs.c
)

# ==== Target Definition =======================================================

add_library(vmxdeck_board OBJECT
  ${vmxdeck_board_strict_sources}
  syscalls.c
  sysmem.c
)
add_library(vmxdeck::board ALIAS vmxdeck_board)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_board
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../..
)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_board
  PRIVATE
    vmxdeck::client_hal
    vmxdeck::client_drivers
)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_board PRIVATE c_std_11)
vmxdeck_enable_strict_c_warnings_on_sources(${vmxdeck_board_strict_sources})
