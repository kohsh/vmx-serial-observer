#!/usr/bin/env bash
# Builds "VSO Mixer.app" into build/macos-app/:
#   1. the C++ app SDK (macos-app preset: libvso_app_core.dylib + headers);
#   2. the Swift package in apps/macos, in release;
#   3. the bundle: Info.plist, the executable, the dylib in Frameworks;
#   4. code signing, with "VSO Local Signing" if it exists (see
#      make_signing_cert.sh), else ad hoc, or with $VSO_SIGN_IDENTITY.
#
# Usage: tools/macos/build_app.sh [--open]
#   --open   launch the app when it is built
set -euo pipefail

repo="$(cd "$(dirname "$0")/../.." && pwd)"
build="$repo/build/macos-app"
app="$build/VSO Mixer.app"

cmake --preset macos-app >/dev/null
cmake --build --preset macos-app --parallel

"$repo/tools/macos/swift.sh" build -c release --package-path "$repo/apps/macos"
bin_dir="$("$repo/tools/macos/swift.sh" build -c release --package-path "$repo/apps/macos" --show-bin-path)"

version="$(sed -n 's/^  VERSION \([0-9.]*\)$/\1/p' "$repo/CMakeLists.txt" | head -1)"
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Frameworks"
sed "s/@VERSION@/${version:-0.0.0}/g" "$repo/apps/macos/Resources/Info.plist" >"$app/Contents/Info.plist"
cp "$bin_dir/VsoMenuBar" "$app/Contents/MacOS/VsoMenuBar"
cp "$build/app_sdk/lib/libvso_app_core.dylib" "$app/Contents/Frameworks/"

# Load the dylib from the bundle, not from the build tree.
exe="$app/Contents/MacOS/VsoMenuBar"
install_name_tool -delete_rpath "$build/app_sdk/lib" "$exe" 2>/dev/null || true
install_name_tool -add_rpath "@executable_path/../Frameworks" "$exe"

identity="${VSO_SIGN_IDENTITY:-}"
if [[ -z "$identity" ]]; then
  if security find-certificate -c "VSO Local Signing" >/dev/null 2>&1; then
    identity="VSO Local Signing"
  else
    identity="-"
    echo "build_app.sh: signing ad hoc; run tools/macos/make_signing_cert.sh so the" >&2
    echo "  audio permission survives rebuilds." >&2
  fi
fi
codesign --force --sign "$identity" "$app/Contents/Frameworks/libvso_app_core.dylib"
codesign --force --sign "$identity" "$app"
codesign --verify --strict "$app"
echo "Built $app (signed: $identity)"

if [[ "${1:-}" == "--open" ]]; then
  open "$app"
fi
