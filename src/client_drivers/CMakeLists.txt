# Portable Hardware & OS Abstraction Interfaces (header-only C11)
add_library(vso_hal_if INTERFACE)
add_library(vso::hal_if ALIAS vso_hal_if)

target_include_directories(vso_hal_if
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(VSO_TARGET STREQUAL "firmware")
  include(stm32/f4)
endif()

function(vso_configure_driver_target target_name)
  target_include_directories(${target_name}
    PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
  target_compile_features(${target_name} PUBLIC c_std_11)
  if(VSO_TARGET STREQUAL "firmware")
    target_link_libraries(${target_name} PRIVATE STM32::F4)
  endif()
  if(MSVC)
    target_compile_options(${target_name} PRIVATE /W4 /WX)
  else()
    target_compile_options(${target_name} PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow -Wmissing-prototypes -Wstrict-prototypes)
  endif()
endfunction()

# 1. Backlight PWM Driver (standalone static library)
add_library(vso_driver_backlight STATIC
  backlight.c
  include/vso/drivers/backlight.h
)
add_library(vso::driver_backlight ALIAS vso_driver_backlight)
target_link_libraries(vso_driver_backlight PUBLIC vso::hal_if)
vso_configure_driver_target(vso_driver_backlight)

# 2. Quadrature Encoder + Pushbutton Driver (standalone static library)
add_library(vso_driver_encoder STATIC
  encoder.c
  include/vso/drivers/encoder.h
)
add_library(vso::driver_encoder ALIAS vso_driver_encoder)
target_link_libraries(vso_driver_encoder
  PUBLIC
    vso::hal_if
    vso::client_core
)
vso_configure_driver_target(vso_driver_encoder)

# 3. ST7789VW SPI+DMA Display Driver (standalone static library)
add_library(vso_driver_st7789 STATIC
  st7789.c
  include/vso/drivers/st7789.h
)
add_library(vso::driver_st7789 ALIAS vso_driver_st7789)
target_link_libraries(vso_driver_st7789 PUBLIC vso::hal_if)
vso_configure_driver_target(vso_driver_st7789)

# 4. UART Ring-Buffer Serial Driver (standalone static library)
add_library(vso_driver_serial_uart STATIC
  serial_uart.c
  include/vso/drivers/serial_uart.h
)
add_library(vso::driver_serial_uart ALIAS vso_driver_serial_uart)
target_link_libraries(vso_driver_serial_uart
  PUBLIC
    vso::hal_if
    vso::wire_protocol
)
vso_configure_driver_target(vso_driver_serial_uart)

# 5. USB CDC-ACM Virtual COM Port Driver (standalone static library)
add_library(vso_driver_serial_usb STATIC
  serial_usb.c
  include/vso/drivers/serial_usb.h
)
add_library(vso::driver_serial_usb ALIAS vso_driver_serial_usb)
target_link_libraries(vso_driver_serial_usb
  PUBLIC
    vso::hal_if
    vso::wire_protocol
)
vso_configure_driver_target(vso_driver_serial_usb)

# Convenience umbrella interface linking all portable client drivers
add_library(vso_client_drivers INTERFACE)
add_library(vso::client_drivers ALIAS vso_client_drivers)
target_link_libraries(vso_client_drivers
  INTERFACE
    vso::driver_backlight
    vso::driver_encoder
    vso::driver_st7789
    vso::driver_serial_uart
    vso::driver_serial_usb
)
