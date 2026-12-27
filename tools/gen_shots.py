"""Draw the pictures of Doorink on a reader, docs/shot-*.jpg and docs/img/reader-*.webp, from the example screens in build/.

    sh tools/test.sh
    uv run --no-project --with pillow --with numpy python tools/gen_shots.py

The reader is a drawing of a BOOX Picco from its listed size, 105.5 x 62 mm, with margins and corners
measured from a front view. It is not one of BOOX's pictures.
"""

from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
WALL = (np.array([241, 236, 228.0]), np.array([213, 205, 193.0]))
BROWN = (58, 50, 42)
CASE, CORNER = (105.5, 62), 5.2  # millimeters
SCREEN, SCREEN_CORNER = (5.5, 5.4, 85.3, 51.2), 1.45
# From, to, and whether on the upper edge. The switch is lavender.
KEYS = ((12.4, 19.4, True), (27.9, 48.0, True), (76.8, 82.0, False))
KEY = 0.6  # how far they stick out
PAD = 1  # empty room around the case for them


def rounded(size, box, radius, k=3):
    m = Image.new("L", (size[0] * k, size[1] * k))
    ImageDraw.Draw(m).rounded_rectangle([v * k for v in box], radius * k, fill=255)
    return m.resize(size, Image.LANCZOS)


def picture(a):
    return Image.fromarray(np.clip(a, 0, 255).astype("uint8"))


def reader(screen, s, light=1.0, amber=False):
    """The reader at s pixels per millimeter, with PAD around it. `light` is how bright the room is."""
    w, h = round(CASE[0] * s), round(CASE[1] * s)
    out = Image.new("RGBA", (w, h))
    room = np.array([1, 1, 1.0]) if light == 1 else np.array([1.0, 0.92, 0.84])
    down, across = np.linspace(0, 1, h)[:, None, None], np.linspace(0, 1, w)[None, :, None]
    metal = np.broadcast_to(238 - 50 * down, (h, w, 1)) * light * room
    out.paste(picture(metal), (0, 0), rounded((w, h), (0, 0, w - 1, h - 1), CORNER * s))
    e = 0.6 * s
    seam = tuple(round(v * light) for v in (118, 123, 126))
    out.paste(seam, (0, 0, w, h), rounded((w, h), (e, e, w - 1 - e, h - 1 - e), (CORNER - 0.6) * s))
    e = 0.78 * s
    face = (np.array([223, 227, 227.0]) - 9 * (0.6 * down + 0.4 * across)) * light * room
    out.paste(picture(face), (0, 0), rounded((w, h), (e, e, w - 1 - e, h - 1 - e), (CORNER - 0.78) * s))

    x, y, sw, sh = (round(v * s) for v in SCREEN)
    dots = Image.open(ROOT / "build" / f"{screen}.pbm").convert("L")
    dots = np.asarray(dots.resize((sw, sh), Image.LANCZOS), float)[:, :, None] / 255
    paper, ink = ([238, 190, 126.0], [40, 31, 23.0]) if amber else ([207, 210, 205.0], [40, 42, 44.0])
    if light < 1 and amber:
        paper, ink = [216, 150, 78.0], [24, 18, 14.0]
    a = np.array(ink) + (np.array(paper) - np.array(ink)) * dots
    # The screen lies a little below its frame, which throws a thin shadow on it.
    a *= 1 - 0.22 * np.exp(-np.arange(sh) / (0.35 * s))[:, None, None] - 0.10 * np.exp(-np.arange(sw) / (0.35 * s))[None, :, None]
    out.paste(picture(a), (x, y), rounded((sw, sh), (0, 0, sw - 1, sh - 1), SCREEN_CORNER * s))

    p = round(PAD * s)
    full = Image.new("RGBA", (w + 2 * p, h + 2 * p))
    for start, end, upper in KEYS:
        rim, body = ((112, 117, 121), (226, 230, 233)) if upper else ((104, 97, 138), (178, 172, 206))
        for inset, color in ((0, rim), (0.17, body)):
            # They go on under the case, so only the outer corners show.
            y1, y2 = (PAD - KEY + inset, PAD + 2) if upper else (PAD + CASE[1] - 2, PAD + CASE[1] + KEY - inset)
            box = [v * s for v in (PAD + start + inset, y1, PAD + end - inset, y2)]
            full.paste(tuple(round(v) for v in np.array(color) * light * room), (0, 0, *full.size), rounded(full.size, box, 0.35 * s))
    full.alpha_composite(out, (p, p))
    return full


