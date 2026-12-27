#!/bin/sh
# Asks the real services as the reader does, prints what they say, and draws it to build/live.png. Run tools/test.sh
# first. With a file it uses the settings in it, as the phone page saves them: sh tools/live.sh path/to/settings.json
file=$1; [ -n "$file" ] && file=$(cd "$(dirname "$file")" && pwd)/$(basename "$file")
cd "$(dirname "$0")/.." || exit 1
zig="uvx -q --from ziglang python -m ziglang"
if [ ! -f build/live.exe ] || [ -n "$(find test/host/live.cpp test/host/ask.h build/*.o -newer build/live.exe)" ]; then
  $zig c++ -std=c++20 -O1 -DDOORINK_MBTA=1 -I lib/Calendar -I .pio/libdeps/picco/ArduinoJson/src -o build/live.exe test/host/live.cpp \
    $(ls build/*.o | grep -v '/test.cpp.o\|/page.cpp.o') || exit 1
fi
./build/live.exe $file; result=$?
uv run -q --no-project --with pillow python -c "from PIL import Image; Image.open('build/live.pbm').save('build/live.png')"
exit $result
