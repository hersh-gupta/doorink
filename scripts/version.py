"""Count the builds: 0.1.4 becomes 0.1.5 when the firmware is built from code that has changed since 0.1.4.

lib/dash/version.h holds the version and a fingerprint of the code it was built from, so building the same code again,
or for another reader, keeps the number. Change the 0.1 by hand. The wiki shows the same version.
"""

import hashlib
import re
from pathlib import Path

Import("env")  # noqa: F821  (SCons)

ROOT = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
HEADER = ROOT / "lib/dash/version.h"


def fingerprint():
    files = [ROOT / "platformio.ini", ROOT / "partitions_picco.csv", ROOT / "web/phone.html"]
    for folder in ("lib", "src", "scripts", "freeink-sdk/libs"):
        files += [f for f in (ROOT / folder).rglob("*") if f.is_file() and f != HEADER and f.suffix != ".pyc"]
    names = sorted((f.relative_to(ROOT).as_posix(), f) for f in files)
    total = hashlib.sha256()
    for name, f in names:
        # Git may store the same text with other line endings on another computer.
        total.update(name.encode() + b"\0" + f.read_bytes().replace(b"\r\n", b"\n") + b"\0")
    return total.hexdigest()[:16]


if not env.IsCleanTarget() and not env.IsIntegrationDump():  # noqa: F821
    text = HEADER.read_text(encoding="utf-8")
    major, minor, build = re.search(r'"(\d+)\.(\d+)\.(\d+)"', text).groups()
    now = fingerprint()
    if f"code {now}" not in text:
        build = int(build) + 1
        text = re.sub(r'"[\d.]+"', f'"{major}.{minor}.{build}"', text)
        text = re.sub(r"code \w+", f"code {now}", text)
        HEADER.write_text(text, encoding="utf-8", newline="\n")
    print(f"Doorink {major}.{minor}.{build}")
