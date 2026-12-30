#!/usr/bin/env python3
"""ci/neon_free.py [ROOT]: fails when CI or a release could depend on KDE neon's servers.

Every tracked file except Markdown is read, so whatever a required job, the release build or the
version step can reach is covered: workflows, scripts, Dockerfiles, CMake files, requirements.
Only .github/workflows/neon-live.yml may name a neon host, only it may use ci/neon-live.sh and
the archive's key, and it may start by schedule or by hand only. Standard library only.
"""

import re
import subprocess
import sys
from pathlib import Path

LIVE_WORKFLOW = ".github/workflows/neon-live.yml"
# The live workflow's own parts, and this check with its test, which have to name them.
LIVE_PARTS = {LIVE_WORKFLOW, "ci/neon-live.sh", "ci/neon_free.py", "tests/ci/test_neon_free.py"}
HOST = re.compile(r"neon\.kde\.org|kde\.org/(?:[\w./-]*/)?neon\b|\bkdeneon/", re.IGNORECASE)
PART = re.compile(r"neon-live|neon-archive-keyring")
LIVE_TRIGGERS = {"schedule", "workflow_dispatch"}


def triggers(workflow):
    """The events under a workflow's top-level `on:`, in block or inline form."""
    found = set()
    inside = False
    indent = None
    for line in workflow.splitlines():
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        start = re.match(r"""["']?on["']?:\s*(.*)$""", line)
        if start:
            inline = start[1].split(" #")[0]
            found.update(re.findall(r"\w+", inline))
            inside = True
        elif inside and line[0] not in " -":
            inside = False
        elif inside:
            depth = len(line) - len(line.lstrip())
            indent = depth if indent is None else indent
            if depth == indent:
                found.update(re.findall(r"\w+", line)[:1])
    return found


def problems(files):
    """What is wrong in `files`, a mapping of repository path to text."""
    out = []
    for path, text in sorted(files.items()):
        for number, line in enumerate(text.splitlines(), 1):
            if path != LIVE_WORKFLOW and HOST.search(line):
                out.append(f"{path}:{number}: names a KDE neon host: {line.strip()}")
            comment = line.lstrip().startswith("#")
            if path not in LIVE_PARTS and not comment and PART.search(line):
                out.append(f"{path}:{number}: uses a part of {LIVE_WORKFLOW}: {line.strip()}")
    if LIVE_WORKFLOW in files:
        events = triggers(files[LIVE_WORKFLOW])
        if not events or events - LIVE_TRIGGERS:
            out.append(f"{LIVE_WORKFLOW}: may start by {sorted(LIVE_TRIGGERS)} only, not {sorted(events)}")
    return out


def tracked(root):
    names = subprocess.run(
        ["git", "-C", str(root), "ls-files", "-z"], check=True, capture_output=True, text=True
    ).stdout.split("\0")
    return {
        name: (root / name).read_text(encoding="utf-8", errors="replace")
        for name in names
        if name and not name.lower().endswith(".md") and (root / name).is_file()
    }


def main(argv):
    root = Path(argv[1]) if len(argv) > 1 else Path(__file__).resolve().parent.parent
    files = tracked(root)
    if not any(name.startswith(".github/workflows/") for name in files):
        print(f"{root} has no tracked workflows: nothing was checked", file=sys.stderr)
        return 1
    found = problems(files)
    for problem in found:
        print(problem, file=sys.stderr)
    if not found:
        print(f"{len(files)} files checked: only {LIVE_WORKFLOW} can reach KDE neon")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
