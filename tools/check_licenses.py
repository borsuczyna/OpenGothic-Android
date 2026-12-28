#!/usr/bin/env python3
"""Checks the list of licenses that the launcher shows (android/launcher-assets/licenses).

Every library of the Gradle build (DEPENDENCIES in CMakeLists.txt) needs an entry in index.json, every entry needs its
fields in English and Polish and its files, and no text may lie there unused. The transitive libraries and the C++ ones
are not found by this script: look at them when a version changes.

    python tools/check_licenses.py [folder of the repository]
"""
import json
import re
import sys
from pathlib import Path

GROUPS = {"engine", "native", "java", "other"}


def main():
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent
    folder = root / "android" / "launcher-assets" / "licenses"
    components = json.loads((folder / "index.json").read_text(encoding="utf-8"))["components"]
    errors = []

    covered, used = set(), {"index.json"}
    for c in components:
        name = c.get("name")
        name = name if isinstance(name, str) else (name or {}).get("en", "?")
        for key in ("group", "name", "license", "copyright", "url", "files", "use"):
            if not c.get(key):
                errors.append(f"{name}: no '{key}'")
        if c.get("group") not in GROUPS:
            errors.append(f"{name}: unknown group {c.get('group')}")
        for key in ("name", "use", "note"):
            v = c.get(key)
            if isinstance(v, dict) and not (v.get("en") and v.get("pl")):
                errors.append(f"{name}: '{key}' needs both en and pl")
        for f in c.get("files", []):
            used.add(f)
            path = folder / f
            if not path.is_file() or path.stat().st_size < 100:
                errors.append(f"{name}: the text {f} is missing or empty")
        covered.update(c.get("gradle", []))

    cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
    wanted = set(re.findall(r'^\s*"([\w.\-]+:[\w.\-]+):[\w.\-]+(?:@\w+)?"', cmake, re.M))
    if not wanted:
        errors.append("no DEPENDENCIES found in CMakeLists.txt")
    errors += [f"{d}: in CMakeLists.txt, not in index.json" for d in sorted(wanted - covered)]
    errors += [f"{d}: in index.json, not in CMakeLists.txt" for d in sorted(covered - wanted)]
    errors += [f"{p.name}: used by no entry" for p in sorted(folder.iterdir()) if p.name not in used]

    for e in errors:
        print("ERROR", e)
    print(f"{len(components)} components, {len(wanted)} Gradle dependencies, {len(errors)} errors")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
