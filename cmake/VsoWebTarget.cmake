# WebAssembly (Emscripten) toolchain selection for VSO_TARGET=web.
#
# The web target builds only the portable C libraries (wire_protocol,
# client_core) and the browser glue, for the web mixer client. It finds
# Emscripten's CMake toolchain file from, in order: EMSCRIPTEN_ROOT (cache or
# environment), an emsdk install ($EMSDK), or `emcc` on PATH (Homebrew and
# distro packages).

macro(vso_configure_web_toolchain)
  if(NOT CMAKE_TOOLCHAIN_FILE)
    set(_vso_em_root "${EMSCRIPTEN_ROOT}")
    if(NOT _vso_em_root AND DEFINED ENV{EMSCRIPTEN_ROOT})
      set(_vso_em_root "$ENV{EMSCRIPTEN_ROOT}")
    endif()
    if(NOT _vso_em_root AND DEFINED ENV{EMSDK})
      set(_vso_em_root "$ENV{EMSDK}/upstream/emscripten")
    endif()
    if(NOT _vso_em_root)
      find_program(_vso_emcc emcc)
      if(_vso_emcc)
        # Package managers install a wrapper script; em-config knows the
        # real root.
        execute_process(
          COMMAND em-config EMSCRIPTEN_ROOT
          OUTPUT_VARIABLE _vso_em_root
          OUTPUT_STRIP_TRAILING_WHITESPACE
          ERROR_QUIET
        )
      endif()
    endif()
    set(_vso_em_toolchain "${_vso_em_root}/cmake/Modules/Platform/Emscripten.cmake")
    if(NOT _vso_em_root OR NOT EXISTS "${_vso_em_toolchain}")
      message(FATAL_ERROR
        "VSO_TARGET=web needs Emscripten: install it (e.g. `brew install emscripten`, "
        "or emsdk) or set EMSCRIPTEN_ROOT.")
    endif()
    set(CMAKE_TOOLCHAIN_FILE "${_vso_em_toolchain}")
  endif()
  set(_vso_languages C CXX)
endmacro()
