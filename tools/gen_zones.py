"""Writes lib/dash/zones.cpp: today's clock rule for every time zone name, from the IANA time zone database.

Run with: uv run --no-project --with tzdata python tools/gen_zones.py
"""
import importlib.resources
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
data = importlib.resources.files("tzdata")
version = importlib.import_module("tzdata").IANA_VERSION
rules = {}
for name in (data / "zones").read_text().split():
    if "/" not in name and name != "UTC":
        continue
    raw = (data / "zoneinfo").joinpath(*name.split("/")).read_bytes()
    # A compiled zone ends with the rule for the years to come, on a line of its own.
    rule = raw.rstrip(b"\n").rsplit(b"\n", 1)[1].decode()
    if rule and raw.endswith(b"\n"):
        rules[name] = rule
rows = "\n".join(f'    {{"{n}", "{r}"}},' for n, r in sorted(rules.items()))
(ROOT / "lib/dash/zones.cpp").write_text(f"""// Made by tools/gen_zones.py from the IANA time zone database {version}. Do not edit.
#include <algorithm>
#include <cstring>

#include "util.h"

namespace dash {{
namespace {{
struct Zone {{ const char *name, *rule; }};
constexpr Zone kZones[] = {{
{rows}
}};
}}  // namespace

const char* clockRule(const std::string& zone) {{
  const auto z = std::lower_bound(std::begin(kZones), std::end(kZones), zone, [](const Zone& a, const std::string& b) {{ return a.name < b; }});
  return z != std::end(kZones) && zone == z->name ? z->rule : nullptr;
}}

}}  // namespace dash
""", encoding="utf-8", newline="\n")
print(len(rules), "zones,", len(set(rules.values())), "rules, database", version)
