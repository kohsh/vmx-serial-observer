# ==== Dependencies (FetchContent / find_package) ==============================

include(FetchContent)

FetchContent_Declare(
  asio
  GIT_REPOSITORY https://github.com/chriskohlhoff/asio.git
  GIT_TAG        asio-1-36-0
  GIT_SHALLOW    TRUE
)
vmxdeck_make_third_party_available(asio)

# Header-only Standalone Asio, exposed as an interface target for the
# implementations that use it: vmxdeck_server_transport, vmxdeck_web_service (through
# Crow) and the tests' socket helpers. None of them exposes it publicly.
add_library(asio_standalone INTERFACE)
target_include_directories(asio_standalone
  SYSTEM INTERFACE ${asio_SOURCE_DIR}/asio/include
)
target_compile_definitions(asio_standalone
  INTERFACE
    ASIO_STANDALONE
    ASIO_NO_DEPRECATED
    $<$<PLATFORM_ID:Windows>:_WIN32_WINNT=0x0A00>
)
if (WIN32)
  target_link_libraries(asio_standalone INTERFACE ws2_32 mswsock)
endif()
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  # Standalone Asio's internal std_fenced_block uses std::atomic_thread_fence,
  # which triggers GCC's -Wtsan under -fsanitize=thread -Werror. Set on the
  # interface so every target that includes Asio (Crow included) gets it.
  target_compile_options(asio_standalone INTERFACE -Wno-tsan)
endif()

find_package(Threads REQUIRED)

# ==== Sources =================================================================

set(vmxdeck_server_transport_sources
  InMemoryTransport.cpp
  TcpConnectionTransport.cpp
  TcpConnectionTransport.h
  TcpListener.cpp
  TcpServerTransport.cpp
  TcpClientTransport.cpp
  TcpStreamSession.cpp
  TcpStreamSession.h
  SerialDiscovery.cpp
  SerialPortWatcher.cpp
  SerialEnumerator.h
  SerialPortControl.h
  SerialTransport.cpp
  include/vmxdeck/server_transport/ITransport.h
  include/vmxdeck/server_transport/InMemoryTransport.h
  include/vmxdeck/server_transport/TcpListener.h
  include/vmxdeck/server_transport/TcpServerTransport.h
  include/vmxdeck/server_transport/TcpClientTransport.h
  include/vmxdeck/server_transport/SerialDiscovery.h
  include/vmxdeck/server_transport/SerialPortWatcher.h
  include/vmxdeck/server_transport/SerialTransport.h
)

# Platform-specific serial enumeration and port control: CMake picks one source
# per concern instead of #ifdefs in shared code. The matching system libraries
# are collected here and linked below.
if (WIN32)
  list(APPEND vmxdeck_server_transport_sources
    SerialEnumerator_windows.cpp
    SerialPortControl_windows.cpp
  )
  set(vmxdeck_server_transport_platform_libs setupapi)
elseif (APPLE)
  list(APPEND vmxdeck_server_transport_sources
    SerialEnumerator_macos.cpp
    SerialPortControl_posix.cpp
  )
  set(vmxdeck_server_transport_platform_libs "-framework IOKit" "-framework CoreFoundation")
elseif (UNIX)
  list(APPEND vmxdeck_server_transport_sources
    SerialEnumerator_linux.cpp
    SerialPortControl_posix.cpp
  )
  set(vmxdeck_server_transport_platform_libs "")
else()
  message(FATAL_ERROR "vmxdeck::server_transport: no serial port backend for ${CMAKE_SYSTEM_NAME}")
endif()

# ==== Target Definition =======================================================

add_library(vmxdeck_server_transport STATIC ${vmxdeck_server_transport_sources})
add_library(vmxdeck::server_transport ALIAS vmxdeck_server_transport)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_server_transport
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_server_transport
  PRIVATE asio_standalone
  PRIVATE Threads::Threads
  PRIVATE ${vmxdeck_server_transport_platform_libs}
)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_server_transport PUBLIC cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_server_transport)
