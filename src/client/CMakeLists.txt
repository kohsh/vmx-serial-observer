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

add_executable(client
  main.c
  stm32f4xx_hal_msp.c
  stm32f4xx_hal_timebase_tim.c
  stm32f4xx_it.c
  syscalls.c
  sysmem.c
  drivers/backlight.c
  drivers/backlight.h
  drivers/encoder.c
  drivers/encoder.h
  drivers/serial_uart.c
  drivers/serial_uart.h
  drivers/serial_usb.c
  drivers/serial_usb.h
  drivers/st7789.c
  drivers/st7789.h
  include/board_pinout.h
  include/stm32_hal_conf/stm32f4xx_hal_conf.h
  include/freertos/FreeRTOSConfig.h
)

target_link_libraries(client
  vso::wire_protocol
  vso::client_core
  freertos_kernel
  HAL::STM32::F4::CORTEX
  HAL::STM32::F4::DMA
  HAL::STM32::F4::EXTI
  HAL::STM32::F4::FLASH
  HAL::STM32::F4::GPIO
  HAL::STM32::F4::LL_USB
  HAL::STM32::F4::PCD
  HAL::STM32::F4::PCDEx
  HAL::STM32::F4::PWR
  HAL::STM32::F4::RCC
  HAL::STM32::F4::SPI
  HAL::STM32::F4::TIM
  HAL::STM32::F4::TIMEx
  HAL::STM32::F4::UART
  CMSIS::STM32::F411CE
  STM32::NoSys
)

target_include_directories(client
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    include
    include/stm32_hal_conf
    include/freertos
)

stm32_print_size_of_target(client)
