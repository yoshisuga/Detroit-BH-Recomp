#!/bin/bash
# In a run of live.sh: script lines and screenshots in turn, as one picture: sheet.sh <run> <picture> <seconds between> <line or -> ...
cd "$(dirname "$0")/../.." || exit 1
run=$1; name=$2; pause=$3; shift 3; files=(); n=0
for line in "$@"; do
    [[ $line != - ]] && echo "$line" >> "logs/$run.script"
    sleep "$pause"; n=$((n + 1))
    tools/test/shot.sh "$run" "$name$n" || break
    sips -Z 640 "logs/$run/$name$n.png" > /dev/null; files+=("logs/$run/$name$n.png")
done
montage "${files[@]}" -tile 2x -geometry +4+4 "logs/$run/$name.png"
grep -E "device lost|NOT FIN" "$HOME/Library/Logs/DetroitBecomeHuman-recomp.log" | head -3
grep fps "$HOME/Library/Logs/DetroitBecomeHuman-recomp.log" | tail -1; tail -1 "logs/$run.mem"; pgrep -f "GreatCircle$" > /dev/null && echo "(Indy is running)"
