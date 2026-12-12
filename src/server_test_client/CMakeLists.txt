# Targets:
# - vso_server_test_client_core (`vso::server_test_client`): ClientModel.
# - vso_server_test_client_app: internal building blocks of the
#   `server_test_client` executable (options, headless and interactive
#   runners), a separate static library so vso_unit_tests can exercise them;
#   its headers stay private next to the sources.
# - server_test_client: the host mock-client executable.

# ==== Dependencies (FetchContent / find_package) ==============================

include(FetchContent)

set(FTXUI_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  ftxui
  GIT_REPOSITORY https://github.com/ArthurSonzogni/ftxui
  GIT_TAG        v6.1.9
)
vso_make_third_party_available(ftxui)

# ==== Sources =================================================================

set(vso_server_test_client_core_sources
  ClientModel.cpp
  LocalTime.h
  include/vso/server_test_client/ClientModel.h
)

if (WIN32)
  list(APPEND vso_server_test_client_core_sources LocalTime_windows.cpp)
else()
  list(APPEND vso_server_test_client_core_sources LocalTime_posix.cpp)
endif()

set(vso_server_test_client_app_sources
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

# ==== Target Definition =======================================================

add_library(vso_server_test_client_core STATIC
  ${vso_server_test_client_core_sources}
)
add_library(vso::server_test_client ALIAS vso_server_test_client_core)

add_library(vso_server_test_client_app STATIC
  ${vso_server_test_client_app_sources}
)

add_executable(server_test_client
  main.cpp
)

# ==== Include Directories =====================================================

target_include_directories(vso_server_test_client_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_server_test_client_core
  PUBLIC vso::wire_protocol
  PUBLIC vso::server_transport
)

target_link_libraries(vso_server_test_client_app
  PUBLIC vso::server_test_client
  PRIVATE CLI11::CLI11
  PRIVATE fmt::fmt
  PRIVATE ftxui::component
)

target_link_libraries(server_test_client
  PRIVATE vso_server_test_client_app
  PRIVATE fmt::fmt
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_server_test_client_core PUBLIC cxx_std_20)
vso_enable_strict_cxx_warnings(vso_server_test_client_core)

target_compile_features(vso_server_test_client_app PUBLIC cxx_std_20)
vso_enable_strict_cxx_warnings(vso_server_test_client_app)

target_compile_features(server_test_client PRIVATE cxx_std_20)
vso_enable_strict_cxx_warnings(server_test_client)
