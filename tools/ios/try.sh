#!/bin/bash
# Starts the installed iOS app, waits, and fetches its log. Usage: tools/ios/try.sh <run> <seconds> [ENV=value ...]
# DEVICE is the device's UDID; the bundle ID comes from ios/signing.local. The device has to be unlocked.
cd "$(dirname "$0")/../.."; source ios/signing.local
run="$1"; seconds="$2"; shift 2; out="logs/ios/$run"; mkdir -p "$out"
env_json=$(python3 -I -c 'import json,sys; print(json.dumps(dict(a.split("=",1) for a in sys.argv[1:])))' "RT_FPS=1" "$@")
fetch() {
    xcrun devicectl device copy from --device "$DEVICE" --domain-type appDataContainer --domain-identifier \
        "$IOS_BUNDLE_ID" --source Library/Logs/DetroitBecomeHuman-recomp.log --destination "$out/log.txt" 2>&1 |
        grep -iE 'error|reason'
}
# iOS sometimes has memory of its own where the game's fixed addresses are: then it is started again
for try in 1 2 3 4 5 6; do
    xcrun devicectl device process launch --device "$DEVICE" --terminate-existing --environment-variables "$env_json" \
        "$IOS_BUNDLE_ID" 2>&1 | grep -iE 'launched|error|reason'
    sleep 4; fetch
    grep -qE 'cannot map|is not free' "$out/log.txt" || break
    echo "addresses taken: start $((try + 1))"
done
sleep "$seconds"
fetch
# (a folding iPhone has two displays: the one in use)
display=$(xcrun devicectl device info displays --device "$DEVICE" 2>/dev/null |
    awk '/active: true/{on=1} on && /uniqueId:/{print $NF; exit} /active: false/{on=0}')
xcrun devicectl device capture screenshot --device "$DEVICE" ${display:+--display-unique-id "$display"} --destination "$out/screen.png" 2>&1 | grep -iE 'error|reason'
xcrun devicectl device info processes --device "$DEVICE" 2>/dev/null | grep -i detroit || echo "(not running any more)"
