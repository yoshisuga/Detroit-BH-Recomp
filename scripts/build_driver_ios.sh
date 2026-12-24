#!/bin/bash
# Builds KosmicKrisp for iOS (devices) with the framework's Mac and iOS patches and this project's, and stages it in
# build-ios/kosmickrisp, where `make package PLATFORM=ios BUILD=build-ios` finds it. The steps are those of
# framework/kosmickrisp/kosmickrisp.mk; the Mac's driver and its Mesa checkout aren't touched.
# Needs scripts/build_driver.sh to have run once (Mesa's sources).
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$PWD"
MIN=26.0
MESA=external/mesa-ios
TOOLS="$ROOT/external/kk-ios-host-tools"
INSTALL="$ROOT/external/kk-ios-install"
STAGE=build-ios/kosmickrisp
[[ -d external/mesa/.git ]] || { echo "error: run scripts/build_driver.sh first" >&2; exit 1; }
if [[ ! -d $MESA ]]; then
    git clone -q --no-checkout external/mesa $MESA
    git -C $MESA checkout -q "$(git -C external/mesa rev-parse HEAD)"
fi
patches="$(cd framework/kosmickrisp && pwd -P)"
# (from the clean sources each time: some patches change lines that an earlier one added)
git -C $MESA checkout -q -- .
git -C $MESA clean -fdq src
git -C $MESA apply "$patches"/patches/*.patch "$patches"/patches-ios/*.patch
for p in "$ROOT"/driver-patches/*.patch; do git -C $MESA apply "$p"; done
export PATH="$TOOLS/bin:/opt/homebrew/opt/llvm/bin:/opt/homebrew/opt/bison/bin:$ROOT/external/mesa-venv/bin:$PATH"
OPTIONS="--buildtype=release -Db_ndebug=true -Dplatforms=macos -Dvulkan-drivers=kosmickrisp -Dgallium-drivers=
         -Dopengl=false -Dzstd=disabled -Dglx=disabled -Degl=disabled -Dgbm=disabled"
# the compilers Mesa runs while it builds, for this Mac
(
    export SDKROOT="$(xcrun --sdk macosx --show-sdk-path)"
    [[ -f $MESA/build-host/build.ninja ]] || meson setup $MESA/build-host $MESA --prefix="$TOOLS" $OPTIONS --prefer-static \
        --pkg-config-path=/opt/homebrew/lib/pkgconfig:/opt/homebrew/share/pkgconfig \
        -Dinstall-mesa-clc=true -Dinstall-precomp-compiler=true
    ninja -C $MESA/build-host install
)
# the driver, for iOS
sed -e "s|@IOS_MIN@|$MIN|g" -e "s|@IOS_SDK@|$(xcrun --sdk iphoneos --show-sdk-path)|g" \
    framework/kosmickrisp/ios-arm64.cross.in > $MESA/ios-arm64.cross
[[ -f $MESA/build-ios/build.ninja ]] || meson setup $MESA/build-ios $MESA --cross-file $MESA/ios-arm64.cross \
    --prefix="$INSTALL" $OPTIONS -Dllvm=disabled -Dmesa-clc=system -Dprecomp-compiler=system -Dspirv-tools=disabled
ninja -C $MESA/build-ios install
rm -rf "$STAGE" && mkdir -p "$STAGE"
cp "$INSTALL/lib/libvulkan_kosmickrisp.dylib" "$STAGE/"
git -C $MESA log -1 --format='mesa %H (%cd), for iOS' > "$STAGE/VERSION"
cp $MESA/docs/license.rst "$STAGE/LICENSE-mesa.rst"
printf 'libvulkan_kosmickrisp.dylib: KosmicKrisp from Mesa (https://mesa3d.org), MIT license, see LICENSE-mesa.rst.\n' > "$STAGE/THIRD_PARTY.txt"
cat "$STAGE/VERSION"
