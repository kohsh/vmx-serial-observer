# Portable Client HAL abstraction (`vmxdeck::client_hal_if`, header-only C11, host
# and firmware) plus the concrete backend `vmxdeck::client_hal`: a minimal stub on
# host builds so driver libraries link everywhere, or the VMXDECK_HAL_BACKEND
# implementation (with `vmxdeck::client_hal_startup`) on firmware builds.

# ==== Options & Cache Variables ===============================================

if(VMXDECK_TARGET STREQUAL "firmware")
  set(VMXDECK_HAL_BACKEND "stm32f4" CACHE STRING "Firmware HAL backend implementation (e.g. stm32f4)")
  if(NOT VMXDECK_HAL_BACKEND STREQUAL "stm32f4")
    message(FATAL_ERROR "Unsupported VMXDECK_HAL_BACKEND '${VMXDECK_HAL_BACKEND}'. Supported: stm32f4")
  endif()

  if(NOT DEFINED VMXDECK_STM32_HAL_CONF_DIR OR NOT EXISTS "${VMXDECK_STM32_HAL_CONF_DIR}")
    set(VMXDECK_STM32_HAL_CONF_DIR "${CMAKE_CURRENT_SOURCE_DIR}/stm32f4/config"
        CACHE PATH "Directory containing stm32f4xx_hal_conf.h" FORCE)
  endif()
endif()

# ==== Dependencies (FetchContent / find_package) ==============================

if(VMXDECK_TARGET STREQUAL "firmware")
  include(FetchContent)

  stm32_fetch_cmsis(F4)
  stm32_fetch_hal(F4)

  find_package(CMSIS COMPONENTS STM32F411CE REQUIRED)
  find_package(HAL COMPONENTS STM32F4 REQUIRED)
endif()

# ==== Sources =================================================================

if(VMXDECK_TARGET STREQUAL "host")
  set(vmxdeck_client_hal_sources
    host/host_hal_stub.c
  )
else()
  # Project-owned STM32F4 backend sources (the only ones given strict warnings;
  # upstream STM32CubeF4 sources compiled via HAL:: targets stay unflagged).
  set(vmxdeck_hal_stm32f4_sources
    stm32f4/stm32_gpio.c
    stm32f4/stm32_pwm.c
    stm32f4/stm32_quad_timer.c
    stm32f4/stm32_spi.c
    stm32f4/stm32_system.c
    stm32f4/stm32_timebase.c
    stm32f4/stm32_uart.c
    stm32f4/stm32_usb_pcd.c
  )
  set(vmxdeck_client_hal_sources
    ${vmxdeck_hal_stm32f4_sources}
    include/vmxdeck/client_hal/gpio.h
    include/vmxdeck/client_hal/pwm.h
    include/vmxdeck/client_hal/quad_timer.h
    include/vmxdeck/client_hal/spi.h
    include/vmxdeck/client_hal/system.h
    include/vmxdeck/client_hal/timebase.h
    include/vmxdeck/client_hal/uart.h
    include/vmxdeck/client_hal/usb_pcd.h
  )
endif()

# ==== Target Definition =======================================================

add_library(vmxdeck_client_hal_if INTERFACE)
add_library(vmxdeck::client_hal_if ALIAS vmxdeck_client_hal_if)

add_library(vmxdeck_client_hal STATIC ${vmxdeck_client_hal_sources})
add_library(vmxdeck::client_hal ALIAS vmxdeck_client_hal)

if(VMXDECK_TARGET STREQUAL "firmware")
  # Platform startup / linker-script interface target linked by firmware
  # executables.
  add_library(vmxdeck_client_hal_startup INTERFACE)
  add_library(vmxdeck::client_hal_startup ALIAS vmxdeck_client_hal_startup)
endif()

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_client_hal_if
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(VMXDECK_TARGET STREQUAL "firmware")
  target_include_directories(vmxdeck_client_hal
    PRIVATE
      ${VMXDECK_STM32_HAL_CONF_DIR}
  )
endif()

# ==== Link Libraries ==========================================================

if(VMXDECK_TARGET STREQUAL "host")
  target_link_libraries(vmxdeck_client_hal PUBLIC vmxdeck::client_hal_if)
else()
  # STM32CubeF4 HAL & CMSIS headers remain strictly PRIVATE — never leaked to
  # drivers or app code.
  target_link_libraries(vmxdeck_client_hal
    PUBLIC
      vmxdeck::client_hal_if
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

  target_link_libraries(vmxdeck_client_hal_startup
    INTERFACE
      CMSIS::STM32::F411CE
      STM32::NoSys
  )
endif()

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_client_hal PUBLIC c_std_11)

if(VMXDECK_TARGET STREQUAL "host")
  vmxdeck_enable_strict_c_warnings(vmxdeck_client_hal)
else()
  vmxdeck_enable_strict_c_warnings_on_sources(${vmxdeck_hal_stm32f4_sources})
endif()
