# Six standalone portable driver libraries plus the `vso::client_drivers`
# umbrella. Each driver depends only on the HAL/OS interfaces publicly and on
# the selected `vso::client_hal` backend privately.

# ==== Target Definition =======================================================

# vso_add_driver(<name> SOURCES <src>... [OS])
#   Defines `vso_driver_<name>` / `vso::driver_<name>`. OS adds the public
#   `vso::client_os_if` dependency.
function(vso_add_driver name)
  cmake_parse_arguments(PARSE_ARGV 1 _drv "OS" "" "SOURCES")
  set(target vso_driver_${name})

  add_library(${target} STATIC ${_drv_SOURCES})
  add_library(vso::driver_${name} ALIAS ${target})

  target_include_directories(${target}
    PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  if(_drv_OS)
    set(_drv_public_deps vso::client_hal_if vso::client_os_if)
  else()
    set(_drv_public_deps vso::client_hal_if)
  endif()
  target_link_libraries(${target}
    PUBLIC
      ${_drv_public_deps}
    PRIVATE
      vso::client_hal
  )

  target_compile_features(${target} PUBLIC c_std_11)
  vso_enable_strict_c_warnings(${target})
endfunction()

# 1. Status LED Driver
vso_add_driver(led
  SOURCES led.c include/vso/drivers/led.h
)

# 2. Backlight PWM Driver
vso_add_driver(backlight
  SOURCES backlight.c include/vso/drivers/backlight.h
)

# 3. Quadrature Encoder + Pushbutton Driver
vso_add_driver(encoder
  SOURCES encoder.c include/vso/drivers/encoder.h
)

# 4. ST7789VW SPI+DMA Display Driver
vso_add_driver(st7789 OS
  SOURCES
    st7789.c
    include/vso/drivers/display_types.h
    include/vso/drivers/st7789.h
)

# 5. UART Ring-Buffer Serial Driver
vso_add_driver(serial_uart OS
  SOURCES serial_uart.c include/vso/drivers/serial_uart.h
)

# 6. USB CDC-ACM Virtual COM Port Driver
vso_add_driver(serial_usb OS
  SOURCES serial_usb.c include/vso/drivers/serial_usb.h
)

# Convenience umbrella interface linking all portable client drivers
add_library(vso_client_drivers INTERFACE)
add_library(vso::client_drivers ALIAS vso_client_drivers)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_client_drivers
  INTERFACE
    vso::driver_led
    vso::driver_backlight
    vso::driver_encoder
    vso::driver_st7789
    vso::driver_serial_uart
    vso::driver_serial_usb
)
