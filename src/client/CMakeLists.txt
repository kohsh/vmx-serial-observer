set(VSO_BOARD "stm32f411ce_blackpill" CACHE STRING "Target firmware board package under src/client/boards/")

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/boards/${VSO_BOARD}/CMakeLists.txt")
  message(FATAL_ERROR "Unsupported VSO_BOARD '${VSO_BOARD}' (missing src/client/boards/${VSO_BOARD}/CMakeLists.txt)")
endif()
add_subdirectory("boards/${VSO_BOARD}")

set(vso_client_app_sources
  main.c
  system_context.c
  tasks/task_protocol.c
  tasks/task_input.c
  tasks/task_display.c
)

add_executable(client
  ${vso_client_app_sources}
  board.h
  system_context.h
  tasks/task_protocol.h
  tasks/task_input.h
  tasks/task_display.h
)

set_source_files_properties(${vso_client_app_sources}
  PROPERTIES
    COMPILE_OPTIONS "-Wall;-Wextra;-Wpedantic;-Werror;-Wshadow;-Wmissing-prototypes;-Wstrict-prototypes"
)

# Application links ONLY against portable interfaces, the active board package (`vso::board`),
# and factory-selected backends (`vso::client_hal`, `vso::client_os`) — zero MCU vendor or RTOS headers leak in.
target_link_libraries(client
  PRIVATE
    vso::board
    vso::wire_protocol
    vso::client_core
    vso::client_drivers
    vso::client_hal
    vso::client_os
    vso::client_hal_startup
)

target_include_directories(client
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_features(client PRIVATE c_std_11)

if(COMMAND stm32_print_size_of_target)
  stm32_print_size_of_target(client)
endif()
