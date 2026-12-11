# Targets:
# - vso_bridge (Windows, VSO_BUILD_APP_SDK, Visual Studio generator):
#   VsoBridge.dll, a C++/CLI (/clr:netcore) assembly that hands
#   vso::app_core::AppCore to .NET as Vso.Bridge.VsoCore. It and the
#   Ijwhost.dll it needs land in ${CMAKE_BINARY_DIR}/app_sdk/bin, where the
#   C# projects in apps/windows reference them.

# ==== Dependencies (FetchContent / find_package) ==============================

# All dependencies are first-party targets.

# ==== Sources =================================================================

set(vso_bridge_sources
  Utf8.cpp
  Utf8.h
  VsoCore.cpp
  VsoCore.h
  VsoTypes.h
)

set(vso_bridge_dir "${CMAKE_BINARY_DIR}/app_sdk/bin")

# ==== Target Definition =======================================================

add_library(vso_bridge SHARED ${vso_bridge_sources})
set_target_properties(vso_bridge PROPERTIES
  OUTPUT_NAME             VsoBridge
  COMMON_LANGUAGE_RUNTIME netcore
  DOTNET_TARGET_FRAMEWORK net10.0
  # The generator expression stops Visual Studio adding a per-config folder.
  RUNTIME_OUTPUT_DIRECTORY "${vso_bridge_dir}$<0:>"
)

# ==== Include Directories =====================================================

# Only AppCore's public headers, through vso::app_core.

# ==== Link Libraries ==========================================================

target_link_libraries(vso_bridge PRIVATE vso::app_core)

# ==== Compile Features & Options ==============================================

target_compile_features(vso_bridge PRIVATE cxx_std_20)
vso_enable_strict_cxx_warnings(vso_bridge)
# C4679: C++/CLI cannot import .NET 7+ generic-math members (static abstract
# interface members) and says so for every type that has them; nothing here
# uses them.
target_compile_options(vso_bridge PRIVATE /wd4679)
