#!/bin/bash
#
# Builds Detroit Become Human from YOUR copy of the game. Nothing from the game is stored in this repository.
#
# Usage: scripts/build.sh [path/to/Detroit Become Human]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
die() { echo "error: $*" >&2; exit 1; }
step() { echo "==> [$1/5] $2"; }

GAME_FILE="DetroitBecomeHuman.exe"
# SHA-256 of the release this project is written against (Steam build 12158144). A modified DetroitBecomeHuman.exe is
# not used: the original is then looked for among the folder's other .exe files.
GAME_SHA256="ecf52321921387e683904e089082d76b973326fc093af14e524056715519c1cf"

find_game() {
    local candidate="$HOME/Library/Application Support/Steam/steamapps/common/Detroit Become Human"
    [[ -f "$candidate/$GAME_FILE" ]] && echo "$candidate"
    return 0
}
GAME="${1:-$(find_game)}"
[[ -n "$GAME" ]] || die "the game was not found. Pass the folder that contains $GAME_FILE"

step 1 "Checking requirements"
for tool in clang make python3 git; do
    command -v "$tool" >/dev/null 2>&1 || die "'$tool' was not found. Install them: xcode-select --install"
done
[[ "$(uname -m)" == "arm64" ]] || die "this build targets Apple Silicon Macs"

step 2 "Verifying your copy of the game"
[[ -f "$GAME/$GAME_FILE" ]] || die "$GAME/$GAME_FILE was not found"
ORIGINAL=""
for exe in "$GAME/$GAME_FILE" "$GAME"/*.exe; do
    [[ "$(shasum -a 256 "$exe" | awk '{print $1}')" == "$GAME_SHA256" ]] && ORIGINAL="$exe" && break
done
[[ -n "$ORIGINAL" ]] || die "no .exe in $GAME is the supported release (SHA-256 $GAME_SHA256)"

step 3 "Preparing the tools"
[[ -x "$ROOT/.venv/bin/python" ]] || python3 -m venv "$ROOT/.venv"
"$ROOT/.venv/bin/python" -m pip install --quiet --disable-pip-version-check \
    "capstone==5.0.6" "lief==0.16.6"
export PATH="$ROOT/.venv/bin:$PATH"

cd "$ROOT"
ln -sfn "$ORIGINAL" orig.exe
step 4 "Translating the game's code to C"
make -s gen PYTHON=.venv/bin/python

step 5 "Compiling and packaging"
make -s -j"$(sysctl -n hw.ncpu)" build PYTHON=.venv/bin/python
[[ -f build/kosmickrisp/libvulkan_kosmickrisp.dylib ]] || scripts/build_driver.sh
make -s package PYTHON=.venv/bin/python
# another graphics choice builds into a folder of its own, which the SDK names in MAKEFLAGS (BUILD=build-<name>)
build_folder=build
for flag in ${MAKEFLAGS:-}; do
    case "$flag" in
    BUILD=*) build_folder="${flag#BUILD=}" ;;
    esac
done
echo "Done: the app is in $build_folder/"
