#!/bin/bash
# A long test run that is driven while it runs: live.sh <name> <max seconds>, in the background. Append script lines
# ("0:shot=/path/a.ppm", "0:enter") to logs/<name>.script. Memory use is written to logs/<name>.mem, and the run is
# stopped at 40 GB.
cd "$(dirname "$0")/../.." || exit 1
: > "logs/$1.script"; : > "logs/$1.mem"
tools/test/run.sh "$1" "$2" "@$PWD/logs/$1.script" RT_FPS=1 KK_HANG_DIR="$PWD/logs/$1" > "logs/$1.out" 2>&1 &
runner=$!
sleep 3
game=$(pgrep -P "$runner" | head -1)
echo "$game" > "logs/$1.pid"
caffeinate -i -w "$game" &
while kill -0 "$runner" 2>/dev/null; do
    size=$(ps -o rss= -p "$game")
    [[ -n $size ]] && echo "$(date +%T) $((size / 1024)) MB" >> "logs/$1.mem"
    [[ ${size:-0} -gt 41943040 ]] && echo "too much memory: stopped" >> "logs/$1.mem" && kill "$game"
    sleep 10
done
