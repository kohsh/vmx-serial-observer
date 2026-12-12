# Six standalone portable driver libraries plus the `vmxdeck::client_drivers`
# umbrella. Each driver depends only on the HAL/OS interfaces publicly and on
# the selected `vmxdeck::client_hal` backend privately.

# ==== Target Definition =======================================================

# vmxdeck_add_driver(<name> SOURCES <src>... [OS])
#   Defines `vmxdeck_driver_<name>` / `vmxdeck::driver_<name>`. OS adds the public
#   `vmxdeck::client_os_if` dependency.
function(vmxdeck_add_driver name)
  cmake_parse_arguments(PARSE_ARGV 1 _drv "OS" "" "SOURCES")
  set(target vmxdeck_driver_${name})

  add_library(${target} STATIC ${_drv_SOURCES})
  add_library(vmxdeck::driver_${name} ALIAS ${target})

  target_include_directories(${target}
    PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  if(_drv_OS)
    set(_drv_public_deps vmxdeck::client_hal_if vmxdeck::client_os_if)
  else()
    set(_drv_public_deps vmxdeck::client_hal_if)
  endif()
  target_link_libraries(${target}
    PUBLIC
      ${_drv_public_deps}
    PRIVATE
      vmxdeck::client_hal
  )

  target_compile_features(${target} PUBLIC c_std_11)
  vmxdeck_enable_strict_c_warnings(${target})
endfunction()

# 1. Status LED Driver
vmxdeck_add_driver(led
  SOURCES led.c include/vmxdeck/drivers/led.h
)

# 2. Backlight PWM Driver
vmxdeck_add_driver(backlight
  SOURCES backlight.c include/vmxdeck/drivers/backlight.h
)

# 3. Quadrature Encoder + Pushbutton Driver
vmxdeck_add_driver(encoder
  SOURCES encoder.c include/vmxdeck/drivers/encoder.h
)

# 4. ST7789VW SPI+DMA Display Driver
vmxdeck_add_driver(st7789 OS
  SOURCES
    st7789.c
    include/vmxdeck/drivers/display_types.h
    include/vmxdeck/drivers/st7789.h
)

# 5. UART Ring-Buffer Serial Driver
vmxdeck_add_driver(serial_uart OS
  SOURCES serial_uart.c include/vmxdeck/drivers/serial_uart.h
)

# 6. USB CDC-ACM Virtual COM Port Driver
vmxdeck_add_driver(serial_usb OS
  SOURCES serial_usb.c include/vmxdeck/drivers/serial_usb.h
)

# Convenience umbrella interface linking all portable client drivers
add_library(vmxdeck_client_drivers INTERFACE)
add_library(vmxdeck::client_drivers ALIAS vmxdeck_client_drivers)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_client_drivers
  INTERFACE
    vmxdeck::driver_led
    vmxdeck::driver_backlight
    vmxdeck::driver_encoder
    vmxdeck::driver_st7789
    vmxdeck::driver_serial_uart
    vmxdeck::driver_serial_usb
)
