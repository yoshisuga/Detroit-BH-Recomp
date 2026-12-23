#!/bin/bash
# One test run of the built app, in the background: run.sh <name> <seconds> [input script] [VAR=value ...]
# The Steam game folder is write-protected for it (sandbox), it can't reach web servers
# (the game signs in to its online service otherwise), its window stays behind, and it is stopped by its pid.
# Log and frames: logs/<name>/
cd "$(dirname "$0")/../.." || exit 1
name=$1; seconds=$2; script=${3:-1000:focus=1}; shift 3 2>/dev/null || shift $#
out="$PWD/logs/$name"; mkdir -p "$out"; rm -f "$out"/*.ppm "$out"/*.png "$out"/log.txt
app="$PWD/build/DetroitBecomeHuman.app/Contents/MacOS/DetroitBecomeHuman"
lib=build/test_background.dylib
[[ $lib -nt tools/test/background.m ]] || clang -dynamiclib -fobjc-arc -framework AppKit tools/test/background.m -o $lib
profile='(version 1)(allow default)(deny file-write* (subpath "/Volumes/Extreme SSD"))(deny network-outbound (remote tcp "*:443") (remote tcp "*:80") (remote udp "*:443"))'
# (env comes after sandbox-exec: macOS drops DYLD_ variables when it starts one of its own programs)
sandbox-exec -p "$profile" /usr/bin/env "$@" RT_LOGTIME=1 RT_INPUT_SCRIPT="${script//SHOT/$out}" \
    DYLD_INSERT_LIBRARIES="$PWD/$lib" "$app" > "$out/log.txt" 2>&1 &
child=$!
for ((i = 0; i < seconds * 2; i++)); do kill -0 $child 2>/dev/null || break; sleep 0.5; done
if kill -0 $child 2>/dev/null; then echo "still running after ${seconds}s: stopping pid $child"; kill $child; sleep 1; kill -9 $child 2>/dev/null
else wait $child; echo "exited by itself: status $?"; fi
for f in "$out"/*.ppm; do [[ -f $f ]] && sips -s format png "$f" --out "${f%.ppm}.png" >/dev/null 2>&1 && rm "$f"; done
cp "$HOME/Library/Logs/DetroitBecomeHuman-recomp.log" "$out/game.log"
ls "$out"
