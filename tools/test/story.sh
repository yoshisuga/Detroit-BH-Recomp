#!/bin/bash
# A new game up to the first scene and on, a picture every 5 s: story.sh <run> <pictures>. Waits for a free GPU first and
# writes down when another recomp test is running. (m1 to m4: the screens where Enter is pressed.)
cd "$(dirname "$0")/../.." || exit 1
run=$1; L="$HOME/Library/Logs/DetroitBecomeHuman-recomp.log"
tools/test/wait_gpu.sh 3000 || exit 1
tools/test/live.sh "$run" $((90 + $2 * 6)) & live=$!
sleep 4; echo '0:focus=1' >> "logs/$run.script"; sleep 32
for i in 1 2 3 4; do tools/test/shot.sh "$run" "m$i"; echo "0:enter" >> "logs/$run.script"; sleep 7; done
for ((i = 1; i <= $2; i++)); do
    tools/test/shot.sh "$run" "$(printf 't%03d' $i)" > /dev/null; sleep 4
    pgrep -f "GreatCircle$" > /dev/null && echo "$i: Indy is running"
    grep -q "device lost" "$L" && { echo "device lost at picture $i"; break; }
    kill -0 "$(cat "logs/$run.pid")" 2>/dev/null || { echo "ended at picture $i"; break; }
done
cp "$L" "logs/$run/game-live.log"
echo "$run done"
