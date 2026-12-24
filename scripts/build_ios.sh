#!/bin/bash
# Builds the iOS app (experimental) into build-ios/. Needs the Mac build (scripts/build.sh) and a paid Apple developer
# team: the game needs the Extended Virtual Addressing and Increased Memory Limit entitlements (ios/app.entitlements).
# ios/signing.local, not in git, has three lines: IOS_BUNDLE_ID=<bundle ID>, IOS_SIGN=<signing identity> and
# IOS_PROFILE=<.mobileprovision that allows the bundle ID, the entitlements and the device>.
# Packaging asks Steam on this Mac whether its account owns the game (Makefile, ios-owned).
set -euo pipefail
cd "$(dirname "$0")/.."
[[ -f ios/signing.local ]] || { echo "error: ios/signing.local is missing (see the top of this script)" >&2; exit 1; }
source ios/signing.local
[[ -f build-ios/kosmickrisp/libvulkan_kosmickrisp.dylib ]] || scripts/build_driver_ios.sh
settings=(PLATFORM=ios BUILD=build-ios IOS_MIN=26.0 PYTHON=.venv/bin/python)
make -s -j"$(sysctl -n hw.ncpu)" build "${settings[@]}"
# the profile's own entitlements (ID, team, debugging) and the project's
security cms -D -i "$IOS_PROFILE" 2>/dev/null | python3 -I -c '
import plistlib, sys
granted = plistlib.loads(sys.stdin.buffer.read())["Entitlements"]
names = ["application-identifier", "com.apple.developer.team-identifier", "get-task-allow"]
entitlements = {name: granted[name] for name in names if name in granted}
entitlements.update(plistlib.load(open("ios/app.entitlements", "rb")))
plistlib.dump(entitlements, open("build-ios/app.entitlements", "wb"))'
make -s package "${settings[@]}" BUNDLE_ID="$IOS_BUNDLE_ID" IOS_SIGN="$IOS_SIGN" IOS_PROFILE="$IOS_PROFILE" \
    IOS_ENTITLEMENTS=build-ios/app.entitlements
