# Targets:
# - vso_host_service (`vso::host_service`): ClientHost, the client side of the
#   host apps and the CLI. Runs the serial (SerialPortWatcher), TCP
#   (TcpListener) and web (WebListener) sources, gives each client its own VmxBridge and
#   ServerSession on the shared MixerHost, and keeps a pull-style status model
#   of the sources and clients.

# ==== Dependencies (FetchContent / find_package) ==============================

find_package(Threads REQUIRED)

# ==== Sources =================================================================

set(vso_host_service_sources
  ClientHost.cpp
  HostStatusModel.cpp
  HostStatusModel.h
  HostWorker.cpp
  HostWorker.h
  include/vso/host_service/ClientHost.h
  include/vso/host_service/ClientHostStatus.h
  include/vso/host_service/ClientHostTypes.h
)

# ==== Target Definition =======================================================

add_library(vso_host_service STATIC ${vso_host_service_sources})
add_library(vso::host_service ALIAS vso_host_service)

# ==== Include Directories =====================================================

target_include_directories(vso_host_service
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_host_service
  PUBLIC vso::server_core
  PUBLIC vso::server_transport
  PUBLIC vso::web_service
  PUBLIC vso::mixer_host
  PRIVATE vso::wire_protocol
  PRIVATE Threads::Threads
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_host_service PUBLIC cxx_std_20)
vso_enable_strict_cxx_warnings(vso_host_service)
