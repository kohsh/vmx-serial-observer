#!/usr/bin/env bash
# Runs `swift <args>` for the macOS app package, choosing an SDK that the
# active toolchain can build SwiftUI against.
#
# The Command Line Tools for macOS 27 ship the macOS 27 SDK, whose SwiftUI
# needs the SwiftUIMacros compiler plugin, but not the plugin itself. When
# that plugin is missing, this picks the newest macOS 26 SDK instead (the
# app targets macOS 26, so nothing is lost). With Xcode it changes nothing.
#
# An inherited SDKROOT is not a choice: xcrun shims (such as the Command
# Line Tools' python3) export the default SDK to their children. To pick
# an SDK yourself, set VMXDECK_SWIFT_SDKROOT.
set -euo pipefail

if [[ -n "${VMXDECK_SWIFT_SDKROOT:-}" ]]; then
  export SDKROOT="$VMXDECK_SWIFT_SDKROOT"
else
  dev_dir="$(xcode-select -p 2>/dev/null || true)"
  plugins="$dev_dir/usr/lib/swift/host/plugins"
  [[ -d "$dev_dir/Toolchains/XcodeDefault.xctoolchain" ]] &&
    plugins="$dev_dir/Toolchains/XcodeDefault.xctoolchain/usr/lib/swift/host/plugins"
  if ! compgen -G "$plugins/libSwiftUIMacros*" >/dev/null; then
    sdk_root="$dev_dir/SDKs"
    [[ -d "$dev_dir/Platforms/MacOSX.platform/Developer/SDKs" ]] &&
      sdk_root="$dev_dir/Platforms/MacOSX.platform/Developer/SDKs"
    sdk="$(find "$sdk_root" -maxdepth 1 -type d -name 'MacOSX26.*.sdk' | sort -V | tail -1)"
    if [[ -n "$sdk" ]]; then
      export SDKROOT="$sdk"
      echo "swift.sh: no SwiftUIMacros plugin; building against $(basename "$sdk")" >&2
    fi
  fi
fi

exec swift "$@"