def wall(w, h):
    t = (np.linspace(0, 1, w)[None, :] * 0.55 + np.linspace(0, 1, h)[:, None] * 0.45)[:, :, None]
    noise = np.random.default_rng(1).normal(0, 0.8, (h, w, 1))  # keeps the gradient from showing steps
    return picture(WALL[0] + (WALL[1] - WALL[0]) * t + noise)


def put(bg, r, x, y, s):
    """Put the reader on a wall, with the corner of its case at x, y."""
    x, y = x - round(PAD * s), y - round(PAD * s)
    for blur, drop, strength in ((2.6, 2.4, 0.28), (0.5, 0.5, 0.35)):
        m = Image.new("L", bg.size)
        m.paste(r.getchannel("A").point(lambda v: round(v * strength)), (x, round(y + drop * s)))
        bg.paste(BROWN, (0, 0, *bg.size), m.filter(ImageFilter.GaussianBlur(blur * s)))
    bg.paste(r, (x, y), r)


def font(size, weight, width=100, file="Archivo"):
    f = ImageFont.truetype(str(ROOT / "assets" / f"{file}.ttf"), size)
    values = {b"Weight": weight, b"Width": width}
    f.set_variation_by_axes([values.get(a["name"], a["default"]) for a in f.get_variation_axes()])
    return f


