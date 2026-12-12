# Portable Client OS abstraction (`vso::client_os_if`, header-only C11, host
# and firmware) plus, on firmware builds, the concrete `vso::client_os` backend
# selected by VSO_OS_BACKEND.

# ==== Options & Cache Variables ===============================================

if(VSO_TARGET STREQUAL "firmware")
  set(VSO_OS_BACKEND "freertos" CACHE STRING "Firmware OS backend implementation (e.g. freertos)")
  if(NOT VSO_OS_BACKEND STREQUAL "freertos")
    message(FATAL_ERROR "Unsupported VSO_OS_BACKEND '${VSO_OS_BACKEND}'. Supported: freertos")
  endif()

  if(NOT DEFINED VSO_FREERTOS_CONFIG_DIR OR NOT EXISTS "${VSO_FREERTOS_CONFIG_DIR}")
    set(VSO_FREERTOS_CONFIG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/freertos/config"
        CACHE PATH "Directory containing FreeRTOSConfig.h" FORCE)
  endif()

  if(NOT DEFINED VSO_FREERTOS_PORT OR VSO_FREERTOS_PORT STREQUAL "")
    message(FATAL_ERROR "VSO_FREERTOS_PORT must be set by the active firmware target configuration")
  endif()
  set(FREERTOS_PORT "${VSO_FREERTOS_PORT}" CACHE STRING "FreeRTOS port for active firmware target" FORCE)
  set(FREERTOS_HEAP "4" CACHE STRING "FreeRTOS heap allocator implementation" FORCE)
endif()

# ==== Dependencies (FetchContent / find_package) ==============================

if(VSO_TARGET STREQUAL "firmware")
  include(FetchContent)

  # The FreeRTOS kernel build requires a `freertos_config` target exposing
  # FreeRTOSConfig.h, so it must exist before the kernel is fetched.
  add_library(freertos_config INTERFACE)
  target_include_directories(freertos_config
    INTERFACE
      ${VSO_FREERTOS_CONFIG_DIR}
  )

  FetchContent_Declare(
    freertos_kernel
    GIT_REPOSITORY https://github.com/FreeRTOS/FreeRTOS-Kernel.git
    GIT_TAG        V11.3.3
    GIT_SHALLOW    TRUE
  )
  vso_make_third_party_available(freertos_kernel)
endif()

# ==== Sources =================================================================

if(VSO_TARGET STREQUAL "firmware")
  set(vso_client_os_sources
    freertos/os_freertos.c
    include/vso/client_os/os.h
  )
endif()

# ==== Target Definition =======================================================

add_library(vso_client_os_if INTERFACE)
add_library(vso::client_os_if ALIAS vso_client_os_if)

if(VSO_TARGET STREQUAL "firmware")
  add_library(vso_client_os STATIC ${vso_client_os_sources})
  add_library(vso::client_os ALIAS vso_client_os)
endif()

# ==== Include Directories =====================================================

target_include_directories(vso_client_os_if
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(VSO_TARGET STREQUAL "firmware")
  target_include_directories(vso_client_os
    PRIVATE
      ${VSO_FREERTOS_CONFIG_DIR}
  )
endif()

# ==== Link Libraries ==========================================================

if(VSO_TARGET STREQUAL "firmware")
  # FreeRTOS kernel headers remain strictly PRIVATE — never leaked to drivers
  # or application code. Zero HAL dependency: pre-scheduler timing hooks are
  # injected via vsoOsCreate().
  target_link_libraries(vso_client_os
    PUBLIC
      vso::client_os_if
    PRIVATE
      freertos_kernel
  )
endif()

# ==== Compile Features & Options ==============================================

if(VSO_TARGET STREQUAL "firmware")
  target_compile_features(vso_client_os PUBLIC c_std_11)
  vso_enable_strict_c_warnings(vso_client_os)
endif()
