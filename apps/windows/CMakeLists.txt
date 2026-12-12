# Targets (Windows, VSO_BUILD_APP_SDK, Visual Studio generator; the
# windows-app preset):
# - vso_bridge (VsoBridge/): the C++/CLI bridge the C# projects reference.
# - vso_windows_app: VSO Mixer, published by `dotnet publish` into
#   ${CMAKE_BINARY_DIR}/VsoMixer (self-contained, unpackaged). MSBuild keeps
#   its own build state and rebuilds only what changed, so the target runs
#   on every build.
# - run_windows_app: builds the app, then starts it (in the tray).
# - Tests Windows.VsoBridgeTests and Windows.VsoKitTests (`dotnet test`, the
#   xUnit suites), and Windows.Snapshot.Flyout / .Settings: the published app
#   renders each window on the mock mixer to a PNG in
#   ${CMAKE_BINARY_DIR}/snapshots, as a smoke test of the WinUI layer.

# ==== Options & Cache Variables ===============================================

# Where vso_bridge puts VsoBridge.dll, passed to MSBuild as VsoBridgeDir (the
# C# projects default to build/windows-app; this keeps any build dir working).
set(vso_windows_bridge_dir "${CMAKE_BINARY_DIR}/app_sdk/bin/")
set(vso_windows_app_dir "${CMAKE_BINARY_DIR}/VsoMixer")
set(vso_windows_snapshot_dir "${CMAKE_BINARY_DIR}/snapshots")

# ==== Dependencies (FetchContent / find_package) ==============================

find_program(VSO_DOTNET_EXECUTABLE dotnet)
if (NOT VSO_DOTNET_EXECUTABLE)
  message(WARNING
    "dotnet not found: building only VsoBridge.dll. Install the .NET 10 SDK "
    "to build and test the Windows app.")
endif()

# ==== Sources =================================================================

add_subdirectory(VsoBridge)

# Without dotnet the app target still exists (the windows-app build preset
# names it), but only to say what is missing.
if (NOT VSO_DOTNET_EXECUTABLE)
  add_custom_target(vso_windows_app ALL
    COMMAND ${CMAKE_COMMAND} -E echo "vso_windows_app: install the .NET 10 SDK, then configure again."
    COMMAND ${CMAKE_COMMAND} -E false
    VERBATIM
  )
  add_dependencies(vso_windows_app vso_bridge)
  return()
endif()

set(vso_windows_msbuild_args -c $<CONFIG> "-p:VsoBridgeDir=${vso_windows_bridge_dir}")

# ==== Target Definition =======================================================

add_custom_target(vso_windows_app ALL
  COMMAND "${VSO_DOTNET_EXECUTABLE}" publish "${CMAKE_CURRENT_SOURCE_DIR}/VsoMixer"
    ${vso_windows_msbuild_args} -p:Platform=x64 -o "${vso_windows_app_dir}"
  BYPRODUCTS "${vso_windows_app_dir}/VsoMixer.exe"
  COMMENT "Publishing VSO Mixer (dotnet publish)"
  VERBATIM
)
add_dependencies(vso_windows_app vso_bridge)

# `start` returns at once, so the build does not wait for the app to quit.
add_custom_target(run_windows_app
  COMMAND cmd /c start "" "${vso_windows_app_dir}/VsoMixer.exe"
  COMMENT "Starting VSO Mixer"
  VERBATIM
)
add_dependencies(run_windows_app vso_windows_app)

# ==== Tests / Install / Custom Commands =======================================

# `dotnet test` builds its project (and VsoKit) first; the two suites share
# build output, so they must not run at the same time.
foreach(suite VsoBridge VsoKit)
  add_test(
    NAME Windows.${suite}Tests
    COMMAND "${VSO_DOTNET_EXECUTABLE}" test "${CMAKE_CURRENT_SOURCE_DIR}/${suite}.Tests"
      ${vso_windows_msbuild_args} --logger "console;verbosity=normal"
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
      "-DEXE=${vso_windows_app_dir}/VsoMixer.exe"
      "-DFLAG=${flag}"
      "-DPNG=${vso_windows_snapshot_dir}/${png}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/run_snapshot.cmake"
  )
  # One app instance at a time (it is single-instance per user).
  set_tests_properties(Windows.Snapshot.${name} PROPERTIES
    LABELS "app"
    TIMEOUT 120
    RESOURCE_LOCK vso_mixer_app
  )
endforeach()
