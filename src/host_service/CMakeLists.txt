# Targets:
# - vmxdeck_host_service (`vmxdeck::host_service`): ClientHost, the client side of the
#   host apps and the CLI. Runs the serial (SerialPortWatcher), TCP
#   (TcpListener) and web (WebListener) sources, gives each client its own VmxBridge and
#   ServerSession on the shared MixerHost, and keeps a pull-style status model
#   of the sources and clients.

# ==== Dependencies (FetchContent / find_package) ==============================

find_package(Threads REQUIRED)

# ==== Sources =================================================================

set(vmxdeck_host_service_sources
  ClientHost.cpp
  HostStatusModel.cpp
  HostStatusModel.h
  HostWorker.cpp
  HostWorker.h
  include/vmxdeck/host_service/ClientHost.h
  include/vmxdeck/host_service/ClientHostStatus.h
  include/vmxdeck/host_service/ClientHostTypes.h
)

# ==== Target Definition =======================================================

add_library(vmxdeck_host_service STATIC ${vmxdeck_host_service_sources})
add_library(vmxdeck::host_service ALIAS vmxdeck_host_service)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_host_service
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_host_service
  PUBLIC vmxdeck::server_core
  PUBLIC vmxdeck::server_transport
  PUBLIC vmxdeck::web_service
  PUBLIC vmxdeck::mixer_host
  PRIVATE vmxdeck::wire_protocol
  PRIVATE Threads::Threads
)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_host_service PUBLIC cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_host_service)
