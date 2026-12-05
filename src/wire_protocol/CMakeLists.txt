add_library(vso_wire_protocol STATIC
  cobs.c
  crc16.c
  frame.c
  codec.c
  include/vso/wire_protocol/vmx_serial_if.h
  include/vso/wire_protocol/cobs.h
  include/vso/wire_protocol/crc16.h
  include/vso/wire_protocol/frame.h
  include/vso/wire_protocol/codec.h
)

add_library(vso::wire_protocol ALIAS vso_wire_protocol)

target_include_directories(vso_wire_protocol
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(vso_wire_protocol
  PUBLIC c_std_11
)

if(VSO_TARGET STREQUAL "firmware")
  include(stm32/f4)
  target_link_libraries(vso_wire_protocol PRIVATE STM32::F4)
endif()

if (MSVC)
  target_compile_options(vso_wire_protocol
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(vso_wire_protocol
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow -Wmissing-prototypes -Wstrict-prototypes
  )
endif()
