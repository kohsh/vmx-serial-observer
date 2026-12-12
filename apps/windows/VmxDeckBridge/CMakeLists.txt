# Targets:
# - vmxdeck_bridge (Windows, VMXDECK_BUILD_APP_SDK, Visual Studio generator):
#   VmxDeckBridge.dll, a C++/CLI (/clr:netcore) assembly that hands
#   vmxdeck::app_core::AppCore to .NET as VmxDeck.Bridge.VmxDeckCore. It and the
#   Ijwhost.dll it needs land in ${CMAKE_BINARY_DIR}/app_sdk/bin, where the
#   C# projects in apps/windows reference them.

# ==== Dependencies (FetchContent / find_package) ==============================

# All dependencies are first-party targets.

# ==== Sources =================================================================

set(vmxdeck_bridge_sources
  Utf8.cpp
  Utf8.h
  VmxDeckCore.cpp
  VmxDeckCore.h
  VmxDeckTypes.h
)

set(vmxdeck_bridge_dir "${CMAKE_BINARY_DIR}/app_sdk/bin")

# ==== Target Definition =======================================================

add_library(vmxdeck_bridge SHARED ${vmxdeck_bridge_sources})
set_target_properties(vmxdeck_bridge PROPERTIES
  OUTPUT_NAME             VmxDeckBridge
  COMMON_LANGUAGE_RUNTIME netcore
  DOTNET_TARGET_FRAMEWORK net10.0
  # The generator expression stops Visual Studio adding a per-config folder.
  RUNTIME_OUTPUT_DIRECTORY "${vmxdeck_bridge_dir}$<0:>"
)

# ==== Include Directories =====================================================

# Only AppCore's public headers, through vmxdeck::app_core.

# ==== Link Libraries ==========================================================

target_link_libraries(vmxdeck_bridge PRIVATE vmxdeck::app_core)

# ==== Compile Features & Options ==============================================

target_compile_features(vmxdeck_bridge PRIVATE cxx_std_20)
vmxdeck_enable_strict_cxx_warnings(vmxdeck_bridge)
# C4679: C++/CLI cannot import .NET 7+ generic-math members (static abstract
# interface members) and says so for every type that has them; nothing here
# uses them.
target_compile_options(vmxdeck_bridge PRIVATE /wd4679)
