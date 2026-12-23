#!/bin/bash
# Runs the built app under lldb until it faults and prints the backtrace: debug.sh <seconds> [VAR=value ...]
cd "$(dirname "$0")/../.." || exit 1
seconds=$1; shift
profile='(version 1)(allow default)(deny file-write* (subpath "/Volumes/Extreme SSD"))'
vars=(-o "env RT_INPUT_SCRIPT=999000:esc" -o "env DYLD_INSERT_LIBRARIES=$PWD/build/test_background.dylib" -o "env RT_FIXED_LAYOUT=9")
for v in "$@"; do vars+=(-o "env $v"); done
[[ -f build/test_background.dylib ]] || exit 1
sandbox-exec -p "$profile" /usr/bin/lldb -b "${vars[@]}" -o "process handle SIGUSR1 SIGUSR2 -s false -p true -n false" \
  -o run -k "register read pc lr x0 x1 x8" -k "bt 25" -k "quit 1" build/DetroitBecomeHuman.app/Contents/MacOS/DetroitBecomeHuman > logs/lldb.txt 2>&1 &
child=$!
for ((i = 0; i < seconds * 2; i++)); do kill -0 $child 2>/dev/null || break; sleep 0.5; done
kill -0 $child 2>/dev/null && { echo "no fault in ${seconds}s"; pkill -P $child; kill $child; }
grep -vE "^\(lldb\) env" logs/lldb.txt | tail -${LINES_OUT:-45} | cut -c1-220
