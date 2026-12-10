# WeAct STM32F411CEU6 Black Pill Board Support Package (BSP).
#
# Built as an OBJECT library so weak Cortex-M interrupt vector overrides
# (`board_irqs.c`) and newlib runtime stubs (`syscalls.c`, `sysmem.c`) are
# always linked into `client.elf`.

# ==== Sources =================================================================

# Project-owned sources built with strict warnings; the newlib stubs are not.
set(vso_board_strict_sources
  board_config.c
  board_irqs.c
)

# ==== Target Definition =======================================================

add_library(vso_board OBJECT
  ${vso_board_strict_sources}
  syscalls.c
  sysmem.c
)
add_library(vso::board ALIAS vso_board)

# ==== Include Directories =====================================================

target_include_directories(vso_board
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../..
)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_board
  PRIVATE
    vso::client_hal
    vso::client_drivers
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_board PRIVATE c_std_11)
vso_enable_strict_c_warnings_on_sources(${vso_board_strict_sources})
