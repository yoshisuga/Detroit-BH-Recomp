#!/bin/bash
# A start without any logging or test switches, to the first scene: plain.sh <run>. Only what a test in the background
# needs is added: the window stays behind the others, keys come from a script, the Steam folder is write-protected and
# web servers are out of reach. Pictures: logs/<run>/
cd "$(dirname "$0")/../.." || exit 1
out="$PWD/logs/$1"; mkdir -p "$out"
tools/test/wait_gpu.sh 3000 || exit 1
script="4000:focus=1,28000:shot=$out/a.ppm,500:enter,6000:enter,7000:enter,7000:enter,12000:shot=$out/b.ppm,25000:shot=$out/c.ppm,8000:13*2500,4000:shot=$out/d.ppm"
profile='(version 1)(allow default)(deny file-write* (subpath "/Volumes/Extreme SSD"))(deny network-outbound (remote tcp "*:443") (remote tcp "*:80") (remote udp "*:443"))'
sandbox-exec -p "$profile" /usr/bin/env RT_INPUT_SCRIPT="$script" DYLD_INSERT_LIBRARIES="$PWD/build/test_background.dylib" \
    build/DetroitBecomeHuman.app/Contents/MacOS/DetroitBecomeHuman > "$out/log.txt" 2>&1 &
game=$!
for ((i = 0; i < 115; i++)); do kill -0 $game 2>/dev/null || { echo "$1: ended after $i s"; break; }; sleep 1; done
kill $game 2>/dev/null; sleep 1
for f in "$out"/*.ppm; do sips -s format png "$f" --out "${f%.ppm}.png" > /dev/null && rm "$f"; done
cp "$HOME/Library/Logs/DetroitBecomeHuman-recomp.log" "$out/game.log"
echo "$1: device lost $(grep -ac 'device lost' "$out/game.log")"; ls "$out"
