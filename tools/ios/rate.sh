#!/bin/bash
# How fast the shader preparation goes on the device: rate.sh <run> [ENV=value ...] (about a minute; it goes on after)
cd "$(dirname "$0")/../.."; source ios/signing.local
run=$1; shift
position() {
    xcrun devicectl device copy from --device "$DEVICE" --domain-type appDataContainer --domain-identifier \
        "$IOS_BUNDLE_ID" --source Library/Caches/detroit-become-human-recomp/shaders-prepared.txt \
        --destination "logs/ios/$run/position.txt" >/dev/null 2>&1
    awk '{print $2 + $3}' "logs/ios/$run/position.txt"
}
tools/ios/try.sh "$run" 14 RT_LOGTIME=1 DETROIT_PREPARE_SHADERS=1 "$@" | grep -v '^[0-9]'
a=$(position); start=$(date +%s); sleep 32; b=$(position); seconds=$(($(date +%s) - start))
echo "$run: $a -> $b in $seconds s: $(echo "scale=1; ($b - $a) / $seconds" | bc) per second"
grep -E 'shaders\]|paused|lost' "logs/ios/$run/log.txt" | tail -3
