#!/bin/zsh
# build.sh - out/tb321fu-loginturn for the tablet: arm64e with 4 KiB pages, signed ad hoc; its code hash (printed) must be in the tablet's trust cache.
set -e; cd ${0:A:h}; mkdir -p out/test
F=(-Wall -Wextra -Werror -framework CoreGraphics -framework CoreFoundation -framework SystemConfiguration)
xcrun clang -arch "$(uname -m)" -mmacosx-version-min=26.0 -g -O1 -fsanitize=address,undefined $F test.c -o out/test/login-turn
S='{"DisplaySets":{"Configs":[{"DisplayConfig":[{"UUID":"x","Rotation":W}],"ConfigVersion":1}]},"Version":1}'
print -r -- ${S/W/270} | plutil -convert binary1 -o out/test/turned.plist -; print -r -- ${S/W/45} | plutil -convert xml1 -o out/test/odd.plist -; print nothing > out/test/broken.plist
out/test/login-turn out/test
xcrun clang -target arm64e-apple-macos14.0 -Os $F -Wl,-segalign,0x1000 -Wl,-dead_strip login-turn.c -o out/tb321fu-loginturn
codesign --force --sign - --pagesize 4096 --identifier org.unixnu.tb321fu.loginturn out/tb321fu-loginturn 2>/dev/null
codesign -dvvv out/tb321fu-loginturn 2>&1 | sed -n 's/^CDHash=//p'
