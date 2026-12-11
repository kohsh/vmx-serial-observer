# Targets:
# - vso_web_assets (`vso::web_assets`): the web mixer page
#   (src/web_client/page/) and the web client's .wasm module, embedded in
#   the host binary. The .wasm comes from the `web` preset's build
#   (VSO_WEB_DIST_DIR); without it the page explains how to build it.

# ==== Options & Cache Variables ===============================================

set(VSO_WEB_DIST_DIR "${PROJECT_SOURCE_DIR}/build/web"
  CACHE PATH "Build directory of the web preset, holding vso_web_client.wasm"
)

# ==== Sources =================================================================

set(_page_dir "${PROJECT_SOURCE_DIR}/src/web_client/page")
set(_wasm "${VSO_WEB_DIST_DIR}/src/web_client/vso_web_client.wasm")
set(_data "${CMAKE_CURRENT_BINARY_DIR}/generated/web_assets_data.inc")

# "<url path>,<content type>,<file>" for each file served.
set(_files
  "/index.html,text/html,${_page_dir}/index.html"
  "/style.css,text/css,${_page_dir}/style.css"
  "/app.js,text/javascript,${_page_dir}/app.js"
  "/vso-client.mjs,text/javascript,${_page_dir}/vso-client.mjs"
  "/vso_web_client.wasm,application/wasm,${_wasm}"
)
string(REPLACE ";" "|" _files_arg "${_files}")

set(vso_web_assets_sources
  WebAssets.cpp
  include/vso/web_assets/WebAssets.h
)

# ==== Target Definition =======================================================

# Runs on every build (the .wasm may appear after configuring); the script
# rewrites the data file only when a file changed.
add_custom_target(vso_web_assets_data
  COMMAND ${CMAKE_COMMAND}
    "-DFILES=${_files_arg}"
    "-DOUTPUT=${_data}"
    -P "${PROJECT_SOURCE_DIR}/tools/cmake/embed_files.cmake"
  BYPRODUCTS "${_data}"
  COMMENT "Embedding the web mixer page"
  VERBATIM
)

add_library(vso_web_assets STATIC ${vso_web_assets_sources})
add_library(vso::web_assets ALIAS vso_web_assets)
add_dependencies(vso_web_assets vso_web_assets_data)

# ==== Include Directories =====================================================

target_include_directories(vso_web_assets
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated
)

# ==== Link Libraries ==========================================================

target_link_libraries(vso_web_assets
  PUBLIC vso::web_service
)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_web_assets PUBLIC cxx_std_20)
vso_enable_strict_cxx_warnings(vso_web_assets)
