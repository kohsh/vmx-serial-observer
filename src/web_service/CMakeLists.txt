# Targets:
# - vmxdeck_web_service (`vmxdeck::web_service`): WebListener, which serves the web
#   mixer page over HTTP and wire clients over WebSocket (`/ws`), handing
#   each connection out as an ITransport. Crow stays private to it.

# ==== Dependencies (FetchContent / find_package) ==============================

include(FetchContent)

# Crow is header-only; SOURCE_SUBDIR keeps its own CMake project (examples,
# tests, Boost lookup) out of the build.
FetchContent_Declare(
  crow
  GIT_REPOSITORY https://github.com/CrowCpp/Crow.git
  GIT_TAG        v1.3.5
  GIT_SHALLOW    TRUE
  SOURCE_SUBDIR  do-not-build
)
vmxdeck_make_third_party_available(crow)

find_package(Threads REQUIRED)

add_library(crow_headers INTERFACE)
target_include_directories(crow_headers
  SYSTEM INTERFACE ${crow_SOURCE_DIR}/include
)
# No static-file route: Crow would otherwise serve ./static from the
# working directory.
target_compile_definitions(crow_headers INTERFACE CROW_DISABLE_STATIC_DIR)
target_link_libraries(crow_headers INTERFACE asio_standalone)

# ==== Sources =================================================================

set(vmxdeck_web_service_sources
  WebListener.cpp
  WebSocketTransport.cpp
  WebSocketTransport.h
  include/vmxdeck/web_service/WebListener.h
)

# ==== Target Definition =======================================================

add_library(vmxdeck_web_service STATIC ${vmxdeck_web_service_sources})
add_library(vmxdeck::web_service ALIAS vmxdeck_web_service)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_web_service
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_web_service
  PUBLIC vmxdeck::server_transport
  PRIVATE crow_headers
  PRIVATE Threads::Threads
)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_web_service PUBLIC cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_web_service)
