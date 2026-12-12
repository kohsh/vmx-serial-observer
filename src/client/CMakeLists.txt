# ==== Options & Cache Variables ===============================================

# VSO_BOARD is declared in the root CMakeLists.txt.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/boards/${VSO_BOARD}/CMakeLists.txt")
  message(FATAL_ERROR "Unsupported VSO_BOARD '${VSO_BOARD}' (missing src/client/boards/${VSO_BOARD}/CMakeLists.txt)")
endif()

# ==== Dependencies (FetchContent / find_package) ==============================

# Active board support package (`vso::board`).
add_subdirectory("boards/${VSO_BOARD}")

# ==== Sources =================================================================

set(vso_client_app_sources
  main.c
  system_context.c
  tasks/task_protocol.c
  tasks/task_input.c
  tasks/task_display.c
)

# ==== Target Definition =======================================================

add_executable(client
  ${vso_client_app_sources}
  board.h
  system_context.h
  tasks/task_protocol.h
  tasks/task_input.h
  tasks/task_display.h
)

# ==== Include Directories =====================================================

target_include_directories(client
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# ==== Link Libraries ==========================================================

# Application links ONLY against portable interfaces, the active board package
# (`vso::board`), and factory-selected backends (`vso::client_hal`,
# `vso::client_os`) — zero MCU vendor or RTOS headers leak in.
target_link_libraries(client
  PRIVATE
    vso::board
    vso::board_spec
    vso::wire_protocol
    vso::client_core
    vso::client_drivers
    vso::client_hal
    vso::client_os
    vso::client_hal_startup
)

# ==== Compile Features & Options ==============================================

target_compile_features(client PRIVATE c_std_11)
vso_enable_strict_c_warnings_on_sources(${vso_client_app_sources})
vso_enable_fatal_link_warnings(client)

# ==== Tests / Install / Custom Commands =======================================

if(COMMAND stm32_print_size_of_target)
  stm32_print_size_of_target(client)
endif()
