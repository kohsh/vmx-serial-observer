# Portable Client OS abstraction (`vmxdeck::client_os_if`, header-only C11, host
# and firmware) plus, on firmware builds, the concrete `vmxdeck::client_os` backend
# selected by VMXDECK_OS_BACKEND.

# ==== Options & Cache Variables ===============================================

if(VMXDECK_TARGET STREQUAL "firmware")
  set(VMXDECK_OS_BACKEND "freertos" CACHE STRING "Firmware OS backend implementation (e.g. freertos)")
  if(NOT VMXDECK_OS_BACKEND STREQUAL "freertos")
    message(FATAL_ERROR "Unsupported VMXDECK_OS_BACKEND '${VMXDECK_OS_BACKEND}'. Supported: freertos")
  endif()

  if(NOT DEFINED VMXDECK_FREERTOS_CONFIG_DIR OR NOT EXISTS "${VMXDECK_FREERTOS_CONFIG_DIR}")
    set(VMXDECK_FREERTOS_CONFIG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/freertos/config"
        CACHE PATH "Directory containing FreeRTOSConfig.h" FORCE)
  endif()

  if(NOT DEFINED VMXDECK_FREERTOS_PORT OR VMXDECK_FREERTOS_PORT STREQUAL "")
    message(FATAL_ERROR "VMXDECK_FREERTOS_PORT must be set by the active firmware target configuration")
  endif()
  set(FREERTOS_PORT "${VMXDECK_FREERTOS_PORT}" CACHE STRING "FreeRTOS port for active firmware target" FORCE)
  set(FREERTOS_HEAP "4" CACHE STRING "FreeRTOS heap allocator implementation" FORCE)
endif()

# ==== Dependencies (FetchContent / find_package) ==============================

if(VMXDECK_TARGET STREQUAL "firmware")
  include(FetchContent)

  # The FreeRTOS kernel build requires a `freertos_config` target exposing
  # FreeRTOSConfig.h, so it must exist before the kernel is fetched.
  add_library(freertos_config INTERFACE)
  target_include_directories(freertos_config
    INTERFACE
      ${VMXDECK_FREERTOS_CONFIG_DIR}
  )

  FetchContent_Declare(
    freertos_kernel
    GIT_REPOSITORY https://github.com/FreeRTOS/FreeRTOS-Kernel.git
    GIT_TAG        V11.3.3
    GIT_SHALLOW    TRUE
  )
  vmxdeck_make_third_party_available(freertos_kernel)
endif()

# ==== Sources =================================================================

if(VMXDECK_TARGET STREQUAL "firmware")
  set(vmxdeck_client_os_sources
    freertos/os_freertos.c
    include/vmxdeck/client_os/os.h
  )
endif()

# ==== Target Definition =======================================================

add_library(vmxdeck_client_os_if INTERFACE)
add_library(vmxdeck::client_os_if ALIAS vmxdeck_client_os_if)

if(VMXDECK_TARGET STREQUAL "firmware")
  add_library(vmxdeck_client_os STATIC ${vmxdeck_client_os_sources})
  add_library(vmxdeck::client_os ALIAS vmxdeck_client_os)
endif()

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_client_os_if
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(VMXDECK_TARGET STREQUAL "firmware")
  target_include_directories(vmxdeck_client_os
    PRIVATE
      ${VMXDECK_FREERTOS_CONFIG_DIR}
  )
endif()

# ==== Link Libraries ==========================================================

if(VMXDECK_TARGET STREQUAL "firmware")
  # FreeRTOS kernel headers remain strictly PRIVATE — never leaked to drivers
  # or application code. Zero HAL dependency: pre-scheduler timing hooks are
  # injected via vmxDeckOsCreate().
  target_link_libraries(vmxdeck_client_os
    PUBLIC
      vmxdeck::client_os_if
    PRIVATE
      freertos_kernel
  )
endif()

# ==== Compile Features & Options ==============================================

if(VMXDECK_TARGET STREQUAL "firmware")
  target_compile_features(vmxdeck_client_os PUBLIC c_std_11)
  vmxdeck_enable_strict_c_warnings(vmxdeck_client_os)
endif()
