"""Make the wiki in docs/ from the pages in wiki/.

    uv run --no-project --with markdown --with pillow --with fonttools --with brotli python tools/gen_docs.py

It stops when a link, a heading or a picture that a page points to is missing.
"""

import html
import json
import re
import shutil
import sys
from pathlib import Path

import markdown
from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
WIKI, DOCS = ROOT / "wiki", ROOT / "docs"
SITE = "https://hersh-gupta.github.io/doorink/"
CODE = "https://github.com/hersh-gupta/doorink"
VERSION = " ".join(re.findall(r'"(.+)"', (ROOT / "lib/dash/version.h").read_text(encoding="utf-8")))  # alpha 0.1.4
TAGLINE = "Your personal dashboard on a small e-ink reader by the door"
GROUPS = [
    ("Start", ["install", "setup", "update"]),
    ("Use it", ["screens", "buttons", "phone-page", "calendars", "battery", "troubleshooting"]),
    ("Where it works", ["weather", "transit", "readers"]),
    ("Behind it", ["privacy", "build", "credits"]),
]
ORDER = [p for _, pages in GROUPS for p in pages]


def fonts():
    out = DOCS / "fonts"
    out.mkdir(exist_ok=True)
    letters = [*range(0x20, 0x7F), *range(0xA0, 0x180), 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2026, 0x2190, 0x2192]
    for source, limits, codes, name in (("Archivo", {"wdth": 100, "wght": (400, 800)}, letters, "archivo"),
                                        ("PlaywriteTZ", {"wght": 400}, [ord(c) for c in "Doorink"], "name")):
        font = instancer.instantiateVariableFont(TTFont(ROOT / "assets" / f"{source}.ttf", recalcTimestamp=False), limits)
        options = subset.Options(layout_features=["*"], flavor="woff2")
        cut = subset.Subsetter(options)
        cut.populate(unicodes=codes)
        cut.subset(font)
        font.flavor = "woff2"
        font.save(out / f"{name}.woff2")


def text_of(fragment):
    return html.unescape(re.sub(r"\s+", " ", re.sub(r"<[^>]+>", " ", fragment))).strip()


def picture(match):
    alt, src, title = match["alt"], match["src"].removeprefix("../docs/"), match["title"] or ""
    if not (DOCS / src).exists():
        sys.exit(f"missing picture {src}")
    width, height = Image.open(DOCS / src).size
    return f'<img src="{src}" width="{width}" height="{height}" loading="lazy" alt="{alt}">', src, title


def body(name):
    source = (WIKI / f"{name}.md").read_text(encoding="utf-8")
    title, lead, rest = re.match(r"# ([^\n]+)\n\n([^\n]+)\n\n(.*)", source, re.S).groups()
    out = markdown.markdown(rest, extensions=["tables", "fenced_code", "toc", "sane_lists", "smarty"])
    # GitHub's own notes: > [!NOTE]
    out = re.sub(r"<blockquote>\s*<p>\[!(\w+)\]\s*(.*?)</blockquote>", lambda m: f'<div class="note {m[1].lower()}"><p>{m[2]}</div>', out, flags=re.S)
    image = r'<img alt="(?P<alt>[^"]*)" src="(?P<src>[^"]*)"(?: title="(?P<title>[^"]*)")? ?/?>'

    def figure(m):
        pictures = [picture(i) for i in re.finditer(image, m[1])]
        if "/phone-" in pictures[0][1]:
            return '<div class="phones">' + "".join(p[0] for p in pictures) + "</div>"
        img, src, title = pictures[0]
        kind = "reader" if "/reader-" in src else "shot"
        return f'<figure class="{kind}">{img}' + (f"<figcaption>{title}</figcaption>" if title else "") + "</figure>"

    out = re.sub(rf"<p>((?:\s*{re.sub(r'[(][?]P<[a-z]+>', '(?:', image)})+)\s*</p>", figure, out)
    out = re.sub(r"<table>.*?</table>", lambda m: f'<div class="table" tabindex="0" role="region" aria-label="Table">{m[0]}</div>', out, flags=re.S)
    out = re.sub(r"<thead>\s*<tr>(\s*<th[^>]*></th>)+\s*</tr>\s*</thead>", "", out)
    # Commands get a Copy button. What the screen answers does not.
    out = re.sub(r"<pre><code>(.*?)</code></pre>",
                 lambda m: f'<div class="code"{" data-copy" if re.match(r"(git|uv|sh|bash|pio|python|[.])", m[1]) else ""}><pre tabindex="0"><code>{m[1]}</code></pre></div>', out, flags=re.S)
    out = re.sub(r'href="([a-z-]+)\.md(#[^"]*)?"', lambda m: f'href="{m[1]}.html{m[2] or ""}"', out)
    return title, lead, out


