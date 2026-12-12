# Targets:
# - vmxdeck_web_assets (`vmxdeck::web_assets`): the web mixer page
#   (src/web_client/page/) and the web client's .wasm module, embedded in
#   the host binary.
# - vmxdeck_web_client_inner (when VMXDECK_BUILD_WEB_CLIENT is on and Emscripten is
#   found): builds that .wasm in an inner Emscripten build of this source
#   tree, in ${CMAKE_BINARY_DIR}/web_client, before the page is embedded.
#   Otherwise the .wasm comes from VMXDECK_WEB_DIST_DIR (a `web` preset build);
#   without one, the page explains how to add it.

# ==== Options & Cache Variables ===============================================

set(VMXDECK_BUILD_WEB_CLIENT "AUTO" CACHE STRING
  "Build the web client's .wasm in an inner Emscripten build: AUTO (when Emscripten is found), ON, or OFF (use VMXDECK_WEB_DIST_DIR)"
)
set_property(CACHE VMXDECK_BUILD_WEB_CLIENT PROPERTY STRINGS AUTO ON OFF)
set(VMXDECK_WEB_DIST_DIR "${PROJECT_SOURCE_DIR}/build/web"
  CACHE PATH "Build directory of the web preset, holding vmxdeck_web_client.wasm (used when the .wasm is not built inside this build)"
)

# ==== Dependencies (FetchContent / find_package) ==============================

# The inner build needs Emscripten, and a generator it can use: the outer
# one if it is Ninja or Makefiles, else Ninja (Visual Studio cannot drive
# Emscripten).
set(vmxdeck_web_client_inner_toolchain "")
set(vmxdeck_web_client_inner_generator "")
if (NOT VMXDECK_BUILD_WEB_CLIENT STREQUAL "OFF")
  include("${PROJECT_SOURCE_DIR}/cmake/VmxDeckWebTarget.cmake")
  vmxdeck_find_emscripten_toolchain(vmxdeck_web_client_inner_toolchain)
  if (CMAKE_GENERATOR MATCHES "Ninja|Makefiles")
    set(vmxdeck_web_client_inner_generator "${CMAKE_GENERATOR}")
    set(vmxdeck_web_client_inner_make "${CMAKE_MAKE_PROGRAM}")
  else()
    find_program(VMXDECK_NINJA_EXECUTABLE ninja)
    if (VMXDECK_NINJA_EXECUTABLE)
      set(vmxdeck_web_client_inner_generator "Ninja")
      set(vmxdeck_web_client_inner_make "${VMXDECK_NINJA_EXECUTABLE}")
    endif()
  endif()
  if (NOT vmxdeck_web_client_inner_toolchain OR NOT vmxdeck_web_client_inner_generator)
    if (VMXDECK_BUILD_WEB_CLIENT STREQUAL "ON")
      message(FATAL_ERROR
        "VMXDECK_BUILD_WEB_CLIENT=ON needs Emscripten (brew install emscripten, or emsdk "
        "with EMSDK set) and a Ninja or Makefiles generator (or ninja on PATH).")
    endif()
    set(vmxdeck_web_client_inner_toolchain "")
  endif()
endif()

if (vmxdeck_web_client_inner_toolchain)
  set(vmxdeck_web_client_dir "${CMAKE_BINARY_DIR}/web_client")
  message(STATUS "Web mixer: building the web client's .wasm with Emscripten (${vmxdeck_web_client_dir})")
else()
  set(vmxdeck_web_client_dir "${VMXDECK_WEB_DIST_DIR}")
  message(STATUS "Web mixer: embedding the .wasm from ${vmxdeck_web_client_dir}, if built there")
endif()

# ==== Sources =================================================================

set(_page_dir "${PROJECT_SOURCE_DIR}/src/web_client/page")
set(_wasm "${vmxdeck_web_client_dir}/src/web_client/vmxdeck_web_client.wasm")
set(_data "${CMAKE_CURRENT_BINARY_DIR}/generated/web_assets_data.inc")

# "<url path>,<content type>,<file>" for each file served.
set(_files
  "/index.html,text/html,${_page_dir}/index.html"
  "/style.css,text/css,${_page_dir}/style.css"
  "/app.js,text/javascript,${_page_dir}/app.js"
  "/vmxdeck-client.mjs,text/javascript,${_page_dir}/vmxdeck-client.mjs"
  "/vmxdeck_web_client.wasm,application/wasm,${_wasm}"
)
string(REPLACE ";" "|" _files_arg "${_files}")

set(vmxdeck_web_assets_sources
  WebAssets.cpp
  include/vmxdeck/web_assets/WebAssets.h
)

# ==== Target Definition =======================================================

# Runs on every build (the .wasm may appear after configuring); the script
# rewrites the data file only when a file changed.
add_custom_target(vmxdeck_web_assets_data
  COMMAND ${CMAKE_COMMAND}
    "-DFILES=${_files_arg}"
    "-DOUTPUT=${_data}"
    -P "${PROJECT_SOURCE_DIR}/tools/cmake/embed_files.cmake"
  BYPRODUCTS "${_data}"
  COMMENT "Embedding the web mixer page"
  VERBATIM
)

if (vmxdeck_web_client_inner_toolchain)
  include(ExternalProject)
  # Runs on every build; the inner build rebuilds only what changed.
  ExternalProject_Add(vmxdeck_web_client_inner
    SOURCE_DIR "${PROJECT_SOURCE_DIR}"
    BINARY_DIR "${vmxdeck_web_client_dir}"
    CMAKE_GENERATOR "${vmxdeck_web_client_inner_generator}"
    CMAKE_ARGS
      "-DCMAKE_TOOLCHAIN_FILE=${vmxdeck_web_client_inner_toolchain}"
      "-DCMAKE_MAKE_PROGRAM=${vmxdeck_web_client_inner_make}"
      -DVMXDECK_TARGET=web
      -DCMAKE_BUILD_TYPE=Release
      -DVMXDECK_BUILD_TESTS=OFF
      # Nothing is installed, but naming the prefix keeps CMP0225 quiet.
      "-DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>"
      # As in the presets: CMake's own warnings are errors.
      -Werror=dev
      -Werror=deprecated
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target vmxdeck_web_client_wasm
    BUILD_ALWAYS TRUE
    BUILD_BYPRODUCTS "${_wasm}"
    INSTALL_COMMAND ""
    TEST_COMMAND ""
  )
  add_dependencies(vmxdeck_web_assets_data vmxdeck_web_client_inner)
endif()

add_library(vmxdeck_web_assets STATIC ${vmxdeck_web_assets_sources})
add_library(vmxdeck::web_assets ALIAS vmxdeck_web_assets)
add_dependencies(vmxdeck_web_assets vmxdeck_web_assets_data)

# ==== Include Directories =====================================================

target_include_directories(vmxdeck_web_assets
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated
)

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_web_assets
  PUBLIC vmxdeck::web_service
)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_web_assets PUBLIC cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_web_assets)
