#!/bin/bash
# Builds KosmicKrisp (Mesa's Vulkan driver on Metal) for this project and stages it in build/kosmickrisp.
# The same steps as framework/kosmickrisp/kosmickrisp.mk, except that the Vulkan loader comes from a Vulkan SDK
# folder instead of /usr/local, and Mesa is pinned to a commit the framework's patches apply to.
# Needs: brew install llvm libclc spirv-llvm-translator spirv-tools bison ninja; meson.
# Usage: VULKAN_SDK_LIB=<folder with libvulkan.1.dylib> scripts/build_driver.sh
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$PWD"
MIN=26.0
MESA_COMMIT=c9ce420e39bc5d97d3e54ef54ec9603a45772bb2
VULKAN_SDK_LIB="${VULKAN_SDK_LIB:-$ROOT/../../VulkanSDK/1.3.290.0/macOS/lib}"
STAGE=build/kosmickrisp
if [[ ! -d external/mesa/.git ]]; then
    git init -q external/mesa
    git -C external/mesa fetch -q --depth 1 https://gitlab.freedesktop.org/mesa/mesa.git "$MESA_COMMIT"
    git -C external/mesa checkout -q FETCH_HEAD
fi
if [[ ! -x external/mesa-venv/bin/python ]]; then
    /opt/homebrew/bin/python3 -m venv external/mesa-venv
    external/mesa-venv/bin/pip install -q mako packaging pyyaml
fi
patches="$(cd framework/kosmickrisp/patches && pwd -P)"
# (from the clean sources each time: some patches change lines that an earlier one added)
git -C external/mesa checkout -q -- .
git -C external/mesa clean -fdq src
git -C external/mesa apply "$patches"/*.patch "$ROOT"/driver-patches/*.patch
export MACOSX_DEPLOYMENT_TARGET=$MIN
# Homebrew's clang defaults to the Command Line Tools' SDK, which can be too old for Metal 4
export SDKROOT="$(xcrun --sdk macosx --show-sdk-path)"
export PATH="/opt/homebrew/opt/llvm/bin:/opt/homebrew/opt/bison/bin:$ROOT/external/mesa-venv/bin:$PATH"
if [[ ! -f external/mesa/build/build.ninja ]]; then
    F=-mmacosx-version-min=$MIN
    meson setup external/mesa/build external/mesa --prefix="$ROOT/external/kk-install" --buildtype=release \
        -Db_ndebug=true -Dplatforms=macos -Dvulkan-drivers=kosmickrisp -Dgallium-drivers= -Dopengl=false \
        -Dzstd=disabled --prefer-static --pkg-config-path=/opt/homebrew/lib/pkgconfig:/opt/homebrew/share/pkgconfig \
        -Dc_args=$F -Dcpp_args=$F -Dobjc_args=$F -Dc_link_args=$F -Dcpp_link_args=$F -Dobjc_link_args=$F
fi
ninja -C external/mesa/build install
rm -rf "$STAGE"
mkdir -p "$STAGE/drirc.d"
cp external/kk-install/lib/libvulkan_kosmickrisp.dylib "$STAGE/"
cp -L "$VULKAN_SDK_LIB/libvulkan.1.dylib" "$STAGE/"
printf '{\n    "file_format_version": "1.0.1",\n    "ICD": { "library_path": "./libvulkan_kosmickrisp.dylib", "api_version": "1.4.0" }\n}\n' > "$STAGE/kosmickrisp_icd.json"
cp external/mesa/src/util/00-mesa-defaults.conf external/mesa/src/kosmickrisp/vulkan/00-kk-defaults.conf "$STAGE/drirc.d/"
git -C external/mesa log -1 --format='mesa %H (%cd)' > "$STAGE/VERSION"
cp external/mesa/docs/license.rst "$STAGE/LICENSE-mesa.rst"
printf 'libvulkan_kosmickrisp.dylib: KosmicKrisp from Mesa (https://mesa3d.org), MIT license.\nlibvulkan.1.dylib: the Khronos Vulkan loader, Apache-2.0 license.\n' > "$STAGE/THIRD_PARTY.txt"
cat "$STAGE/VERSION"
