#!/bin/sh
# Asks the real services, exactly as the Picco will, and draws the result to build/live.png. Run tools/test.sh first.
# With a file of "label link" lines it reads those calendars too: sh tools/live.sh path/to/links.txt
links=$1; [ -n "$links" ] && links=$(cd "$(dirname "$links")" && pwd)/$(basename "$links")
cd "$(dirname "$0")/.." || exit 1
zig="uvx -q --from ziglang python -m ziglang"
mkdir -p build/live && $zig c++ -std=c++20 -O1 -I lib/Calendar -c -o build/live/live.o test/host/live.cpp || exit 1
$zig c++ -o build/live.exe build/live/live.o $(ls build/*.o | grep -v '/test.cpp.o\|/page.cpp.o') || exit 1
./build/live.exe urls | tr -d '\r' | while read -r name url; do
  curl -s -m 20 -A doorink -o "build/live_$name" -w "$name %{http_code} %{size_download} bytes\n" "$url"
done
n=0; labels=
if [ -n "$links" ]; then
  while read -r label url; do
    curl -s -m 40 -A doorink -o "build/live_cal$n" -w "calendar $label %{http_code} %{size_download} bytes\n" "$url"
    labels="$labels $label"; n=$((n + 1))
  done <<EOF
$(tr -d '\r' < "$links")
EOF
fi
./build/live.exe draw $labels
uv run -q --no-project --with pillow python -c "from PIL import Image; [Image.open(f'build/{n}.pbm').save(f'build/{n}.png') for n in ('live', 'live_calendar')]"
