# Bridge for Visual Studio generators when building STM32 firmware (VMXDECK_TARGET=firmware).
#
# MSBuild / Visual Studio project generators cannot directly invoke arm-none-eabi-gcc
# as a native compiler toolset. Rather than aborting when a developer runs
# `cmake --preset firmware-debug` on Windows (which defaults to the Visual Studio
# generator), this bridge generates a lightweight Visual Studio solution whose `client`
# target delegates cross-compilation to an inner Ninja build in `${CMAKE_BINARY_DIR}/ninja`,
# reusing Visual Studio's bundled Ninja (or auto-fetching ninja-win.zip via FetchContent)
# and staging the resulting ELF at `${CMAKE_BINARY_DIR}/src/client/client.elf`.

function(_vmxdeck_find_or_fetch_ninja out_var)
  # 1. Check PATH.
  find_program(_vmxdeck_ninja_exe NAMES ninja ninja.exe)
  if(_vmxdeck_ninja_exe)
    file(TO_CMAKE_PATH "${_vmxdeck_ninja_exe}" _vmxdeck_ninja_exe)
    set(${out_var} "${_vmxdeck_ninja_exe}" PARENT_SCOPE)
    unset(_vmxdeck_ninja_exe CACHE)
    return()
  endif()
  unset(_vmxdeck_ninja_exe CACHE)

  # 2. Check Visual Studio's bundled Ninja installation.
  set(_vs_ninja_candidates "")
  if(DEFINED ENV{VSINSTALLDIR} AND NOT "$ENV{VSINSTALLDIR}" STREQUAL "")
    list(APPEND _vs_ninja_candidates
      "$ENV{VSINSTALLDIR}/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"
    )
  endif()
  if(CMAKE_MAKE_PROGRAM)
    # Typical path: <VS_ROOT>/MSBuild/Current/Bin[/amd64]/MSBuild.exe
    get_filename_component(_p "${CMAKE_MAKE_PROGRAM}" DIRECTORY)
    foreach(_step RANGE 1 5)
      list(APPEND _vs_ninja_candidates
        "${_p}/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"
      )
      get_filename_component(_p "${_p}" DIRECTORY)
    endforeach()
  endif()

  foreach(_cand IN LISTS _vs_ninja_candidates)
    if(EXISTS "${_cand}")
      file(TO_CMAKE_PATH "${_cand}" _cand)
      set(${out_var} "${_cand}" PARENT_SCOPE)
      return()
    endif()
  endforeach()

  foreach(_pattern
    "C:/Program Files/Microsoft Visual Studio/*/*/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"
    "C:/Program Files (x86)/Microsoft Visual Studio/*/*/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"
  )
    file(GLOB _matches "${_pattern}")
    if(_matches)
      list(SORT _matches ORDER DESCENDING)
      list(GET _matches 0 _found_vs_ninja)
      file(TO_CMAKE_PATH "${_found_vs_ninja}" _found_vs_ninja)
      set(${out_var} "${_found_vs_ninja}" PARENT_SCOPE)
      return()
    endif()
  endforeach()

  # 3. Fallback: fetch official prebuilt Ninja binary via CMake FetchContent.
  set(_vmxdeck_ninja_ver "1.12.1")
  message(STATUS "Ninja not found locally; fetching Ninja ${_vmxdeck_ninja_ver} via CMake FetchContent...")

  include(FetchContent)
  set(_vmxdeck_fc_ts_args "")
  if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.24")
    set(_vmxdeck_fc_ts_args DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  endif()

  FetchContent_Declare(
    ninja_prebuilt
    URL "https://github.com/ninja-build/ninja/releases/download/v${_vmxdeck_ninja_ver}/ninja-win.zip"
    ${_vmxdeck_fc_ts_args}
  )
  FetchContent_MakeAvailable(ninja_prebuilt)

  find_program(_vmxdeck_fetched_ninja
    NAMES ninja ninja.exe
    PATHS "${ninja_prebuilt_SOURCE_DIR}"
    NO_DEFAULT_PATH
    REQUIRED
  )
  file(TO_CMAKE_PATH "${_vmxdeck_fetched_ninja}" _vmxdeck_fetched_ninja)
  set(${out_var} "${_vmxdeck_fetched_ninja}" PARENT_SCOPE)
  unset(_vmxdeck_fetched_ninja CACHE)
endfunction()

macro(vmxdeck_configure_firmware_vs_bridge)
  set(_vmxdeck_fw_cfg "${CMAKE_BUILD_TYPE}")
  if(NOT _vmxdeck_fw_cfg)
    set(_vmxdeck_fw_cfg "Debug")
  endif()
  set(CMAKE_CONFIGURATION_TYPES "${_vmxdeck_fw_cfg}" CACHE STRING "Firmware bridge build configuration" FORCE)

  project(
    vmx-deck
    VERSION 0.0.1
    LANGUAGES NONE
  )

  _vmxdeck_find_or_fetch_ninja(_vmxdeck_ninja_exe)
  message(STATUS "Visual Studio firmware bridge active (Ninja: ${_vmxdeck_ninja_exe}, config: ${_vmxdeck_fw_cfg}).")

  set(_vmxdeck_inner_dir "${CMAKE_BINARY_DIR}/ninja")
  set(_vmxdeck_deps_dir "${CMAKE_BINARY_DIR}/_deps")
  set(_vmxdeck_inner_elf "${_vmxdeck_inner_dir}/src/client/client.elf")
  set(_vmxdeck_staged_elf "${CMAKE_BINARY_DIR}/src/client/client.elf")

  set(_vmxdeck_inner_args
    -S "${CMAKE_SOURCE_DIR}"
    -B "${_vmxdeck_inner_dir}"
    -G Ninja
    "-DCMAKE_MAKE_PROGRAM=${_vmxdeck_ninja_exe}"
    "-DVMXDECK_TARGET=firmware"
    "-DCMAKE_BUILD_TYPE=${_vmxdeck_fw_cfg}"
    "-DFETCHCONTENT_BASE_DIR=${_vmxdeck_deps_dir}"
  )
  if(DEFINED STM32_TOOLCHAIN_PATH AND NOT "${STM32_TOOLCHAIN_PATH}" STREQUAL "")
    list(APPEND _vmxdeck_inner_args "-DSTM32_TOOLCHAIN_PATH=${STM32_TOOLCHAIN_PATH}")
  endif()
  # FetchContent source overrides (FETCHCONTENT_SOURCE_DIR_<NAME>) belong to
  # the inner build, which does the fetching.
  get_cmake_property(_vmxdeck_cache_vars CACHE_VARIABLES)
  foreach(_vmxdeck_var IN LISTS _vmxdeck_cache_vars)
    if(_vmxdeck_var MATCHES "^FETCHCONTENT_SOURCE_DIR_")
      list(APPEND _vmxdeck_inner_args "-D${_vmxdeck_var}=${${_vmxdeck_var}}")
    endif()
  endforeach()
  if(DEFINED VMXDECK_FORCE_FETCH_ARM_TOOLCHAIN)
    list(APPEND _vmxdeck_inner_args "-DVMXDECK_FORCE_FETCH_ARM_TOOLCHAIN=${VMXDECK_FORCE_FETCH_ARM_TOOLCHAIN}")
  endif()

  message(STATUS "Configuring inner Ninja STM32 firmware build in ${_vmxdeck_inner_dir}...")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" ${_vmxdeck_inner_args}
    RESULT_VARIABLE _vmxdeck_inner_rc
  )
  if(NOT _vmxdeck_inner_rc EQUAL 0)
    message(FATAL_ERROR "Inner Ninja STM32 firmware configure failed with exit code ${_vmxdeck_inner_rc}.")
  endif()

  # Expose firmware and shared C11 sources in Visual Studio Solution Explorer.
  file(GLOB_RECURSE _vmxdeck_fw_sources
    "${CMAKE_SOURCE_DIR}/src/client/*.c"
    "${CMAKE_SOURCE_DIR}/src/client/*.h"
    "${CMAKE_SOURCE_DIR}/src/client_core/*.c"
    "${CMAKE_SOURCE_DIR}/src/client_core/*.h"
    "${CMAKE_SOURCE_DIR}/src/wire_protocol/*.c"
    "${CMAKE_SOURCE_DIR}/src/wire_protocol/*.h"
  )

  add_custom_target(client ALL
    COMMAND "${CMAKE_COMMAND}" --build "${_vmxdeck_inner_dir}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/src/client"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_vmxdeck_inner_elf}" "${_vmxdeck_staged_elf}"
    SOURCES ${_vmxdeck_fw_sources}
    COMMENT "Cross-compiling STM32F411CE firmware (client.elf) via Ninja + arm-none-eabi-gcc"
    VERBATIM
  )
endmacro()
