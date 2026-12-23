#!/bin/bash
# Looks for GPU hangs: hang.sh <run> <screenshots> [VAR=value ...]: the first scene, a screenshot every 2 s.
cd "$(dirname "$0")/../.." || exit 1
run=$1; count=$2; shift 2
L="$HOME/Library/Logs/DetroitBecomeHuman-recomp.log"
: > "logs/$run.script"
tools/test/run.sh "$run" $((40 + count * 2)) "@$PWD/logs/$run.script" RT_FPS=1 KK_HANG_DIR="$PWD/logs/$run" "$@" > "logs/$run.out" 2>&1 &
runner=$!
sleep 4; echo '0:focus=1' >> "logs/$run.script"; sleep 26
for ((i = 0; i < count; i++)); do echo "0:shot=$PWD/logs/$run/s$((i % 2)).ppm" >> "logs/$run.script"; sleep 2; grep -q "device lost" "$L" && break; done
sleep 4; pkill -P $runner; wait $runner
echo "$run: $(grep -c 'vulkan. screenshot' "logs/$run/game.log") screenshots, $(grep -c 'device lost' "logs/$run/game.log") errors"
