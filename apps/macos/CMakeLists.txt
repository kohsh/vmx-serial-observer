# Targets (macOS, VMXDECK_BUILD_APP_SDK; the macos-app preset):
# - vmxdeck_macos_app: "VMX Deck.app" in ${CMAKE_BINARY_DIR}. Runs SwiftPM
#   (tools/macos/swift.sh build) on this package against the app SDK that
#   vmxdeck_app_core_sdk puts in ${CMAKE_BINARY_DIR}/app_sdk, then
#   tools/macos/bundle_app.sh to assemble and sign the bundle. SwiftPM keeps
#   its own build state in ${CMAKE_BINARY_DIR}/swift and rebuilds only what
#   changed, so the target runs on every build.
# - run_macos_app: builds the app, then opens it.
# - Test macOS.VmxDeckKitTests: the package's swift-testing suites.

# ==== Options & Cache Variables ===============================================

set(VMXDECK_MACOS_SIGN_IDENTITY "" CACHE STRING
  "Code-signing identity for VMX Deck.app (\"-\" for ad hoc); empty: \$VMXDECK_SIGN_IDENTITY, else \"VSO Local Signing\" if it exists, else ad hoc"
)

# ==== Sources =================================================================

set(vmxdeck_macos_package_dir "${CMAKE_CURRENT_SOURCE_DIR}")
set(vmxdeck_macos_sdk_dir "${CMAKE_BINARY_DIR}/app_sdk")
set(vmxdeck_macos_scratch_dir "${CMAKE_BINARY_DIR}/swift")
set(vmxdeck_macos_app_bundle "${CMAKE_BINARY_DIR}/VMX Deck.app")
set(vmxdeck_macos_swift "${PROJECT_SOURCE_DIR}/tools/macos/swift.sh")
# Swift compiler warnings are errors, as in the C and C++ targets. (Not linker
# warnings: SwiftPM adds Xcode search paths that are missing when only the
# Command Line Tools are installed, and the linker warns about each.)
set(vmxdeck_macos_swift_flags -Xswiftc -warnings-as-errors)

# Package.swift finds the app SDK through VMXDECK_APP_SDK.
set(vmxdeck_macos_swift_env ${CMAKE_COMMAND} -E env "VMXDECK_APP_SDK=${vmxdeck_macos_sdk_dir}")
set(vmxdeck_macos_bundle_env ${CMAKE_COMMAND} -E env)
if (VMXDECK_MACOS_SIGN_IDENTITY)
  list(APPEND vmxdeck_macos_bundle_env "VMXDECK_SIGN_IDENTITY=${VMXDECK_MACOS_SIGN_IDENTITY}")
endif()

# ==== Target Definition =======================================================

add_custom_target(vmxdeck_macos_app ALL
  COMMAND ${vmxdeck_macos_swift_env} ${vmxdeck_macos_swift} build -c release ${vmxdeck_macos_swift_flags}
    --package-path "${vmxdeck_macos_package_dir}" --scratch-path "${vmxdeck_macos_scratch_dir}"
  COMMAND ${vmxdeck_macos_bundle_env} "${PROJECT_SOURCE_DIR}/tools/macos/bundle_app.sh"
    "${vmxdeck_macos_scratch_dir}/release" "${vmxdeck_macos_sdk_dir}" "${vmxdeck_macos_app_bundle}" "${PROJECT_VERSION}"
  BYPRODUCTS "${vmxdeck_macos_app_bundle}/Contents/MacOS/VmxDeckMenuBar"
  COMMENT "Building VMX Deck.app (SwiftPM, then bundle and sign)"
  USES_TERMINAL
  VERBATIM
)
add_dependencies(vmxdeck_macos_app vmxdeck_app_core_sdk)

add_custom_target(run_macos_app
  COMMAND open "${vmxdeck_macos_app_bundle}"
  COMMENT "Opening VMX Deck.app"
  VERBATIM
)
add_dependencies(run_macos_app vmxdeck_macos_app)

# ==== Tests / Install / Custom Commands =======================================

add_test(
  NAME macOS.VmxDeckKitTests
  COMMAND ${vmxdeck_macos_swift_env} ${vmxdeck_macos_swift} test ${vmxdeck_macos_swift_flags}
    --package-path "${vmxdeck_macos_package_dir}" --scratch-path "${vmxdeck_macos_scratch_dir}"
)
set_tests_properties(macOS.VmxDeckKitTests PROPERTIES
  LABELS "app"
  TIMEOUT 900
)