def save(im, name, width):
    im = im.convert("RGB").resize((width, round(im.height * width / im.width)), Image.LANCZOS)
    path = ROOT / "docs" / f"shot-{name}.jpg"
    im.save(path, quality=90, optimize=True, progressive=True, subsampling=0)
    print(path.name, im.size, path.stat().st_size // 1024, "KB")


def main_shot():
    bg, s, t = wall(2400, 1200), 13.2, 6.27
    put(bg, reader("main", s), 142, 178, s)
    put(bg, reader("trouble_shuttle", t), 1596, 178, t)
    put(bg, reader("night", t, amber=True), 1596, 178 + 818 - round(62 * t), t)
    save(bg, "main", 2000)


def night_shot():
    w, h, s = 2400, 1350, 13.4
    r = reader("night", s, light=0.34, amber=True)
    pad = round(PAD * s)
    x, shelf = (w - r.width) // 2 + pad, 1110
    y = shelf - round((CASE[1] + KEY) * s)
    rng = np.random.default_rng(2)
    yy, xx = np.mgrid[0:h, 0:w].astype(float)
    room = np.array([34, 32, 34.0]) * (1 - 0.35 * yy / h)[:, :, None]
    # A shelf of dark wood, with its front edge below.
    grain = np.asarray(picture(rng.normal(128, 60, (h, w // 40))).resize((w, h), Image.BICUBIC).filter(ImageFilter.GaussianBlur(1.2)), float) - 128
    wood = np.array([50, 36, 26.0]) + grain[:, :, None] * np.array([0.07, 0.05, 0.04])
    front = shelf + 70
    room = np.where((yy >= shelf)[:, :, None], wood, room)
    room = np.where((yy >= front)[:, :, None], wood * 0.55 * np.clip(1 - (yy - front) / 420, 0.25, 1)[:, :, None], room)
    # What little light there is comes from the screen.
    cx, cy = x + 48 * s, y + 31 * s
    glow = np.exp(-(((xx - cx) / 780) ** 2 + ((yy - cy) / 520) ** 2))
    amber = np.array([255, 178, 96.0])
    room += (glow * np.where(yy >= shelf, 0.17, 0.15))[:, :, None] * amber
    top = (yy >= shelf) & (yy < front)
    room += (top * np.exp(-((xx - cx) / 560) ** 2) * np.exp(-(yy - shelf) / 40) * 0.16)[:, :, None] * amber
    bg = picture(room + rng.normal(0, 1.1, (h, w, 1)))
    m = Image.new("L", bg.size)
    ImageDraw.Draw(m).rounded_rectangle((x + 40, shelf - 14, x + r.width - 2 * pad - 40, shelf + 12), 12, fill=190)
    bg.paste((8, 6, 5), (0, 0, w, h), m.filter(ImageFilter.GaussianBlur(9)))
    bg.paste(r, (x - pad, y - pad), r)
    # The lit digits bloom a little.
    lit = Image.new("RGB", bg.size)
    left, top, across, down = (round(v * s) for v in SCREEN)
    box = (x + left, y + top, x + left + across, y + top + down)
    lit.paste(bg.crop(box), box)
    lit = lit.filter(ImageFilter.GaussianBlur(26)).point(lambda v: round(v * 0.12))
    save(ImageChops.add(bg, lit), "night", 2000)


def cities_shot():
    cities = ("Boston", "Seattle", "Berlin", "Paris")
    s = 9.6
    w, h, gap, label = round(105.5 * s), round(62 * s), 110, 120
    bg = wall(2 * w + gap + 2 * 130, 2 * (h + label) + 90 + 60)
    d, f = ImageDraw.Draw(bg), font(58, 700)
    for i, city in enumerate(cities):
        x, y = 130 + i % 2 * (w + gap), 100 + i // 2 * (h + label + 30)
        put(bg, reader(f"city_{city.lower()}", s), x, y, s)
        d.text((x + w / 2, y + h + 72), city, font=f, fill=BROWN, anchor="mm")
    save(bg, "cities", 2000)


def buttons_shot():
    s, x, y = 11.6, 138, 190
    bg = wall(1500, 1100)
    put(bg, reader("main", s), x, y, s)
    d, f = ImageDraw.Draw(bg), font(58, 700)
    for (start, end, upper), name in zip(KEYS, ("Power", "Up / Down", "Side switch")):
        at = x + (start + end) / 2 * s
        edge, way = (y - KEY * s, -1) if upper else (y + (CASE[1] + KEY) * s, 1)
        d.line((at, edge + way * 12, at, edge + way * 52), fill=BROWN, width=5)
        d.text((at, edge + way * 90), name, font=f, fill=BROWN, anchor="mm")
    save(bg, "buttons", 1500)


def link_shot():
    # GitHub and most chat apps show links at 1280 x 640.
    bg, s = wall(2560, 1280), 13.0
    put(bg, reader("main", s), 1068, 237, s)
    d = ImageDraw.Draw(bg)
    # Its heaviest weight is thin for a small preview, so the outline is drawn a little thicker.
    ink = (24, 22, 20)
    d.text((120, 506), "Doorink", font=font(188, 400, file="PlaywriteTZ"), fill=ink, anchor="ls", stroke_width=3, stroke_fill=ink)
    for i, line in enumerate(("Your personal dashboard", "on a small e-ink reader", "by the door")):
        d.text((126, 640 + i * 84), line, font=font(66, 500), fill=BROWN, anchor="ls")
    save(bg, "link", 1280)


def single_shots():
    """One reader for each screen, with only its shadow behind it, for the wiki's pages."""
    screens = dict(main="main", event="wiki_event", sched="main_timetable", trouble="trouble_shuttle", night="night", calendar="wiki_calendar",
                   status="wiki_status", phone="phone", setup="setup", off="off", lost="lost_wifi", celsius="city_berlin")
    s = 10.4
    edge = 44 - round(PAD * s)
    (ROOT / "docs" / "img").mkdir(exist_ok=True)
    for name, screen in screens.items():
        r = reader(screen, s, amber=name == "night")
        size = (r.width + 2 * edge, r.height + 2 * edge)
        shade = np.zeros((size[1], size[0]))
        for blur, drop, strength in ((1.7, 1.5, 0.30), (0.4, 0.4, 0.35)):
            m = Image.new("L", size)
            m.paste(r.getchannel("A"), (edge, round(edge + drop * s)))
            shade = 1 - (1 - shade) * (1 - np.asarray(m.filter(ImageFilter.GaussianBlur(blur * s)), float) / 255 * strength)
        out = Image.merge("RGBA", [Image.new("L", size, v) for v in (40, 33, 26)] + [picture(shade * 255)])
        out.alpha_composite(r, (edge, edge))
        path = ROOT / "docs" / "img" / f"reader-{name}.webp"
        out.save(path, quality=88, method=6)
        print(path.name, out.size, path.stat().st_size // 1024, "KB")


if __name__ == "__main__":
    with ProcessPoolExecutor(4) as pool:
        for job in [pool.submit(shot) for shot in (single_shots, night_shot, cities_shot, main_shot, link_shot, buttons_shot)]:
            job.result()
