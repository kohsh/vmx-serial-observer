# Targets (macOS, VSO_BUILD_APP_SDK; the macos-app preset):
# - vso_macos_app: "VSO Mixer.app" in ${CMAKE_BINARY_DIR}. Runs SwiftPM
#   (tools/macos/swift.sh build) on this package against the app SDK that
#   vso_app_core_sdk puts in ${CMAKE_BINARY_DIR}/app_sdk, then
#   tools/macos/bundle_app.sh to assemble and sign the bundle. SwiftPM keeps
#   its own build state in ${CMAKE_BINARY_DIR}/swift and rebuilds only what
#   changed, so the target runs on every build.
# - run_macos_app: builds the app, then opens it.
# - Test macOS.VsoKitTests: the package's swift-testing suites.

# ==== Options & Cache Variables ===============================================

set(VSO_MACOS_SIGN_IDENTITY "" CACHE STRING
  "Code-signing identity for VSO Mixer.app (\"-\" for ad hoc); empty: \$VSO_SIGN_IDENTITY, else \"VSO Local Signing\" if it exists, else ad hoc"
)

# ==== Sources =================================================================

set(vso_macos_package_dir "${CMAKE_CURRENT_SOURCE_DIR}")
set(vso_macos_sdk_dir "${CMAKE_BINARY_DIR}/app_sdk")
set(vso_macos_scratch_dir "${CMAKE_BINARY_DIR}/swift")
set(vso_macos_app_bundle "${CMAKE_BINARY_DIR}/VSO Mixer.app")
set(vso_macos_swift "${PROJECT_SOURCE_DIR}/tools/macos/swift.sh")
# Swift compiler warnings are errors, as in the C and C++ targets. (Not linker
# warnings: SwiftPM adds Xcode search paths that are missing when only the
# Command Line Tools are installed, and the linker warns about each.)
set(vso_macos_swift_flags -Xswiftc -warnings-as-errors)

# Package.swift finds the app SDK through VSO_APP_SDK.
set(vso_macos_swift_env ${CMAKE_COMMAND} -E env "VSO_APP_SDK=${vso_macos_sdk_dir}")
set(vso_macos_bundle_env ${CMAKE_COMMAND} -E env)
if (VSO_MACOS_SIGN_IDENTITY)
  list(APPEND vso_macos_bundle_env "VSO_SIGN_IDENTITY=${VSO_MACOS_SIGN_IDENTITY}")
endif()

# ==== Target Definition =======================================================

add_custom_target(vso_macos_app ALL
  COMMAND ${vso_macos_swift_env} ${vso_macos_swift} build -c release ${vso_macos_swift_flags}
    --package-path "${vso_macos_package_dir}" --scratch-path "${vso_macos_scratch_dir}"
  COMMAND ${vso_macos_bundle_env} "${PROJECT_SOURCE_DIR}/tools/macos/bundle_app.sh"
    "${vso_macos_scratch_dir}/release" "${vso_macos_sdk_dir}" "${vso_macos_app_bundle}" "${PROJECT_VERSION}"
  BYPRODUCTS "${vso_macos_app_bundle}/Contents/MacOS/VsoMenuBar"
  COMMENT "Building VSO Mixer.app (SwiftPM, then bundle and sign)"
  USES_TERMINAL
  VERBATIM
)
add_dependencies(vso_macos_app vso_app_core_sdk)

add_custom_target(run_macos_app
  COMMAND open "${vso_macos_app_bundle}"
  COMMENT "Opening VSO Mixer.app"
  VERBATIM
)
add_dependencies(run_macos_app vso_macos_app)

# ==== Tests / Install / Custom Commands =======================================

add_test(
  NAME macOS.VsoKitTests
  COMMAND ${vso_macos_swift_env} ${vso_macos_swift} test ${vso_macos_swift_flags}
    --package-path "${vso_macos_package_dir}" --scratch-path "${vso_macos_scratch_dir}"
)
set_tests_properties(macOS.VsoKitTests PROPERTIES
  LABELS "app"
  TIMEOUT 900
)
