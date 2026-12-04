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
  InteractiveRunner.cpp
  InteractiveRunner.h
)

target_link_libraries(test_client
  PRIVATE vso::test_client_core
  PRIVATE CLI11::CLI11
  PRIVATE fmt::fmt
  PRIVATE ftxui::component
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
