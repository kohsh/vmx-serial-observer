include(FetchContent)

# --- Fetch Standalone Asio ----------------------------------------------------
FetchContent_Declare(
  asio
  GIT_REPOSITORY https://github.com/chriskohlhoff/asio.git
  GIT_TAG        asio-1-36-0
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(asio)
# ------------------------------------------------------------------------------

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

find_package(Threads REQUIRED)

add_library(vso_server_transport STATIC
  InMemoryTransport.cpp
  TcpServerTransport.cpp
  TcpClientTransport.cpp
  TcpStreamSession.cpp
  TcpStreamSession.h
  SerialDiscovery.cpp
  SerialEnumerator.h
  SerialPortControl.h
  SerialTransport.cpp
  include/vso/server_transport/ITransport.h
  include/vso/server_transport/InMemoryTransport.h
  include/vso/server_transport/TcpServerTransport.h
  include/vso/server_transport/TcpClientTransport.h
  include/vso/server_transport/SerialDiscovery.h
  include/vso/server_transport/SerialTransport.h
)

add_library(vso::server_transport ALIAS vso_server_transport)

target_include_directories(vso_server_transport
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(vso_server_transport
  PRIVATE asio_standalone
  PRIVATE Threads::Threads
)

# Platform-specific serial enumeration and port control: CMake picks one source
# per concern instead of #ifdefs in shared code, and each platform's system
# libraries are linked right next to the sources that need them.
if (WIN32)
  target_sources(vso_server_transport PRIVATE
    SerialEnumerator_windows.cpp
    SerialPortControl_windows.cpp
  )
  target_link_libraries(vso_server_transport PRIVATE setupapi)
elseif (APPLE)
  target_sources(vso_server_transport PRIVATE
    SerialEnumerator_macos.cpp
    SerialPortControl_posix.cpp
  )
  target_link_libraries(vso_server_transport PRIVATE "-framework IOKit" "-framework CoreFoundation")
elseif (UNIX)
  target_sources(vso_server_transport PRIVATE
    SerialEnumerator_linux.cpp
    SerialPortControl_posix.cpp
  )
else()
  message(FATAL_ERROR "vso::server_transport: no serial port backend for ${CMAKE_SYSTEM_NAME}")
endif()

target_compile_features(vso_server_transport
  PUBLIC cxx_std_20
)

if (MSVC)
  target_compile_options(vso_server_transport
    PRIVATE /W4 /WX
  )
else()
  target_compile_options(vso_server_transport
    PRIVATE -Wall -Wextra -Wpedantic -Werror -Wmissing-declarations -Wdeprecated -Wshadow
  )
  if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # Standalone Asio's internal std_fenced_block uses std::atomic_thread_fence,
    # which triggers GCC's -Wtsan under -fsanitize=thread -Werror.
    target_compile_options(vso_server_transport PRIVATE -Wno-tsan)
  endif()
endif()
