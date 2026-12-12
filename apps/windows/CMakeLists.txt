# Targets (Windows, VMXDECK_BUILD_APP_SDK, Visual Studio generator; the
# windows-app preset):
# - vmxdeck_bridge (VmxDeckBridge/): the C++/CLI bridge the C# projects reference.
# - vmxdeck_windows_app: VMX Deck, published by `dotnet publish` into
#   ${CMAKE_BINARY_DIR}/VmxDeckMixer (self-contained, unpackaged). MSBuild keeps
#   its own build state and rebuilds only what changed, so the target runs
#   on every build.
# - run_windows_app: builds the app, then starts it (in the tray).
# - Tests Windows.VmxDeckBridgeTests and Windows.VmxDeckKitTests (`dotnet test`, the
#   xUnit suites), and Windows.Snapshot.Flyout / .Settings: the published app
#   renders each window on the mock mixer to a PNG in
#   ${CMAKE_BINARY_DIR}/snapshots, as a smoke test of the WinUI layer.

# ==== Options & Cache Variables ===============================================

# Where vmxdeck_bridge puts VmxDeckBridge.dll, passed to MSBuild as VmxDeckBridgeDir (the
# C# projects default to build/windows-app; this keeps any build dir working).
set(vmxdeck_windows_bridge_dir "${CMAKE_BINARY_DIR}/app_sdk/bin/")
set(vmxdeck_windows_app_dir "${CMAKE_BINARY_DIR}/VmxDeckMixer")
set(vmxdeck_windows_snapshot_dir "${CMAKE_BINARY_DIR}/snapshots")

# ==== Dependencies (FetchContent / find_package) ==============================

find_program(VMXDECK_DOTNET_EXECUTABLE dotnet)
if (NOT VMXDECK_DOTNET_EXECUTABLE)
  message(WARNING
    "dotnet not found: building only VmxDeckBridge.dll. Install the .NET 10 SDK "
    "to build and test the Windows app.")
endif()

# ==== Sources =================================================================

add_subdirectory(VmxDeckBridge)

# Without dotnet the app target still exists (the windows-app build preset
# names it), but only to say what is missing.
if (NOT VMXDECK_DOTNET_EXECUTABLE)
  add_custom_target(vmxdeck_windows_app ALL
    COMMAND ${CMAKE_COMMAND} -E echo "vmxdeck_windows_app: install the .NET 10 SDK, then configure again."
    COMMAND ${CMAKE_COMMAND} -E false
    VERBATIM
  )
  add_dependencies(vmxdeck_windows_app vmxdeck_bridge)
  return()
endif()

set(vmxdeck_windows_msbuild_args -c $<CONFIG> "-p:VmxDeckBridgeDir=${vmxdeck_windows_bridge_dir}")

# ==== Target Definition =======================================================

add_custom_target(vmxdeck_windows_app ALL
  COMMAND "${VMXDECK_DOTNET_EXECUTABLE}" publish "${CMAKE_CURRENT_SOURCE_DIR}/VmxDeckMixer"
    ${vmxdeck_windows_msbuild_args} -p:Platform=x64 -o "${vmxdeck_windows_app_dir}"
  BYPRODUCTS "${vmxdeck_windows_app_dir}/VmxDeckMixer.exe"
  COMMENT "Publishing VMX Deck (dotnet publish)"
  VERBATIM
)
add_dependencies(vmxdeck_windows_app vmxdeck_bridge)

# `start` returns at once, so the build does not wait for the app to quit.
add_custom_target(run_windows_app
  COMMAND cmd /c start "" "${vmxdeck_windows_app_dir}/VmxDeckMixer.exe"
  COMMENT "Starting VMX Deck"
  VERBATIM
)
add_dependencies(run_windows_app vmxdeck_windows_app)

# ==== Tests / Install / Custom Commands =======================================

# `dotnet test` builds its project (and VmxDeckKit) first; the two suites share
# build output, so they must not run at the same time.
foreach(suite VmxDeckBridge VmxDeckKit)
  add_test(
    NAME Windows.${suite}Tests
    COMMAND "${VMXDECK_DOTNET_EXECUTABLE}" test "${CMAKE_CURRENT_SOURCE_DIR}/${suite}.Tests"
      ${vmxdeck_windows_msbuild_args} --logger "console;verbosity=normal"
  )
  set_tests_properties(Windows.${suite}Tests PROPERTIES
    LABELS "app"
    TIMEOUT 900
    RESOURCE_LOCK dotnet
  )
endforeach()

foreach(shot "Flyout;--snapshot;flyout.png" "Settings;--snapshot-settings;settings.png")
  list(GET shot 0 name)
  list(GET shot 1 flag)
  list(GET shot 2 png)
  add_test(
    NAME Windows.Snapshot.${name}
    COMMAND ${CMAKE_COMMAND}
      "-DEXE=${vmxdeck_windows_app_dir}/VmxDeckMixer.exe"
      "-DFLAG=${flag}"
      "-DPNG=${vmxdeck_windows_snapshot_dir}/${png}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/run_snapshot.cmake"
  )
  # One app instance at a time (it is single-instance per user).
  set_tests_properties(Windows.Snapshot.${name} PROPERTIES
    LABELS "app"
    TIMEOUT 120
    RESOURCE_LOCK vmxdeck_mixer_app
  )
endforeach()
