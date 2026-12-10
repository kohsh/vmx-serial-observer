function(vso_configure_driver_target target_name)
  target_include_directories(${target_name}
    PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
  target_compile_features(${target_name} PUBLIC c_std_11)
  if(MSVC)
    target_compile_options(${target_name} PRIVATE /W4 /WX)
  else()
    target_compile_options(${target_name} PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow -Wmissing-prototypes -Wstrict-prototypes)
  endif()
endfunction()

# 1. Status LED Driver (standalone static library)
add_library(vso_driver_led STATIC
  led.c
  include/vso/drivers/led.h
)
add_library(vso::driver_led ALIAS vso_driver_led)
target_link_libraries(vso_driver_led
  PUBLIC
    vso::client_hal_if
  PRIVATE
    vso::client_hal
)
vso_configure_driver_target(vso_driver_led)

# 2. Backlight PWM Driver (standalone static library)
add_library(vso_driver_backlight STATIC
  backlight.c
  include/vso/drivers/backlight.h
)
add_library(vso::driver_backlight ALIAS vso_driver_backlight)
target_link_libraries(vso_driver_backlight
  PUBLIC
    vso::client_hal_if
  PRIVATE
    vso::client_hal
)
vso_configure_driver_target(vso_driver_backlight)

# 3. Quadrature Encoder + Pushbutton Driver (standalone static library)
add_library(vso_driver_encoder STATIC
  encoder.c
  include/vso/drivers/encoder.h
)
add_library(vso::driver_encoder ALIAS vso_driver_encoder)
target_link_libraries(vso_driver_encoder
  PUBLIC
    vso::client_hal_if
  PRIVATE
    vso::client_hal
)
vso_configure_driver_target(vso_driver_encoder)

# 4. ST7789VW SPI+DMA Display Driver (standalone static library)
add_library(vso_driver_st7789 STATIC
  st7789.c
  include/vso/drivers/display_types.h
  include/vso/drivers/st7789.h
)
add_library(vso::driver_st7789 ALIAS vso_driver_st7789)
target_link_libraries(vso_driver_st7789
  PUBLIC
    vso::client_hal_if
    vso::client_os_if
  PRIVATE
    vso::client_hal
)
vso_configure_driver_target(vso_driver_st7789)

# 5. UART Ring-Buffer Serial Driver (standalone static library)
add_library(vso_driver_serial_uart STATIC
  serial_uart.c
  include/vso/drivers/serial_uart.h
)
add_library(vso::driver_serial_uart ALIAS vso_driver_serial_uart)
target_link_libraries(vso_driver_serial_uart
  PUBLIC
    vso::client_hal_if
    vso::client_os_if
  PRIVATE
    vso::client_hal
)
vso_configure_driver_target(vso_driver_serial_uart)

# 6. USB CDC-ACM Virtual COM Port Driver (standalone static library)
add_library(vso_driver_serial_usb STATIC
  serial_usb.c
  include/vso/drivers/serial_usb.h
)
add_library(vso::driver_serial_usb ALIAS vso_driver_serial_usb)
target_link_libraries(vso_driver_serial_usb
  PUBLIC
    vso::client_hal_if
    vso::client_os_if
  PRIVATE
    vso::client_hal
)
vso_configure_driver_target(vso_driver_serial_usb)

# Convenience umbrella interface linking all portable client drivers
add_library(vso_client_drivers INTERFACE)
add_library(vso::client_drivers ALIAS vso_client_drivers)
target_link_libraries(vso_client_drivers
  INTERFACE
    vso::driver_led
    vso::driver_backlight
    vso::driver_encoder
    vso::driver_st7789
    vso::driver_serial_uart
    vso::driver_serial_usb
)
