#!/bin/bash
# Plays the opening by itself on the phone and fetches frames with purple flashes: flashes.sh <run> <seconds> [VAR=value ...]
# (a new story: back up the save first). Pictures: logs/ios/<run>/f and sheet.png (before, flash)
cd "$(dirname "$0")/../.."; source ios/signing.local
run=$1; seconds=$2; shift 2; out=logs/ios/$run
tools/ios/try.sh "$run" "$seconds" RT_LOGTIME=1 DETROIT_FLASHES="${FROM:-50}" "RT_INPUT_SCRIPT=30000:enter,7000:enter,7000:enter,7000:enter,7000:enter" "$@" | grep -v Launched
rm -rf "$out/f"; mkdir -p "$out/f"
grep ', saved' "$out/log.txt" | sort -k10,10nr -t' ' | cut -c1-140 | head -40
xcrun devicectl device copy from --device "$DEVICE" --domain-type appDataContainer --domain-identifier "$IOS_BUNDLE_ID" \
    --source Library/Caches/detroit-become-human-recomp/flashes --destination "$out/f" 2>&1 | grep -i error
grep -E '\[shown|\[hitch|lost' "$out/log.txt" | tail -5
