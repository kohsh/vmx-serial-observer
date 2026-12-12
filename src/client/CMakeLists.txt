# ==== Options & Cache Variables ===============================================

# VMXDECK_BOARD is declared in the root CMakeLists.txt.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/boards/${VMXDECK_BOARD}/CMakeLists.txt")
  message(FATAL_ERROR "Unsupported VMXDECK_BOARD '${VMXDECK_BOARD}' (missing src/client/boards/${VMXDECK_BOARD}/CMakeLists.txt)")
endif()

# ==== Dependencies (FetchContent / find_package) ==============================

# Active board support package (`vmxdeck::board`).
add_subdirectory("boards/${VMXDECK_BOARD}")

# ==== Sources =================================================================

set(vmxdeck_client_app_sources
  main.c
  system_context.c
  tasks/task_protocol.c
  tasks/task_input.c
  tasks/task_display.c
)

# ==== Target Definition =======================================================

add_executable(client
  ${vmxdeck_client_app_sources}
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
# (`vmxdeck::board`), and factory-selected backends (`vmxdeck::client_hal`,
# `vmxdeck::client_os`) — zero MCU vendor or RTOS headers leak in.
target_link_libraries(client
  PRIVATE
    vmxdeck::board
    vmxdeck::board_spec
    vmxdeck::wire_protocol
    vmxdeck::client_core
    vmxdeck::client_drivers
    vmxdeck::client_hal
    vmxdeck::client_os
    vmxdeck::client_hal_startup
)

# ==== Compile Features & Options ==============================================

target_compile_features(client PRIVATE c_std_11)
vmxdeck_enable_strict_c_warnings_on_sources(${vmxdeck_client_app_sources})
vmxdeck_enable_fatal_link_warnings(client)

# ==== Tests / Install / Custom Commands =======================================

if(COMMAND stm32_print_size_of_target)
  stm32_print_size_of_target(client)
endif()
