"""Turn the Archivo font and the weather icons into 1-bit bitmaps (lib/dash/assets.cpp).

Run with: uv run --with pillow --with resvg-py python tools/gen_assets.py
"""
import io
from pathlib import Path

import resvg_py
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
NUM = "0123456789:°-–+"
TEXT = "".join(map(chr, range(32, 127))) + "°–—…‘’“”·" + "".join(chr(c) for c in range(0xC0, 0x100))
# name, pixels per em, weight, characters
FONTS = [("N268", 268, 800, NUM), ("N162", 162, 800, NUM), ("N146", 146, 800, NUM), ("N132", 132, 800, NUM),
         ("N92", 92, 800, NUM), ("N68", 68, 800, NUM), ("N54", 54, 800, NUM),
         ("B66", 66, 800, TEXT), ("B48", 48, 800, TEXT), ("B42", 42, 800, TEXT), ("B34", 34, 800, TEXT),
         ("T34", 34, 600, TEXT), ("T28", 28, 600, TEXT)]

CLOUD = '<path d="M17 46h29a11 11 0 0 0 1-22 15 15 0 0 0-29-3A12.6 12.6 0 0 0 17 46z"/>'
UP = f'<g transform="translate(0 -8)">{CLOUD}</g>'
ICONS = {
    "sun": '<circle cx="32" cy="32" r="11"/><path d="M32 6v6M32 52v6M6 32h6M52 32h6M13.6 13.6l4.3 4.3M46.1 46.1l4.3 4.3M13.6 50.4l4.3-4.3M46.1 17.9l4.3-4.3"/>',
    "moon": '<path d="M46 38A20 20 0 1 1 27 13a16 16 0 0 0 19 25z"/>',
    "partly": '<path d="M44 6v5M58 12l-4 4M62 26h-3M31 11l3 4M54 22a10 10 0 0 0-17-6"/><g transform="translate(-3 9) scale(.95)">' + CLOUD + "</g>",
    "cloud": CLOUD,
    "fog": UP + '<path d="M12 49h40M20 58h24"/>',
    "drizzle": UP + '<path d="M22 47l-2 6M42 47l-2 6"/>',
    "rain": UP + '<path d="M20 46l-4 11M33 46l-4 11M46 46l-4 11"/>',
    "snow": UP + '<path d="M18 48v.1M32 48v.1M46 48v.1M25 57v.1M39 57v.1" stroke-width="7"/>',
    "storm": UP + '<path d="M34 42l-7 9h9l-6 9"/>',
}
SIZES = [94, 80, 56]

data = bytearray()


def pack(img):
    """Rows padded to whole bytes, most significant bit first, 1 = ink."""
    off = len(data)
    w, h = img.size
    px = img.load()
    for y in range(h):
        for x0 in range(0, w, 8):
            data.append(sum(0x80 >> i for i in range(8) if x0 + i < w and px[x0 + i, y] >= 128))
    return off


out = ['// Made by tools/gen_assets.py. Do not edit.', '#include "gfx.h"', "namespace dash {", "extern const uint8_t kBits[];", "extern const IconBits kIcons[];"]
for name, size, weight, chars in FONTS:
    font = ImageFont.truetype(str(ROOT / "assets/Archivo.ttf"), size)
    font.set_variation_by_axes([weight, 100])
    digit = max(round(font.getlength(d)) for d in "0123456789")
    cap = -font.getbbox("0" if chars is NUM else "H", anchor="ls")[1]
    rows = []
    for ch in sorted(set(chars)):
        x0, y0, x1, y1 = font.getbbox(ch, anchor="ls")
        adv = round(font.getlength(ch))
        w, h, off = max(0, x1 - x0), max(0, y1 - y0), 0
        if w and h:
            img = Image.new("L", (w, h))
            ImageDraw.Draw(img).text((-x0, -y0), ch, font=font, fill=255, anchor="ls")
            off = pack(img)
        if ch.isdigit():  # every digit takes the same width, so numbers do not jump about
            x0 += (digit - adv) // 2
            adv = digit
        rows.append(f"{{{ord(ch)},{w},{h},{x0},{y0},{adv},{off}}}")
    out.append(f"static const Glyph k{name}[] = {{{','.join(rows)}}};")
    out.append(f"const Font {name} = {{k{name}, {len(rows)}, {cap}}};")
rows = []
for name, body in ICONS.items():
    for size in SIZES:
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" viewBox="0 0 64 64" fill="none" '
               f'stroke="#000" stroke-width="5" stroke-linecap="round" stroke-linejoin="round">{body}</svg>')
        png = resvg_py.svg_to_bytes(svg_string=svg)
        img = Image.open(io.BytesIO(bytes(png))).convert("RGBA").getchannel("A")
        rows.append(f"{{{size},{pack(img)}}}")
out.append(f"const IconBits kIcons[] = {{{','.join(rows)}}};")
out.append(f"const uint8_t kBits[{len(data)}] = {{")
out += [",".join(map(str, data[i:i + 64])) + "," for i in range(0, len(data), 64)]
out += ["};", "}  // namespace dash", ""]
(ROOT / "lib/dash/assets.cpp").write_text("\n".join(out), encoding="utf-8", newline="\n")
print(len(data), "bytes of bitmaps")
