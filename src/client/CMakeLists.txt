include(FetchContent)

stm32_fetch_cmsis(F4)
stm32_fetch_hal(F4)

find_package(CMSIS COMPONENTS STM32F411CE REQUIRED)
find_package(HAL COMPONENTS STM32F4 REQUIRED)

# --- FreeRTOS Kernel (Cortex-M4F, heap_4) -------------------------------------
add_library(freertos_config INTERFACE)
target_include_directories(freertos_config
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include/freertos
)
target_link_libraries(freertos_config
  INTERFACE
    STM32::F4
)

set(FREERTOS_PORT "GCC_ARM_CM4F" CACHE STRING "FreeRTOS port for STM32F411CE" FORCE)
set(FREERTOS_HEAP "4" CACHE STRING "FreeRTOS heap allocator implementation" FORCE)

FetchContent_Declare(
  freertos_kernel
  GIT_REPOSITORY https://github.com/FreeRTOS/FreeRTOS-Kernel.git
  GIT_TAG        V11.3.3
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(freertos_kernel)
# ------------------------------------------------------------------------------

# Encapsulated STM32 HAL (PRIVATE STM32CubeF4 headers) and FreeRTOS OS (PRIVATE FreeRTOS headers)
add_subdirectory(hal)
add_subdirectory(os)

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
  include/stm32_hal_conf/stm32f4xx_hal_conf.h
  include/freertos/FreeRTOSConfig.h
)

set_source_files_properties(${vso_client_app_sources}
  PROPERTIES
    COMPILE_OPTIONS "-Wall;-Wextra;-Wpedantic;-Werror;-Wshadow;-Wmissing-prototypes;-Wstrict-prototypes"
)

# Application links ONLY against opaque interfaces (`vso::stm32_hal`, `vso::freertos_os`) —
# neither STM32CubeF4 HAL headers nor FreeRTOS headers are visible on client's include path!
target_link_libraries(client
  PRIVATE
    vso::wire_protocol
    vso::client_core
    vso::client_drivers
    vso::stm32_hal
    vso::freertos_os
    CMSIS::STM32::F411CE
    STM32::NoSys
)

target_include_directories(client
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    include
)

target_compile_features(client PRIVATE c_std_11)

stm32_print_size_of_target(client)