ALT = {
    "reader-main": "Doorink on a small e-ink reader: two lines with minutes to go, the weather and the time",
    "reader-event": "The main screen, with an event beside the time",
    "reader-trouble": "The trouble screen: shuttle buses on one line, and two others",
    "reader-night": "The night screen: a large amber clock",
    "reader-calendar": "Six upcoming events from two calendars",
    "phone-settings": "The phone page: place, units and stops",
    "phone-stop": "Choosing a line at a stop on the phone page",
    "shot-cities": "Example screens for Boston, Seattle, Berlin and Paris",
}


def home_picture(match):
    name, kind = match[1], match[2]
    src = f"{name}.jpg" if name.startswith("shot-") else f"img/{name}.webp"
    width, height = Image.open(DOCS / src).size
    look = f' class="{kind}"' if kind else ""
    return f'<img src="{src}" width="{width}" height="{height}" loading="lazy" alt="{ALT[name]}"{look}>'


def sidebar(pages, current):
    items = ""
    for group, names in GROUPS:
        items += f"<h2>{group}</h2><ul>"
        for n in names:
            items += f'<li><a href="{n}.html"{" aria-current=page" if n == current else ""}>{pages[n][0]}{' <span class="tag">alpha</span>' if n == "install" else ""}</a></li>'
        items += "</ul>"
    return f"""<aside>
<div class="top"><a class="name" href="index.html"{' aria-current=page' if current == 'index' else ''}>Doorink</a><button class="icon theme" type="button" aria-label="Switch between light and dark"><svg viewBox="0 0 24 24" aria-hidden="true"><path class="moon" stroke="none" d="M20.500 14.300A8.700 8.700 0 0 1 9.700 3.500a8.700 8.700 0 1 0 10.800 10.800z"/><g class="sun"><circle cx="12" cy="12" r="3.800" stroke="none"/><path d="M12 2.500v2M12 19.500v2M2.500 12h2M19.500 12h2M5.300 5.300l1.400 1.400M17.300 17.300l1.400 1.400M5.300 18.700l1.400-1.400M17.300 6.700l1.400-1.400"/></g></svg></button><a class="icon" href="{CODE}" title="Code on GitHub" aria-label="Code on GitHub"><svg viewBox="0 0 16 16" aria-hidden="true"><path stroke="none" d="M8 0c4.420 0 8 3.580 8 8a8.013 8.013 0 0 1-5.450 7.590c-.4.08-.55-.17-.55-.38 0-.27.01-1.130.01-2.200 0-.75-.25-1.230-.54-1.480 1.780-.2 3.650-.88 3.650-3.950 0-.88-.31-1.590-.82-2.150.08-.2.36-1.020-.08-2.120 0 0-.67-.22-2.200.82-.64-.18-1.320-.27-2-.27-.68 0-1.360.09-2 .27-1.530-1.030-2.200-.82-2.200-.82-.44 1.100-.16 1.920-.08 2.120-.51.56-.82 1.280-.82 2.150 0 3.060 1.860 3.750 3.640 3.950-.23.2-.44.55-.51 1.070-.46.21-1.610.55-2.330-.66-.15-.24-.6-.83-1.230-.82-.67.01-.27.38.01.53.34.19.73.9.82 1.130.16.45.68 1.310 2.690.94 0 .67.01 1.300.01 1.490 0 .21-.15.45-.55.38A7.995 7.995 0 0 1 0 8c0-4.420 3.580-8 8-8Z"/></svg></a><button class="menu" type="button" aria-expanded="false" aria-controls="inside">Menu</button></div>
<div class="inside" id="inside"><input class="search" type="search" placeholder="Search" aria-label="Search the wiki" autocomplete="off">
<div class="results" aria-live="polite"></div>
<nav aria-label="Pages">{items}</nav></div>
</aside>"""


