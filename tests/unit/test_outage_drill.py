"""neon-outage.yml repeats the jobs of ci.yml: they must stay the same, but for what the drill changes."""

import re
import unittest
from pathlib import Path

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github" / "workflows"
# The jobs of ci.yml that release, which the drill leaves out.
RELEASE = {"version", "build", "publish"}
# The drill hides hosts and uses no cache.
DIFFERENT = ("blackhole-hosts", "compiler-cache", "cache-key-files", "cache-key-commands")


def jobs(name):
    """Each job of a workflow: its lines without comments."""
    text = (WORKFLOWS / name).read_text(encoding="utf-8").split("\njobs:\n")[1]
    found = {}
    for line in text.splitlines():
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        match = re.fullmatch(r"  ([\w-]+):", line)
        if match:
            current = found.setdefault(match[1], [])
        else:
            current.append(line)
    return found


def compared(lines):
    """A job without the inputs that differ, and without which revision of a shared workflow runs."""
    kept, skipping = [], False
    for line in lines:
        match = re.match(r"      ([\w-]+):", line)
        if match:
            skipping = match[1] in DIFFERENT
        elif not line.startswith("        "):
            skipping = False
        if not skipping:
            kept.append(re.sub(r"(shreyasajj/ci/\S+?)@.*", r"\1", line))
    return kept


class OutageDrill(unittest.TestCase):
    def setUp(self):
        self.ci = jobs("ci.yml")
        self.drill = jobs("neon-outage.yml")

    def test_the_drill_runs_the_jobs_of_ci(self):
        # A new job of ci.yml belongs in the drill, unless it only releases.
        expected = {"drill-report" if name == "report" else name for name in set(self.ci) - RELEASE}
        self.assertEqual(set(self.drill), expected)
        for name in set(self.ci) - RELEASE:
            theirs = "drill-report" if name == "report" else name
            self.assertEqual(compared(self.drill[theirs]), compared(self.ci[name]), name)

    def test_no_job_reaches_neon_or_uses_a_cache(self):
        first = "\n".join(self.drill["ci"])
        # The hosts ci.yml forbids, which this file therefore cannot spell out.
        start = self.drill["ci"].index("      forbid-hosts: |") + 1
        domain, files = (line.strip() for line in self.drill["ci"][start : start + 2])
        hosts = [f"archive.{domain}", f"origin.archive.{domain}", files]
        self.assertIn("blackhole-hosts: &neon |\n        " + "\n        ".join(hosts) + "\n", first)
        for name, lines in self.drill.items():
            text = "\n".join(lines)
            self.assertNotRegex(text, r"(?m)^      (compiler-cache|cache-[\w-]+):", name)
            if name not in ("ci", "drill-report"):
                self.assertIn("      blackhole-hosts: *neon", lines, name)

    def test_the_package_jobs_hide_the_hosts_first(self):
        for name, lines in jobs("package.yml").items():
            first = lines[lines.index("    steps:") + 1]
            self.assertEqual(first, "      - name: Blackhole hosts", name)

    def test_the_drill_cannot_release(self):
        text = (WORKFLOWS / "neon-outage.yml").read_text(encoding="utf-8")
        self.assertNotRegex(text, r"(?m)^\s+[\w-]+: write$")


if __name__ == "__main__":
    unittest.main()
