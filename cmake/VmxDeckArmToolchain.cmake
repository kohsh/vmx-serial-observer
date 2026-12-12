# Auto-discover an installed Arm GNU Toolchain (arm-none-eabi-gcc) or download
# the official Arm GNU Toolchain binary archive via CMake FetchContent so
# firmware presets configure and build out-of-the-box on Linux, macOS, and Windows.

option(
  VMXDECK_FORCE_FETCH_ARM_TOOLCHAIN
  "Always fetch the Arm GNU Toolchain via CMake FetchContent instead of using a system installation"
  OFF
)

function(_vmxdeck_find_toolchain_root_from_gcc gcc_exe out_var)
  if(NOT gcc_exe OR NOT EXISTS "${gcc_exe}")
    set(${out_var} "" PARENT_SCOPE)
    return()
  endif()
  get_filename_component(_bin_dir "${gcc_exe}" DIRECTORY)
  get_filename_component(_root_dir "${_bin_dir}" DIRECTORY)
  file(TO_CMAKE_PATH "${_root_dir}" _root_dir)
  set(${out_var} "${_root_dir}" PARENT_SCOPE)
endfunction()

function(vmxdeck_resolve_arm_toolchain)
  set(_vmxdeck_exe "")
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(_vmxdeck_exe ".exe")
  endif()

  set(_resolved_root "")

  if(NOT VMXDECK_FORCE_FETCH_ARM_TOOLCHAIN)
    # 1. Respect explicit STM32_TOOLCHAIN_PATH cache or environment variable.
    set(_explicit_root "")
    if(STM32_TOOLCHAIN_PATH)
      set(_explicit_root "${STM32_TOOLCHAIN_PATH}")
    elseif(DEFINED ENV{STM32_TOOLCHAIN_PATH} AND NOT "$ENV{STM32_TOOLCHAIN_PATH}" STREQUAL "")
      set(_explicit_root "$ENV{STM32_TOOLCHAIN_PATH}")
    endif()

    if(_explicit_root)
      file(TO_CMAKE_PATH "${_explicit_root}" _explicit_root)
      if(EXISTS "${_explicit_root}/bin/arm-none-eabi-gcc${_vmxdeck_exe}")
        set(_resolved_root "${_explicit_root}")
      else()
        message(WARNING
          "STM32_TOOLCHAIN_PATH='${_explicit_root}' does not contain bin/arm-none-eabi-gcc${_vmxdeck_exe}; "
          "falling back to auto-discovery / FetchContent."
        )
      endif()
    endif()

    # 2. Check PATH.
    if(NOT _resolved_root)
      find_program(_vmxdeck_path_arm_gcc NAMES arm-none-eabi-gcc)
      if(_vmxdeck_path_arm_gcc)
        _vmxdeck_find_toolchain_root_from_gcc("${_vmxdeck_path_arm_gcc}" _resolved_root)
      endif()
      unset(_vmxdeck_path_arm_gcc CACHE)
    endif()

    # 3. Search standard OS installation locations.
    if(NOT _resolved_root)
      set(_search_globs "")
      if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
        list(APPEND _search_globs
          "/Applications/ArmGNUToolchain/*/arm-none-eabi/bin/arm-none-eabi-gcc"
          "/opt/homebrew/bin/arm-none-eabi-gcc"
          "/usr/local/bin/arm-none-eabi-gcc"
        )
      elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
        list(APPEND _search_globs
          "C:/Program Files (x86)/Arm GNU Toolchain */*/bin/arm-none-eabi-gcc.exe"
          "C:/Program Files/Arm GNU Toolchain */*/bin/arm-none-eabi-gcc.exe"
          "C:/Program Files (x86)/Arm GNU Toolchain */bin/arm-none-eabi-gcc.exe"
          "C:/Program Files/Arm GNU Toolchain */bin/arm-none-eabi-gcc.exe"
          "C:/Program Files (x86)/GNU Arm Embedded Toolchain/*/bin/arm-none-eabi-gcc.exe"
        )
      elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND _search_globs
          "/opt/arm-gnu-toolchain*/bin/arm-none-eabi-gcc"
        )
      endif()

      foreach(_pattern IN LISTS _search_globs)
        file(GLOB _matches "${_pattern}")
        if(_matches)
          list(SORT _matches ORDER DESCENDING)
          list(GET _matches 0 _first_gcc)
          _vmxdeck_find_toolchain_root_from_gcc("${_first_gcc}" _resolved_root)
          if(_resolved_root)
            break()
          endif()
        endif()
      endforeach()
    endif()
  endif()

  # 4. Fallback: fetch the official Arm GNU Toolchain archive via FetchContent.
  if(NOT _resolved_root)
    set(_vmxdeck_arm_ver "13.2.rel1")
    # CMAKE_HOST_SYSTEM_PROCESSOR is not populated until project() on Unix; fall back to `uname -m`.
    set(_host_arch "${CMAKE_HOST_SYSTEM_PROCESSOR}")
    if(NOT _host_arch AND NOT CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
      execute_process(
        COMMAND uname -m
        OUTPUT_VARIABLE _host_arch
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
      )
    endif()
    string(TOLOWER "${_host_arch}" _host_arch)

    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
      if(_host_arch MATCHES "^(aarch64|arm64)$")
        set(_arm_archive "arm-gnu-toolchain-${_vmxdeck_arm_ver}-aarch64-arm-none-eabi.tar.xz")
      elseif(_host_arch MATCHES "^(x86_64|amd64)$")
        set(_arm_archive "arm-gnu-toolchain-${_vmxdeck_arm_ver}-x86_64-arm-none-eabi.tar.xz")
      endif()
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
      if(_host_arch MATCHES "^(aarch64|arm64)$")
        set(_arm_archive "arm-gnu-toolchain-${_vmxdeck_arm_ver}-darwin-arm64-arm-none-eabi.tar.xz")
      elseif(_host_arch MATCHES "^(x86_64|amd64)$")
        set(_arm_archive "arm-gnu-toolchain-${_vmxdeck_arm_ver}-darwin-x86_64-arm-none-eabi.tar.xz")
      endif()
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
      set(_arm_archive "arm-gnu-toolchain-${_vmxdeck_arm_ver}-mingw-w64-i686-arm-none-eabi.zip")
    endif()

    if(NOT _arm_archive)
      message(FATAL_ERROR
        "arm-none-eabi-gcc not found locally and no prebuilt Arm GNU Toolchain archive is configured "
        "for host ${CMAKE_HOST_SYSTEM_NAME}/${_host_arch}. "
        "Install arm-none-eabi-gcc and set STM32_TOOLCHAIN_PATH."
      )
    endif()

    set(_arm_url "https://developer.arm.com/-/media/Files/downloads/gnu/${_vmxdeck_arm_ver}/binrel/${_arm_archive}")
    message(STATUS "Arm GNU Toolchain not found locally; fetching ${_arm_archive} via CMake FetchContent...")

    include(FetchContent)
    set(_vmxdeck_fc_ts_args "")
    if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.24")
      set(_vmxdeck_fc_ts_args DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    endif()

    FetchContent_Declare(
      arm_gnu_toolchain
      URL "${_arm_url}"
      ${_vmxdeck_fc_ts_args}
    )
    FetchContent_MakeAvailable(arm_gnu_toolchain)

    if(EXISTS "${arm_gnu_toolchain_SOURCE_DIR}/bin/arm-none-eabi-gcc${_vmxdeck_exe}")
      set(_resolved_root "${arm_gnu_toolchain_SOURCE_DIR}")
    else()
      file(GLOB _nested_gcc "${arm_gnu_toolchain_SOURCE_DIR}/*/bin/arm-none-eabi-gcc${_vmxdeck_exe}")
      if(_nested_gcc)
        list(GET _nested_gcc 0 _first_nested)
        _vmxdeck_find_toolchain_root_from_gcc("${_first_nested}" _resolved_root)
      endif()
    endif()

    if(NOT _resolved_root)
      message(FATAL_ERROR
        "Fetched Arm GNU Toolchain archive to '${arm_gnu_toolchain_SOURCE_DIR}', "
        "but bin/arm-none-eabi-gcc${_vmxdeck_exe} was not found."
      )
    endif()
  endif()

  file(TO_CMAKE_PATH "${_resolved_root}" _resolved_root)
  set(STM32_TOOLCHAIN_PATH "${_resolved_root}" CACHE PATH "Root directory of the Arm GNU Toolchain" FORCE)
  set(ENV{STM32_TOOLCHAIN_PATH} "${_resolved_root}")
  message(STATUS "Using Arm GNU Toolchain: ${STM32_TOOLCHAIN_PATH}")
endfunction()
