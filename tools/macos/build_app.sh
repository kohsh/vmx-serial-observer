#!/usr/bin/env bash
# Builds "VSO Mixer.app" into build/macos-app/ through the macos-app CMake
# preset, which builds the C++ app SDK, the Swift package and the signed
# bundle (see apps/macos/CMakeLists.txt). The same as:
#
#   cmake --preset macos-app && cmake --build --preset macos-app
#
# Usage: tools/macos/build_app.sh [--open]
#   --open   launch the app when it is built
#
# Signing: $VSO_SIGN_IDENTITY, else "VSO Local Signing" if it exists (see
# make_signing_cert.sh), else ad hoc.
set -euo pipefail

repo="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$repo"

cmake --preset macos-app >/dev/null
cmake --build --preset macos-app

if [[ "${1:-}" == "--open" ]]; then
  open "$repo/build/macos-app/VSO Mixer.app"
fi
