add_library(vso_protocol STATIC
  cobs.c
  crc16.c
  frame.c
  codec.c
  include/vso/protocol/vmx_serial_if.h
  include/vso/protocol/cobs.h
  include/vso/protocol/crc16.h
  include/vso/protocol/frame.h
  include/vso/protocol/codec.h
)

add_library(vso::protocol ALIAS vso_protocol)

target_include_directories(vso_protocol
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(vso_protocol
  PUBLIC c_std_11
)

if(VSO_TARGET STREQUAL "firmware")
  include(stm32/f4)
  target_link_libraries(vso_protocol PRIVATE STM32::F4)
endif()

if (MSVC)
  target_compile_options(vso_protocol
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(vso_protocol
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow -Wmissing-prototypes -Wstrict-prototypes
  )
endif()
