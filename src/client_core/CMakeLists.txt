add_library(vso_client_core STATIC
  client_state.c
  client_proto.c
  client_app.c
  font5x7.c
  gfx.c
  client_ui.c
  include/vso/client_core/client_state.h
  include/vso/client_core/client_proto.h
  include/vso/client_core/client_app.h
  include/vso/client_core/gfx.h
  include/vso/client_core/client_ui.h
)

add_library(vso::client_core ALIAS vso_client_core)

target_include_directories(vso_client_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(vso_client_core
  PUBLIC
    vso::wire_protocol
)

target_compile_features(vso_client_core
  PUBLIC c_std_11
)

if(VSO_TARGET STREQUAL "firmware")
  include(stm32/f4)
  target_link_libraries(vso_client_core PRIVATE STM32::F4)
endif()

if (MSVC)
  target_compile_options(vso_client_core
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(vso_client_core
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow -Wmissing-prototypes -Wstrict-prototypes
  )
endif()
