#!/bin/bash
# Waits (at most <seconds>, default 600) until no other recomp test uses the GPU: two games at once can end in
# "device lost" (GPU timeout) for either.
for ((i = 0; i < ${1:-600}; i++)); do
    pgrep -f "GreatCircle$" > /dev/null || { sleep 2; pgrep -f "GreatCircle$" > /dev/null || exit 0; }
    sleep 1
done
echo "still busy"; exit 1
