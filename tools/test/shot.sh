#!/bin/bash
# In a run of live.sh: sends script lines and takes a screenshot (1200 pixels wide): shot.sh <run> <picture> [line ...]
cd "$(dirname "$0")/../.." || exit 1
run=$1; out="$PWD/logs/$1/$2"; shift 2
for line in "$@"; do echo "$line" >> "logs/$run.script"; done
echo "0:shot=$out.ppm" >> "logs/$run.script"
for ((i = 0; i < 60; i++)); do
    sleep 0.5
    [[ -f $out.ppm && $(stat -f %z "$out.ppm") -gt 1000000 ]] && sleep 0.5 && sips -Z 1200 -s format png "$out.ppm" --out "$out.png" > /dev/null && rm "$out.ppm" && exit 0
done
echo "no screenshot"; exit 1
