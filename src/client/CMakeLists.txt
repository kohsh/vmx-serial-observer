set(vso_client_app_sources
  main.c
  system_context.c
  board_irqs.c
  tasks/task_protocol.c
  tasks/task_input.c
  tasks/task_display.c
)

add_executable(client
  ${vso_client_app_sources}
  system_context.h
  tasks/task_protocol.h
  tasks/task_input.h
  tasks/task_display.h
  syscalls.c
  sysmem.c
  include/board_pinout.h
)

set_source_files_properties(${vso_client_app_sources}
  PROPERTIES
    COMPILE_OPTIONS "-Wall;-Wextra;-Wpedantic;-Werror;-Wshadow;-Wmissing-prototypes;-Wstrict-prototypes"
)

# Application links ONLY against portable interfaces and factory-selected backends (`vso::hal`, `vso::os`) —
# zero MCU vendor headers and zero RTOS kernel headers are visible on client's include path.
target_link_libraries(client
  PRIVATE
    vso::wire_protocol
    vso::client_core
    vso::client_drivers
    vso::hal
    vso::os
    vso::hal_startup
)

target_include_directories(client
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    include
)

target_compile_features(client PRIVATE c_std_11)

if(COMMAND stm32_print_size_of_target)
  stm32_print_size_of_target(client)
endif()
