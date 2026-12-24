#!/bin/bash
# Shows the on-screen controls in the iOS Simulator, checks every control and takes a screenshot:
# run.sh <simulator> <picture.png> <screenshot.png> [HOLD]   (HOLD: some controls held, for the picture)
cd "$(dirname "$0")/../../.." || exit 1
app=build-ios/preview/Preview.app; id=com.example.detroit-touch-preview
mkdir -p $app; cp "$2" $app/picture.png
xcrun -sdk iphonesimulator clang -target arm64-apple-ios26.0-simulator -fobjc-arc -DHOST_IOS -Isrc -x objective-c \
    tools/ios/touch_preview/main.m src/ios_touch.c -framework UIKit -framework Metal -framework GameController \
    -framework QuartzCore -framework CoreText -framework CoreGraphics -framework TouchController -Wno-undeclared-selector \
    -o $app/Preview || exit 1
cat > $app/Info.plist <<P
<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict><key>CFBundleIdentifier</key><string>$id</string>
<key>CFBundleExecutable</key><string>Preview</string><key>CFBundleName</key><string>Preview</string><key>CFBundleVersion</key><string>1</string>
<key>CFBundleShortVersionString</key><string>1</string><key>MinimumOSVersion</key><string>26.0</string><key>UILaunchScreen</key><dict/>
<key>UIDeviceFamily</key><array><integer>1</integer></array><key>UIStatusBarHidden</key><true/>
<key>UIApplicationSceneManifest</key><dict><key>UIApplicationSupportsMultipleScenes</key><false/></dict>
<key>UISupportedInterfaceOrientations</key><array><string>UIInterfaceOrientationLandscapeRight</string></array></dict></plist>
P
xcrun simctl install "$1" $app && : > build-ios/preview/out.txt
SIMCTL_CHILD_HOLD=$4 xcrun simctl launch --terminate-running-process --stdout="$PWD/build-ios/preview/out.txt" "$1" $id >/dev/null
for _ in $(seq 1 25); do grep -q '^done' build-ios/preview/out.txt && break; sleep 1; done
sleep 1; [ -n "$3" ] && xcrun simctl io "$1" screenshot "$3" >/dev/null 2>&1; cat build-ios/preview/out.txt
