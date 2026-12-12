# Backend-dispatched firmware toolchain and target CPU/FPU ABI configuration.
#
# Centralizes MCU-specific toolchain selection and ABI flags (such as Cortex-M4F
# hard-float flags for STM32F4) so portable C11 libraries (wire_protocol,
# client_core, client_drivers, os) remain completely MCU-agnostic in CMake.

set(_VMXDECK_FIRMWARE_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")

macro(vmxdeck_configure_firmware_toolchain)
  if(VMXDECK_HAL_BACKEND STREQUAL "stm32f4")
    include("${_VMXDECK_FIRMWARE_CMAKE_DIR}/VmxDeckArmToolchain.cmake")
    vmxdeck_resolve_arm_toolchain()

    include(FetchContent)
    FetchContent_Declare(
      stm32-cmake
      GIT_REPOSITORY https://github.com/ObKo/stm32-cmake/
      GIT_TAG        8cafff4e6fc97bbdee786129fcd79180d757014e
      GIT_PROGRESS   TRUE
    )
    FetchContent_MakeAvailable(stm32-cmake)

    set(CMAKE_TOOLCHAIN_FILE ${stm32-cmake_SOURCE_DIR}/cmake/stm32_gcc.cmake)
    set(_vmxdeck_languages C ASM)
  else()
    message(FATAL_ERROR "Unsupported VMXDECK_HAL_BACKEND '${VMXDECK_HAL_BACKEND}'. Supported: stm32f4")
  endif()
endmacro()

macro(vmxdeck_configure_firmware_target_abi)
  if(VMXDECK_HAL_BACKEND STREQUAL "stm32f4")
    include(stm32/f4)
    # Propagate Cortex-M4F Thumb-2 hard-float ABI and dead-strip section flags to all firmware
    # targets (including portable libraries and RTOS kernel sources) so portable CMakeLists
    # never reference STM32::F4. They are part of the toolchain, so they go in the language
    # flags every target inherits rather than in directory-wide add_*_options() commands.
    set(_vmxdeck_cm4f_abi_flags "-mthumb -mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard")
    string(APPEND CMAKE_C_FLAGS " ${_vmxdeck_cm4f_abi_flags} -ffunction-sections -fdata-sections")
    string(APPEND CMAKE_ASM_FLAGS " ${_vmxdeck_cm4f_abi_flags} -ffunction-sections -fdata-sections")
    string(APPEND CMAKE_EXE_LINKER_FLAGS " ${_vmxdeck_cm4f_abi_flags} -Wl,--gc-sections")
    set(VMXDECK_FREERTOS_PORT "GCC_ARM_CM4F" CACHE STRING "FreeRTOS port matching active VMXDECK_HAL_BACKEND")
  else()
    message(FATAL_ERROR "Unsupported VMXDECK_HAL_BACKEND '${VMXDECK_HAL_BACKEND}'. Supported: stm32f4")
  endif()
endmacro()
