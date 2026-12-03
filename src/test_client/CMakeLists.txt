add_library(vso_test_client_core STATIC
  ClientModel.cpp
  include/vso/test_client/ClientModel.h
)

add_library(vso::test_client_core ALIAS vso_test_client_core)

target_include_directories(vso_test_client_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(vso_test_client_core
  PUBLIC vso::protocol
  PUBLIC vso::transport
)

target_compile_features(vso_test_client_core
  PUBLIC cxx_std_20
)

if (MSVC)
  target_compile_options(vso_test_client_core
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(vso_test_client_core
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
  )
endif()

add_executable(test_client
  main.cpp
  HeadlessRunner.cpp
  HeadlessRunner.h
)

target_link_libraries(test_client
  PRIVATE vso::test_client_core
  PRIVATE CLI11::CLI11
  PRIVATE fmt::fmt
)

target_compile_features(test_client
  PUBLIC cxx_std_20
)

if (MSVC)
  target_compile_options(test_client
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(test_client
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
  )
endif()
