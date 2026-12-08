include(FetchContent)

# --- Fetch FTXUI --------------------------------------------------------------
set(FTXUI_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  ftxui
  GIT_REPOSITORY https://github.com/ArthurSonzogni/ftxui
  GIT_TAG        v6.1.9
)
FetchContent_MakeAvailable(ftxui)
# ------------------------------------------------------------------------------

add_library(vso_server_test_client_core STATIC
  ClientModel.cpp
  include/vso/server_test_client/ClientModel.h
)

add_library(vso::server_test_client ALIAS vso_server_test_client_core)

target_include_directories(vso_server_test_client_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(vso_server_test_client_core
  PUBLIC vso::wire_protocol
  PUBLIC vso::server_transport
)

target_compile_features(vso_server_test_client_core
  PUBLIC cxx_std_20
)

if (MSVC)
  target_compile_options(vso_server_test_client_core
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(vso_server_test_client_core
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
  )
endif()

add_executable(server_test_client
  main.cpp
  HeadlessRunner.cpp
  HeadlessRunner.h
  InteractiveRunner.cpp
  InteractiveRunner.h
)

target_link_libraries(server_test_client
  PRIVATE vso::server_test_client
  PRIVATE CLI11::CLI11
  PRIVATE fmt::fmt
  PRIVATE ftxui::component
)

target_compile_features(server_test_client
  PRIVATE cxx_std_20
)

if (MSVC)
  target_compile_options(server_test_client
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(server_test_client
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
  )
endif()
