# WebAssembly (Emscripten) toolchain selection.
#
# VMXDECK_TARGET=web builds only the portable C libraries (wire_protocol,
# client_core) and the browser glue, for the web mixer client. Host builds
# use the same lookup to build that client in an inner build (see
# src/web_assets/CMakeLists.txt). Emscripten's CMake toolchain file is found
# from, in order: EMSCRIPTEN_ROOT (cache or environment), an emsdk install
# ($EMSDK), or `emcc` on PATH (Homebrew and distro packages).

# Sets <out_var> to Emscripten's toolchain file, or to "" if none is found.
function(vmxdeck_find_emscripten_toolchain out_var)
  set(_vmxdeck_em_root "${EMSCRIPTEN_ROOT}")
  if(NOT _vmxdeck_em_root AND DEFINED ENV{EMSCRIPTEN_ROOT})
    set(_vmxdeck_em_root "$ENV{EMSCRIPTEN_ROOT}")
  endif()
  if(NOT _vmxdeck_em_root AND DEFINED ENV{EMSDK})
    set(_vmxdeck_em_root "$ENV{EMSDK}/upstream/emscripten")
  endif()
  if(NOT _vmxdeck_em_root)
    find_program(VMXDECK_EMCC_EXECUTABLE emcc)
    find_program(VMXDECK_EM_CONFIG_EXECUTABLE em-config)
    if(VMXDECK_EMCC_EXECUTABLE AND VMXDECK_EM_CONFIG_EXECUTABLE)
      # Package managers install a wrapper script; em-config knows the
      # real root.
      execute_process(
        COMMAND "${VMXDECK_EM_CONFIG_EXECUTABLE}" EMSCRIPTEN_ROOT
        OUTPUT_VARIABLE _vmxdeck_em_root
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
      )
    endif()
  endif()
  set(_vmxdeck_em_toolchain "${_vmxdeck_em_root}/cmake/Modules/Platform/Emscripten.cmake")
  if(_vmxdeck_em_root AND EXISTS "${_vmxdeck_em_toolchain}")
    set(${out_var} "${_vmxdeck_em_toolchain}" PARENT_SCOPE)
  else()
    set(${out_var} "" PARENT_SCOPE)
  endif()
endfunction()

macro(vmxdeck_configure_web_toolchain)
  if(NOT CMAKE_TOOLCHAIN_FILE)
    vmxdeck_find_emscripten_toolchain(_vmxdeck_em_toolchain)
    if(NOT _vmxdeck_em_toolchain)
      message(FATAL_ERROR
        "VMXDECK_TARGET=web needs Emscripten: install it (e.g. `brew install emscripten`, "
        "or emsdk) or set EMSCRIPTEN_ROOT.")
    endif()
    set(CMAKE_TOOLCHAIN_FILE "${_vmxdeck_em_toolchain}")
  endif()
  set(_vmxdeck_languages C CXX)
endmacro()
