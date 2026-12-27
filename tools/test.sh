#!/bin/sh
# Builds and runs the PC tests, and turns the drawn screens into build/*.png. Needs uv.
# Only files that changed are compiled again, all at the same time.
cd "$(dirname "$0")/.." || exit 1
mkdir -p build
zig="uvx -q --from ziglang python -m ziglang"
pids=
deps=.pio/libdeps/picco
for f in lib/dash/*.cpp lib/Calendar/*.cpp test/host/test.cpp test/host/page.cpp $deps/QRCode/src/qrcode.c; do
  o=build/$(basename "$f").o
  if [ -f "$o" ] && [ -z "$(find "$f" lib/dash/*.h lib/Calendar/*.h -newer "$o")" ]; then continue; fi
  case $f in *.c) lang="cc -std=c11 -w" ;; *) lang="c++ -std=c++20 -Wall -Wextra" ;; esac
  $zig $lang -O1 -DDOORINK_MBTA=1 -I lib/Calendar -I $deps/ArduinoJson/src -I $deps/QRCode/src -c -o "$o" "$f" & pids="$pids $!"
done
for p in $pids; do wait "$p" || exit 1; done
# Zig on Windows sometimes trips over its own cache here and works on the next try.
rm -f build/test.exe build/page.exe
shared=$(ls build/*.o | grep -v '/test.cpp.o\|/page.cpp.o')
for name in test page; do
  (for try in 1 2 3; do $zig c++ -o build/$name.exe build/$name.cpp.o $shared && break; done) &
done
wait
[ -f build/test.exe ] && [ -f build/page.exe ] || exit 1
rm -f build/*.pbm build/*.png
./build/test.exe; result=$?
uv run -q --no-project --with pillow python -c "
from pathlib import Path
from PIL import Image
for p in Path('build').glob('*.pbm'): Image.open(p).save(p.with_suffix('.png'))"
exit $result
