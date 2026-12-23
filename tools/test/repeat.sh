#!/bin/bash
# Fresh starts to the first scene, one after another: repeat.sh <pictures> <run>[:<width>x<height>@<limit>] ...
# With a size and frame rate limit (0: 30 fps, 1: 60, 2: none), the game's GraphicOptions.JSON gets them for that run and is put back after it.
cd "$(dirname "$0")/../.." || exit 1
G="$HOME/Library/Application Support/detroit-become-human-recomp/game/GraphicOptions.JSON"
keep="$PWD/logs/GraphicOptions.before.json"; pictures=$1; shift
cp "$G" "$keep" || exit 1
trap 'cp "$keep" "$G"' EXIT
for item in "$@"; do
    run=${item%%:*}; cp "$keep" "$G"
    if [[ $item == *:* ]]; then
        size=${item#*:}; limit=${size#*@}; size=${size%@*}
        sed -i '' -e "s/_WIDTH\": [0-9]*/_WIDTH\": ${size%x*}/" -e "s/_HEIGHT\": [0-9]*/_HEIGHT\": ${size#*x}/" \
            -e "s/RATE_LIMIT\": [0-9]*/RATE_LIMIT\": $limit/" "$G"
    fi
    tools/test/story.sh "$run" "$pictures" 2>&1 | tail -4
    [[ -f logs/$run.pid ]] && kill "$(cat "logs/$run.pid")" 2>/dev/null; sleep 4
    echo "$run: lost $(grep -ac 'device lost' "logs/$run/game-live.log"), fps: $(grep -a '\[fps\]' "logs/$run/game-live.log" | awk '{printf "%s ", $3}')"
done
