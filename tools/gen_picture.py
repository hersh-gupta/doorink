"""Turn assets/off.svg, the picture that stays while the reader is off, into lib/dash/picture.cpp.

Run with: uv run --with pillow --with resvg-py python tools/gen_picture.py
"""
import io
from pathlib import Path

import resvg_py
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
png = resvg_py.svg_to_bytes(svg_string=(ROOT / "assets/off.svg").read_text(encoding="utf-8"))
img = Image.open(io.BytesIO(bytes(png))).convert("L").point(lambda v: 255 if v >= 128 else 0).convert("1")
assert img.size == (800, 480)
data = img.tobytes()  # rows of 100 bytes, 1 = white, as the panel wants it
# Runs: a count and a value. Most of a drawing is blank.
runs, i = [], 0
while i < len(data):
    n = 1
    while n < 255 and i + n < len(data) and data[i + n] == data[i]:
        n += 1
    runs += [n, data[i]]
    i += n
out = ["// Made by tools/gen_picture.py. Do not edit.", '#include "gfx.h"', "namespace dash {",
       f"extern const uint32_t kPictureBytes = {len(runs)};", f"extern const uint8_t kPicture[{len(runs)}] = {{"]
out += [",".join(map(str, runs[k:k + 64])) + "," for k in range(0, len(runs), 64)]
out += ["};", "}  // namespace dash", ""]
(ROOT / "lib/dash/picture.cpp").write_text("\n".join(out), encoding="utf-8", newline="\n")
print(len(runs), "bytes")
