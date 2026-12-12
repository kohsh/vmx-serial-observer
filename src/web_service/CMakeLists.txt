# Targets:
# - vso_web_service (`vso::web_service`): WebListener, which serves the web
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
vso_make_third_party_available(crow)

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

set(vso_web_service_sources
  WebListener.cpp
  WebSocketTransport.cpp
  WebSocketTransport.h
  include/vso/web_service/WebListener.h
)

# ==== Target Definition =======================================================

add_library(vso_web_service STATIC ${vso_web_service_sources})
add_library(vso::web_service ALIAS vso_web_service)

# ==== Include Directories =====================================================

target_include_directories(vso_web_service
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_web_service
  PUBLIC vso::server_transport
  PRIVATE crow_headers
  PRIVATE Threads::Threads
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_web_service PUBLIC cxx_std_20)
vso_enable_strict_cxx_warnings(vso_web_service)
