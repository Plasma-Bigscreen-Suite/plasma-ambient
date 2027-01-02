"""On a television with systemd nothing changed when Ambient learned to live without it. The files
an install leaves (the units, the timer, the D-Bus activation file, the desktop entries, the links)
and every systemctl call, in order, are compared with a recording of release 0.8.0's own scripts,
tests/fixtures/systemd-0.8.0.json. It was made with

    git worktree add /tmp/ambient-0.8.0 v0.8.0
    python3 tests/portable/test_systemd_unchanged.py --record /tmp/ambient-0.8.0/packaging

and is not made again: a change here is a change on every television."""

from __future__ import annotations

import json
import os
import shutil
import sys
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).parent))
from stubs import SOURCE, Television, write  # noqa: E402

RECORDING = SOURCE / "tests/fixtures/systemd-0.8.0.json"
# The one new call: a first install asks whether the user manager answers. It changes nothing.
QUESTION = "systemctl --user show-environment"
# The one new file, in Ambient's own folder: what this release needs, for the suite's `doctor`.
# The one call more when the updater switches or goes back: starts by hand count for the unit's limit
# too, and a release that ended again and again must not keep the one before from starting.
RESET = "systemctl --user reset-failed plasma-ambient.service"
RESTART = "systemctl --user restart plasma-ambient.service"
# An installation over another asks whether the nightly update was switched off. In the recorded life it
# never was, so it is turned on again as before (test_portable_install.py has the other case).
ASKS = "systemctl --user is-enabled plasma-ambient-update.timer"
ASKED = ("install again", "upgrade")
NEEDS = ".local/share/plasma-ambient/requirements.json"
# --no-auto-update is remembered, whatever runs the timer now.
DECLINED = ".local/share/plasma-ambient/no-auto-update"
AFTER_DECLINING = ("upgrade without automatic updates", "stage", "activate", "go back")


def life(tv: Television) -> dict[str, dict]:
    """A television's life with Ambient: what each step printed, called and left."""
    steps: dict[str, dict] = {}

    def step(name: str, path: Path, *arguments: str) -> None:
        done = tv.run(path, *arguments)
        calls = [line for line in tv.logged() if line.startswith(("systemctl", "xdg-mime", "update-desktop"))]
        steps[name] = {
            "exit": done.returncode,
            "printed": (done.stdout + done.stderr).replace(str(tv.root), "@ROOT@").splitlines(),
            "calls": [line.replace(str(tv.root), "@ROOT@") for line in calls],
            "files": tv.installed(),
        }

    installer = tv.release("1.0.0")
    step("install", installer)
    write(tv.home / ".config/plasma-ambient/settings.json", '{"interval": 60}\n')
    write(tv.home / ".config/plasma-ambient/secrets.json", '{"immich_api_key": "mine"}\n', 0o600)
    step("install again", installer)
    step("upgrade", tv.release("1.1.0"))
    step("upgrade without automatic updates", tv.release("1.2.0"), "--no-auto-update")
    step("stage", tv.release("1.3.0"), "--stage-only")
    # The updater: the new release's installer switches to it, the old one's goes back.
    step("activate", tv.data / "releases/1.3.0/share/plasma-ambient/install.sh", "--activate", "1.3.0")
    step("go back", tv.data / "releases/1.2.0/share/plasma-ambient/install.sh", "--activate", "1.2.0")
    step("uninstall", tv.data / "current/share/plasma-ambient/install.sh", "--uninstall")
    return steps


def record(packaging: Path) -> None:
    tv = Television(packaging)
    if sys.platform == "darwin":
        # BSD's mv has no -T; the old scripts need it.
        (tv.path / "mv").unlink()
        python = shutil.which("python3")
        code = "import os,sys; a=[x for x in sys.argv[1:] if x != chr(45)+chr(84)]; os.replace(*a)"
        write(tv.path / "mv", f"#!/bin/sh\nexec {python} -c '{code}' \"$@\"\n", 0o755)
    RECORDING.write_text(json.dumps(life(tv), indent=1, sort_keys=True) + "\n")
    tv.close()


class SystemdUnchanged(unittest.TestCase):
    maxDiff = None

    def setUp(self) -> None:
        self.recorded = json.loads(RECORDING.read_text())
        self.tv = Television()
        self.addCleanup(self.tv.close)

    def test_the_same_files_calls_and_words_as_release_0_8_0(self) -> None:
        now = life(self.tv)
        first = now["install"]["calls"]
        self.assertEqual(first.count(QUESTION), 1)
        first.remove(QUESTION)
        self.assertEqual(list(now), sorted(self.recorded, key=list(now).index))
        for step, before in self.recorded.items():
            with self.subTest(step):
                needs = now[step]["files"].pop(NEEDS, None)
                self.assertEqual(needs is None, step == "uninstall")
                declined = now[step]["files"].pop(DECLINED, None)
                self.assertEqual(declined, "" if step in AFTER_DECLINING else None)
                calls = now[step]["calls"]
                if step in ("activate", "go back"):
                    self.assertEqual(calls.count(RESET), 1)
                    self.assertEqual(calls.index(RESET) + 1, calls.index(RESTART))
                    calls.remove(RESET)
                self.assertEqual(calls.count(ASKS), step in ASKED)
                if step in ASKED:
                    calls.remove(ASKS)
                self.assertEqual(now[step], before)

    def test_a_reset_that_fails_ends_nothing(self) -> None:
        self.tv.run(self.tv.release("1.0.0"))
        (self.tv.path / "systemctl").unlink()
        write(self.tv.path / "systemctl", '#!/bin/sh\necho "systemctl $*" >>"$STUB_LOG"\n'
              'case "$*" in *reset-failed*) echo no such unit >&2; exit 1 ;; esac\n', 0o755)
        done = self.tv.run(self.tv.data / "current/share/plasma-ambient/install.sh", "--activate", "1.0.0")
        self.assertEqual((done.returncode, done.stderr), (0, ""))
        self.assertEqual(self.tv.logged("systemctl")[-2:], [RESET, RESTART])

    def test_the_recording_is_of_a_television(self) -> None:
        # So that an empty recording cannot pass for "the same".
        files = self.recorded["install"]["files"]
        for name in ("plasma-ambient.service", "plasma-ambient-update.service", "plasma-ambient-update.timer"):
            self.assertIn("[Unit]", files[f".config/systemd/user/{name}"])
        self.assertIn("SystemdService=", files[".local/share/dbus-1/services/org.bigscreen.Ambient.service"])
        self.assertIn("systemctl --user restart plasma-ambient.service", self.recorded["activate"]["calls"])
        self.assertNotIn("systemctl", "".join(self.recorded["stage"]["calls"]))


if __name__ == "__main__":
    if sys.argv[1:2] == ["--record"]:
        record(Path(os.path.abspath(sys.argv[2])))
    else:
        unittest.main()
