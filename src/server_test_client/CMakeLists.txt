# Targets:
# - vmxdeck_server_test_client_core (`vmxdeck::server_test_client`): ClientModel.
# - vmxdeck_server_test_client_app: internal building blocks of the
#   `server_test_client` executable (options, headless and interactive
#   runners), a separate static library so vmxdeck_unit_tests can exercise them;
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
vmxdeck_make_third_party_available(ftxui)

# ==== Sources =================================================================

set(vmxdeck_server_test_client_core_sources
  ClientModel.cpp
  LocalTime.h
  include/vmxdeck/server_test_client/ClientModel.h
)

if (WIN32)
  list(APPEND vmxdeck_server_test_client_core_sources LocalTime_windows.cpp)
else()
  list(APPEND vmxdeck_server_test_client_core_sources LocalTime_posix.cpp)
endif()

set(vmxdeck_server_test_client_app_sources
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

add_library(vmxdeck_server_test_client_core STATIC
  ${vmxdeck_server_test_client_core_sources}
)
add_library(vmxdeck::server_test_client ALIAS vmxdeck_server_test_client_core)

add_library(vmxdeck_server_test_client_app STATIC
  ${vmxdeck_server_test_client_app_sources}
)

add_executable(server_test_client
  main.cpp
)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_server_test_client_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_server_test_client_core
  PUBLIC vmxdeck::wire_protocol
  PUBLIC vmxdeck::server_transport
)

target_link_libraries(vmxdeck_server_test_client_app
  PUBLIC vmxdeck::server_test_client
  PRIVATE CLI11::CLI11
  PRIVATE fmt::fmt
  PRIVATE ftxui::component
)

target_link_libraries(server_test_client
  PRIVATE vmxdeck_server_test_client_app
  PRIVATE fmt::fmt
)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_server_test_client_core PUBLIC cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_server_test_client_core)

target_compile_features(vmxdeck_server_test_client_app PUBLIC cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_server_test_client_app)

target_compile_features(server_test_client PRIVATE cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(server_test_client)
