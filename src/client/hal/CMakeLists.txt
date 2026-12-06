set(vso_stm32_hal_sources
  hal_gpio.c
  hal_pwm.c
  hal_quad_timer.c
  hal_spi.c
  hal_system.c
  hal_timebase.c
  hal_uart.c
  hal_usb_pcd.c
)

add_library(vso_stm32_hal STATIC
  ${vso_stm32_hal_sources}
  hal_gpio.h
  hal_pwm.h
  hal_quad_timer.h
  hal_spi.h
  hal_system.h
  hal_timebase.h
  hal_types.h
  hal_uart.h
  hal_usb_pcd.h
  internal/stm32_map.h
)

add_library(vso::stm32_hal ALIAS vso_stm32_hal)

# Apply strict warnings only to project-owned HAL sources (not upstream STM32CubeF4 INTERFACE_SOURCES).
set_source_files_properties(${vso_stm32_hal_sources}
  PROPERTIES
    COMPILE_OPTIONS "-Wall;-Wextra;-Wpedantic;-Werror;-Wshadow;-Wmissing-prototypes;-Wstrict-prototypes"
)

target_include_directories(vso_stm32_hal
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/internal
    ${CMAKE_CURRENT_SOURCE_DIR}/../include/stm32_hal_conf
)

# STM32CubeF4 HAL & CMSIS headers are strictly PRIVATE — never leaked to drivers or application code!
target_link_libraries(vso_stm32_hal
  PUBLIC
    vso::hal_if
  PRIVATE
    HAL::STM32::F4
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
    CMSIS::STM32::F4
    STM32::F411xE
)

target_compile_features(vso_stm32_hal PUBLIC c_std_11)
