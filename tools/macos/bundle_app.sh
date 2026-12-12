#!/usr/bin/env bash
# Assembles and signs "VMX Deck.app" from a SwiftPM build. CMake runs this
# as part of the vmxdeck_macos_app target (apps/macos/CMakeLists.txt), after
# `swift build`; it is not meant to be run by hand.
#
# Usage: bundle_app.sh <swift bin dir> <app sdk dir> <app path> <version>
#
# Signs with $VMXDECK_SIGN_IDENTITY if set ("-" for ad hoc), else with
# "VSO Local Signing" if that identity exists (see make_signing_cert.sh),
# else ad hoc.
set -euo pipefail

bin_dir="$1"
sdk_dir="$2"
app="$3"
version="$4"
repo="$(cd "$(dirname "$0")/../.." && pwd)"

rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Frameworks"
sed "s/@VERSION@/${version:-0.0.0}/g" "$repo/apps/macos/Resources/Info.plist" >"$app/Contents/Info.plist"
cp "$bin_dir/VmxDeckMenuBar" "$app/Contents/MacOS/VmxDeckMenuBar"
cp "$sdk_dir/lib/libvmxdeck_app_core.dylib" "$app/Contents/Frameworks/"

# Load the dylib from the bundle, not from the build tree.
exe="$app/Contents/MacOS/VmxDeckMenuBar"
install_name_tool -delete_rpath "$sdk_dir/lib" "$exe" 2>/dev/null || true
install_name_tool -add_rpath "@executable_path/../Frameworks" "$exe"

identity="${VMXDECK_SIGN_IDENTITY:-}"
if [[ -z "$identity" ]]; then
  if security find-certificate -c "VSO Local Signing" >/dev/null 2>&1; then
    identity="VSO Local Signing"
  else
    identity="-"
    echo "bundle_app.sh: signing ad hoc; run tools/macos/make_signing_cert.sh so the" >&2
    echo "  audio permission survives rebuilds." >&2
  fi
fi
codesign --force --sign "$identity" "$app/Contents/Frameworks/libvmxdeck_app_core.dylib"
codesign --force --sign "$identity" "$app"
codesign --verify --strict "$app"
echo "Built $app (signed: $identity)"
