#!/bin/bash
# Copies the installed game to the iOS app's Documents folder, file by file: files already there unchanged are
# skipped, so it can be run again. Usage: tools/ios/copy_game.sh <game folder>. DEVICE and IOS_BUNDLE_ID come from
# ios/signing.local. Without the "._" files, a PC's own pipeline cache and spare copies of the exe.
cd "$(dirname "$0")/../.."; source ios/signing.local
for file in "$1"/DetroitBecomeHuman.exe "$1"/*.dll "$1"/BigFile_PC.* "$1"/ShaderCache/{Main,Secondary}PipelineStates.bin "$1"/ShaderCache/ShaderCode.bin; do
    name="${file#"$1"/}"
    for try in 1 2 3 4 5; do
        start=$(date +%s)
        if xcrun devicectl device copy to --device "$DEVICE" --source "$file" --destination \
            "Documents/Detroit Become Human/$name" --domain-type appDataContainer \
            --domain-identifier "$IOS_BUNDLE_ID" --timeout 3000 >/tmp/detroit-copy.$$ 2>&1; then
            echo "$(date +%T) $(basename "$file") $(($(stat -f %z "$file") >> 20)) MB in $(($(date +%s) - start)) s"; break
        fi
        echo "$(date +%T) $(basename "$file") failed (try $try): $(grep -m1 -i error /tmp/detroit-copy.$$)"; sleep 5
    done
done
rm -f /tmp/detroit-copy.$$; echo "done"
