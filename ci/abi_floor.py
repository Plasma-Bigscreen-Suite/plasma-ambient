#!/usr/bin/env python3
"""ci/abi_floor.py QT PATH...: fails when a shipped program could not load on the oldest television.

Reads the symbol versions every ELF file under PATH needs (readelf). The floor is Ubuntu 24.04,
which the televisions are based on: glibc 2.39 and the libstdc++ of GCC 14; and QT, the version
the release is built with (such as 6.8.3). Qt's private API has no stable ABI and is refused.
Standard library only.
"""

import os
import re
import subprocess
import sys
from pathlib import Path

FLOOR = {"GLIBC": (2, 39), "GLIBCXX": (3, 4, 33), "CXXABI": (1, 3, 15)}
# Not a number: relative relocations, in every glibc since 2.36.
ALLOWED = {"GLIBC_ABI_DT_RELR"}


def needed(readelf):
    """The symbol versions in the "Version needs" section of `readelf --version-info`."""
    names = set()
    inside = False
    for line in readelf.splitlines():
        if line.startswith("Version "):
            inside = line.startswith("Version needs section")
        elif inside:
            names.update(re.findall(r"\bName: (\S+)", line))
    return names


def above(names, qt):
    """The versions in `names` the oldest television does not have."""
    floor = {**FLOOR, "Qt": tuple(int(part) for part in qt.split(".")[:2])}
    out = []
    for name in sorted(names - ALLOWED):
        family, _, version = name.partition("_")
        if family not in floor:
            continue
        if not re.fullmatch(r"\d+(\.\d+)*", version):
            out.append(name)  # Qt_6_PRIVATE_API, GLIBC_PRIVATE, or a kind not known here
        elif tuple(int(part) for part in version.split(".")) > floor[family]:
            out.append(name)
    return out


def elf_files(paths):
    for path in paths:
        for file in sorted(path.rglob("*")) if path.is_dir() else [path]:
            if file.is_file() and not file.is_symlink():
                with file.open("rb") as handle:
                    if handle.read(4) == b"\x7fELF":
                        yield file


def main(argv):
    if len(argv) < 3:
        print("usage: ci/abi_floor.py QT PATH...", file=sys.stderr)
        return 2
    checked = bad = 0
    for file in elf_files([Path(name) for name in argv[2:]]):
        names = needed(
            subprocess.run(
                ["readelf", "--version-info", "--wide", str(file)],
                check=True, capture_output=True, text=True, env={**os.environ, "LC_ALL": "C"},
            ).stdout
        )
        checked += 1
        if not names:
            print(f"{file}: no symbol versions found", file=sys.stderr)
            bad += 1
        for name in above(names, argv[1]):
            print(f"{file} needs {name}, which the oldest television does not have", file=sys.stderr)
            bad += 1
        print(f"{file}: {' '.join(sorted(names))}")
    if not checked:
        print("no programs found", file=sys.stderr)
        return 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
