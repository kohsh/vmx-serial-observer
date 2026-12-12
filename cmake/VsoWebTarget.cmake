# WebAssembly (Emscripten) toolchain selection.
#
# VSO_TARGET=web builds only the portable C libraries (wire_protocol,
# client_core) and the browser glue, for the web mixer client. Host builds
# use the same lookup to build that client in an inner build (see
# src/web_assets/CMakeLists.txt). Emscripten's CMake toolchain file is found
# from, in order: EMSCRIPTEN_ROOT (cache or environment), an emsdk install
# ($EMSDK), or `emcc` on PATH (Homebrew and distro packages).

# Sets <out_var> to Emscripten's toolchain file, or to "" if none is found.
function(vso_find_emscripten_toolchain out_var)
  set(_vso_em_root "${EMSCRIPTEN_ROOT}")
  if(NOT _vso_em_root AND DEFINED ENV{EMSCRIPTEN_ROOT})
    set(_vso_em_root "$ENV{EMSCRIPTEN_ROOT}")
  endif()
  if(NOT _vso_em_root AND DEFINED ENV{EMSDK})
    set(_vso_em_root "$ENV{EMSDK}/upstream/emscripten")
  endif()
  if(NOT _vso_em_root)
    find_program(VSO_EMCC_EXECUTABLE emcc)
    find_program(VSO_EM_CONFIG_EXECUTABLE em-config)
    if(VSO_EMCC_EXECUTABLE AND VSO_EM_CONFIG_EXECUTABLE)
      # Package managers install a wrapper script; em-config knows the
      # real root.
      execute_process(
        COMMAND "${VSO_EM_CONFIG_EXECUTABLE}" EMSCRIPTEN_ROOT
        OUTPUT_VARIABLE _vso_em_root
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
      )
    endif()
  endif()
  set(_vso_em_toolchain "${_vso_em_root}/cmake/Modules/Platform/Emscripten.cmake")
  if(_vso_em_root AND EXISTS "${_vso_em_toolchain}")
    set(${out_var} "${_vso_em_toolchain}" PARENT_SCOPE)
  else()
    set(${out_var} "" PARENT_SCOPE)
  endif()
endfunction()

macro(vso_configure_web_toolchain)
  if(NOT CMAKE_TOOLCHAIN_FILE)
    vso_find_emscripten_toolchain(_vso_em_toolchain)
    if(NOT _vso_em_toolchain)
      message(FATAL_ERROR
        "VSO_TARGET=web needs Emscripten: install it (e.g. `brew install emscripten`, "
        "or emsdk) or set EMSCRIPTEN_ROOT.")
    endif()
    set(CMAKE_TOOLCHAIN_FILE "${_vso_em_toolchain}")
  endif()
  set(_vso_languages C CXX)
endmacro()
