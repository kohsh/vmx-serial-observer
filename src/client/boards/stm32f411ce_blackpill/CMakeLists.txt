# WeAct STM32F411CEU6 Black Pill Board Support Package (BSP).
#
# Built as an OBJECT library so weak Cortex-M interrupt vector overrides (`board_irqs.c`)
# and newlib runtime stubs (`syscalls.c`, `sysmem.c`) are always linked into `client.elf`.

set(vso_board_strict_sources
  board_config.c
  board_irqs.c
)

add_library(vso_board OBJECT
  ${vso_board_strict_sources}
  board_pinout.h
  syscalls.c
  sysmem.c
)
add_library(vso::board ALIAS vso_board)

set_source_files_properties(${vso_board_strict_sources}
  PROPERTIES
    COMPILE_OPTIONS "-Wall;-Wextra;-Wpedantic;-Werror;-Wshadow;-Wmissing-prototypes;-Wstrict-prototypes"
)

target_include_directories(vso_board
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../..
)

target_link_libraries(vso_board
  PUBLIC
    vso::client_hal_if
    vso::client_os_if
    vso::client_drivers
    vso::client_core
)

target_compile_features(vso_board PRIVATE c_std_11)
