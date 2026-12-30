"""ci/neon_free.py: a mention of a neon host anywhere CI can reach is caught."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "ci"))
import neon_free  # noqa: E402

LIVE = "on:\n  schedule:\n    - cron: '1 2 * * 1'\n  workflow_dispatch:\njobs:\n  a:\n    push: x\n"
# In two parts, so this file passes the check it tests.
DOMAIN = "neon." + "kde.org"


class Problems(unittest.TestCase):
    def test_a_host_is_caught_in_every_kind_of_file(self):
        for host in (
            f"http://archive.{DOMAIN}/user",
            f"https://origin.archive.{DOMAIN}/public.key",
            "https://files.kde.org/" + "neon/images",
            "FROM invent-registry.kde.org/" + "neon/docker-images/plasma:user",
            "FROM kde" + "neon/plasma:user",
        ):
            for path in (".github/workflows/ci.yml", "ci/setup.sh", "tests/tv/Dockerfile", "ci/sdk.txt"):
                with self.subTest(host=host, path=path):
                    found = neon_free.problems({path: f"first\n{host}\n"})
                    self.assertEqual(len(found), 1, found)
                    self.assertIn(f"{path}:2: names a KDE neon host", found[0])

    def test_words_that_only_look_like_it_pass(self):
        text = "timelineOnly\n# KDE neon sets this for every session\nhttps://github.com/KDE/kwin\n"
        self.assertEqual(neon_free.problems({"src/a.cpp": text}), [])

    def test_the_live_workflow_may_name_the_host_but_its_script_may_not(self):
        host = f"https://archive.{DOMAIN}/user\n"
        self.assertEqual(neon_free.problems({neon_free.LIVE_WORKFLOW: LIVE + host}), [])
        self.assertEqual(len(neon_free.problems({"ci/neon-live.sh": host})), 1)

    def test_nothing_else_may_use_the_live_parts(self):
        for line in ("run: sh ci/neon-live.sh setup", "uses: ./.github/workflows/neon-live.yml"):
            self.assertEqual(len(neon_free.problems({".github/workflows/ci.yml": line})), 1)
        self.assertEqual(neon_free.problems({".github/workflows/ci.yml": "  # see neon-live.yml"}), [])

    def test_the_live_workflow_may_not_run_for_pull_requests(self):
        for events in ("on: pull_request\n", "on: [schedule, push]\n", "on:\n  workflow_call:\n", "",
                       "on:\n  schedule:\n    - cron: x\n  pull_request:\n    branches: [main]\n"):
            with self.subTest(events=events):
                self.assertEqual(len(neon_free.problems({neon_free.LIVE_WORKFLOW: events})), 1)


class Command(unittest.TestCase):
    def run_in(self, files):
        with tempfile.TemporaryDirectory() as folder:
            subprocess.run(["git", "init", "-q", folder], check=True)
            for name, text in files.items():
                path = Path(folder, name)
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text, encoding="utf-8")
            subprocess.run(["git", "-C", folder, "add", "-A"], check=True)
            return subprocess.run(
                [sys.executable, str(ROOT / "ci/neon_free.py"), folder], capture_output=True, text=True
            )

    def test_a_repository_with_the_host_fails(self):
        done = self.run_in({".github/workflows/ci.yml": "on: push\n", "ci/x.sh": f"curl archive.{DOMAIN}\n"})
        self.assertEqual(done.returncode, 1)
        self.assertIn("ci/x.sh:1", done.stderr)

    def test_a_clean_repository_passes_and_documentation_is_not_read(self):
        done = self.run_in({".github/workflows/ci.yml": "on: push\n", "docs/a.md": f"archive.{DOMAIN}\n"})
        self.assertEqual(done.returncode, 0, done.stderr)

    def test_checking_nothing_is_a_failure(self):
        self.assertEqual(self.run_in({"README": "x"}).returncode, 1)


if __name__ == "__main__":
    unittest.main()