def page(name, title, about, content, pages, kind=""):
    url = SITE if name == "index" else f"{SITE}{name}.html"
    head = "Doorink" if name == "index" else f"{title} · Doorink"
    return f"""<!DOCTYPE html>
<!-- Made by tools/gen_docs.py. Change wiki/, not this file. -->
<html lang="en"{f' class="{kind}"' if kind else ''}>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>{head}</title>
<meta name="description" content="{html.escape(about)}">
<meta property="og:title" content="{head}">
<meta property="og:description" content="{html.escape(about)}">
<meta property="og:type" content="website">
<meta property="og:url" content="{url}">
<meta property="og:image" content="{SITE}shot-link.jpg">
<meta property="og:image:width" content="1280">
<meta property="og:image:height" content="640">
<meta property="og:image:alt" content="Doorink on a small e-ink reader">
<meta name="twitter:card" content="summary_large_image">
<link rel="icon" href="icon.svg">
<link rel="preload" href="fonts/archivo.woff2" as="font" type="font/woff2" crossorigin>
<link rel="stylesheet" href="style.css">
<script src="wiki.js"></script>
<script src="search.js" defer></script>
<body>
<a class="skip" href="#content">Skip to the page</a>
<div class="shell">
{sidebar(pages, name)}
<div class="page">
{content}
</div>
</div>
</body>
</html>
"""


def main():
    pages = {n: body(n) for n in ORDER}
    extra = {p.stem for p in WIKI.glob("*.md")} - set(ORDER)
    if extra:
        sys.exit(f"not in GROUPS: {extra}")
    index, made = [], {}
    for i, n in enumerate(ORDER):
        title, lead, out = pages[n]
        heads = re.findall(r'<h2 id="([^"]+)">(.*?)</h2>', out)
        parts = re.split(r'<h2 id="[^"]+">.*?</h2>', out)
        index.append([f"{n}.html", title, "", text_of(lead + " " + parts[0])])
        index += [[f"{n}.html#{a}", title, text_of(h), text_of(p)] for (a, h), p in zip(heads, parts[1:])]
        toc = ""
        if len(heads) > 1:
            toc = '<nav class="toc" aria-label="On this page"><h2>On this page</h2><ul>' + "".join(f'<li><a href="#{a}">{h}</a></li>' for a, h in heads) + "</ul></nav>"
        near = ""
        if i:
            near += f'<a href="{ORDER[i - 1]}.html"><small>Before</small>{pages[ORDER[i - 1]][0]}</a>'
        if i + 1 < len(ORDER):
            near += f'<a href="{ORDER[i + 1]}.html"><small>Next</small>{pages[ORDER[i + 1]][0]}</a>'
        content = f"""<main id="content">
<h1>{title}</h1>
<p class="lead">{lead}</p>
{out}
<nav class="next" aria-label="Nearby pages">{near}</nav>
<footer><a href="{CODE}/edit/main/wiki/{n}.md">Edit this page</a> · <a href="{CODE}">Code on GitHub</a></footer>
</main>
{toc}"""
        made[n] = page(n, title, lead, content, pages)

    topics = "".join(f"<section><h3>{g}</h3><ul>" + "".join(f'<li><a href="{n}.html">{pages[n][0]}</a><span>{pages[n][1]}</span></li>' for n in names) + "</ul></section>" for g, names in GROUPS)
    home = (WIKI / "site/home.html").read_text(encoding="utf-8")
    for key, value in (("tagline", TAGLINE.replace("e-ink", '<span style="white-space:nowrap">e-ink</span>')), ("code", CODE), ("version", VERSION), ("topics", topics)):
        home = home.replace("{{" + key + "}}", value)
    home = re.sub(r"\{\{img:([a-z-]+)(?::([a-z]+))?\}\}", home_picture, home)
    made["index"] = page("index", "Doorink", TAGLINE + ".", home, pages, "home")

    # Every link inside the wiki has to lead somewhere.
    ids = {n: set(re.findall(r'id="([^"]+)"', out)) for n, out in made.items()}
    for n, out in made.items():
        for target, anchor in re.findall(r'href="(?:([a-z-]+)\.html)?(?:#([^"]+))?"', out):
            target = target or n
            if target not in made or (anchor and anchor not in ids[target]):
                sys.exit(f"{n}: broken link to {target}#{anchor}")

    fonts()
    for old in DOCS.glob("*.html"):
        old.unlink()
    for n, out in made.items():
        (DOCS / f"{n}.html").write_text(out, encoding="utf-8", newline="\n")
    (DOCS / "search.js").write_text("window.WIKI=" + json.dumps(index, ensure_ascii=False, separators=(",", ":")) + ";\n", encoding="utf-8", newline="\n")
    for f in ("style.css", "wiki.js", "icon.svg"):
        shutil.copyfile(WIKI / "site" / f, DOCS / f)
    print(len(made), "pages,", len(index), "parts to search")


main()
