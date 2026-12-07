# Portable Client HAL Abstraction Interface (header-only C11; available on both host and firmware)
add_library(vso_client_hal_if INTERFACE)
add_library(vso::client_hal_if ALIAS vso_client_hal_if)

target_include_directories(vso_client_hal_if
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Concrete Client HAL backend (`vso::client_hal` + `vso::client_hal_startup`) selected by VSO_HAL_BACKEND
# on firmware builds, or minimal host stub library on host builds so driver libraries link cleanly everywhere.
if(VSO_TARGET STREQUAL "host")
  add_library(vso_client_hal STATIC
    host/host_hal_stub.c
  )
  add_library(vso::client_hal ALIAS vso_client_hal)
  target_link_libraries(vso_client_hal PUBLIC vso::client_hal_if)
  target_compile_features(vso_client_hal PUBLIC c_std_11)
  if(MSVC)
    target_compile_options(vso_client_hal PRIVATE /W4 /WX)
  else()
    target_compile_options(vso_client_hal PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow -Wmissing-prototypes -Wstrict-prototypes)
  endif()
elseif(VSO_TARGET STREQUAL "firmware")
  set(VSO_HAL_BACKEND "stm32f4" CACHE STRING "Firmware HAL backend implementation (e.g. stm32f4)")

  if(VSO_HAL_BACKEND STREQUAL "stm32f4")
    include(FetchContent)

    stm32_fetch_cmsis(F4)
    stm32_fetch_hal(F4)

    find_package(CMSIS COMPONENTS STM32F411CE REQUIRED)
    find_package(HAL COMPONENTS STM32F4 REQUIRED)

    if(NOT DEFINED VSO_STM32_HAL_CONF_DIR OR NOT EXISTS "${VSO_STM32_HAL_CONF_DIR}")
      set(VSO_STM32_HAL_CONF_DIR "${CMAKE_CURRENT_SOURCE_DIR}/stm32f4/config"
          CACHE PATH "Directory containing stm32f4xx_hal_conf.h" FORCE)
    endif()

    set(vso_hal_stm32f4_sources
      stm32f4/stm32_gpio.c
      stm32f4/stm32_pwm.c
      stm32f4/stm32_quad_timer.c
      stm32f4/stm32_spi.c
      stm32f4/stm32_system.c
      stm32f4/stm32_timebase.c
      stm32f4/stm32_uart.c
      stm32f4/stm32_usb_pcd.c
    )

    add_library(vso_client_hal STATIC
      ${vso_hal_stm32f4_sources}
      include/vso/client_hal/gpio.h
      include/vso/client_hal/pwm.h
      include/vso/client_hal/quad_timer.h
      include/vso/client_hal/spi.h
      include/vso/client_hal/system.h
      include/vso/client_hal/timebase.h
      include/vso/client_hal/uart.h
      include/vso/client_hal/usb_pcd.h
    )
    add_library(vso::client_hal ALIAS vso_client_hal)

    # Apply strict warnings only to project-owned HAL backend sources (not upstream STM32CubeF4).
    set_source_files_properties(${vso_hal_stm32f4_sources}
      PROPERTIES
        COMPILE_OPTIONS "-Wall;-Wextra;-Wpedantic;-Werror;-Wshadow;-Wmissing-prototypes;-Wstrict-prototypes"
    )

    target_include_directories(vso_client_hal
      PRIVATE
        ${VSO_STM32_HAL_CONF_DIR}
    )

    # STM32CubeF4 HAL & CMSIS headers remain strictly PRIVATE — never leaked to drivers or app code.
    target_link_libraries(vso_client_hal
      PUBLIC
        vso::client_hal_if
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

    target_compile_features(vso_client_hal PUBLIC c_std_11)

    # Platform startup / linker-script interface target linked by firmware executables.
    add_library(vso_client_hal_startup INTERFACE)
    add_library(vso::client_hal_startup ALIAS vso_client_hal_startup)
    target_link_libraries(vso_client_hal_startup
      INTERFACE
        CMSIS::STM32::F411CE
        STM32::NoSys
    )
  else()
    message(FATAL_ERROR "Unsupported VSO_HAL_BACKEND '${VSO_HAL_BACKEND}'. Supported: stm32f4")
  endif()
endif()
