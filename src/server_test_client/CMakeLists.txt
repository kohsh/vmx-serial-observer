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
  LocalTime.h
  include/vso/server_test_client/ClientModel.h
)

if (WIN32)
  target_sources(vso_server_test_client_core PRIVATE LocalTime_windows.cpp)
else()
  target_sources(vso_server_test_client_core PRIVATE LocalTime_posix.cpp)
endif()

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

# Internal building blocks of the `server_test_client` executable (options,
# headless and interactive runners). A separate static library so
# vso_unit_tests can exercise them; its headers stay private next to the
# sources.
add_library(vso_server_test_client_app STATIC
  HeadlessRunner.cpp
  HeadlessRunner.h
  InteractiveInput.cpp
  InteractiveInput.h
  InteractiveRunner.cpp
  InteractiveRunner.h
  InteractiveState.h
  InteractiveView.cpp
  InteractiveView.h
  MixerRows.cpp
  MixerRows.h
  TestClientOptions.cpp
  TestClientOptions.h
)

target_link_libraries(vso_server_test_client_app
  PUBLIC vso::server_test_client
  PRIVATE CLI11::CLI11
  PRIVATE fmt::fmt
  PRIVATE ftxui::component
)

target_compile_features(vso_server_test_client_app
  PUBLIC cxx_std_20
)

if (MSVC)
  target_compile_options(vso_server_test_client_app
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(vso_server_test_client_app
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
  )
endif()

add_executable(server_test_client
  main.cpp
)

target_link_libraries(server_test_client
  PRIVATE vso_server_test_client_app
  PRIVATE fmt::fmt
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
