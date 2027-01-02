"""One installation from its first day to its last, on the system it runs on: run.sh prepares it.

    life.py PLATFORM RELEASES RESULT.xml

The steps build on each other, so after one that fails the rest are not run, and count as failed.
Releases come from a server on this machine, over https for the suite (it takes nothing less) and
http for Ambient's own scripts. Standard library only.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import ssl
import subprocess
import sys
import tempfile
import threading
import time
import traceback
import xml.etree.ElementTree as ET
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
NAME = "plasma-ambient"
SERVICE, UPDATE, TIMER = f"{NAME}.service", f"{NAME}-update.service", f"{NAME}-update.timer"
PATHS = "/Plasma-Bigscreen-Suite/plasma-ambient/releases"
SETTINGS = {
    "settings.json": '{"enabled": false, "interval": 77, "collection": "all"}\n',
    "secrets.json": '{"immich_url": "https://photos.invalid", "immich_api_key": "not-a-real-key"}\n',
}
CACHED, CACHE = "/opt/cached", Path("/tmp/compiler-cache")  # run.sh: the compiler that remembers
LONG = 1500  # seconds: a build from source on a busy machine


def until(what, seconds: float = 40) -> bool:
    end = time.monotonic() + seconds
    while not what():
        if time.monotonic() > end:
            return False
        time.sleep(0.5)
    return True


def certificate(folder: Path) -> tuple[Path, Path]:
    """(the CA to trust, the server's certificate and key), made for this run."""
    ca, server = folder / "ca.pem", folder / "server.pem"
    ec = ["-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes"]
    (folder / "ext").write_text(
        "subjectAltName=IP:127.0.0.1\nbasicConstraints=critical,CA:FALSE\nextendedKeyUsage=serverAuth\n"
        "keyUsage=critical,digitalSignature\nsubjectKeyIdentifier=hash\nauthorityKeyIdentifier=keyid\n"
    )
    for argv in (
        ["req", "-x509", *ec, "-keyout", "ca.key", "-out", "ca.pem", "-days", "2", "-subj", "/CN=test CA",
         "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign"],
        ["req", *ec, "-keyout", "key", "-out", "csr", "-subj", "/CN=127.0.0.1"],
        ["x509", "-req", "-in", "csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-CAcreateserial", "-out", "cert",
         "-days", "2", "-extfile", "ext"],
    ):
        subprocess.run(["openssl", *argv], cwd=folder, check=True, capture_output=True)
    server.write_text((folder / "cert").read_text() + (folder / "key").read_text())
    return ca, server


class Releases:
    """GitHub's three addresses: latest (a redirect), tag/<tag> and download/<tag>/<file>."""

    def __init__(self, folder: Path, work: Path) -> None:
        self.latest = ""
        self.plain_requests: list[str] = []
        self.ca, server = certificate(work)
        outer = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def do_GET(self):
                if self.server is outer.plain:
                    outer.plain_requests.append(self.path)
                word = self.path.removeprefix(PATHS + "/").split("/")
                file = folder / word[1].removeprefix("v") / word[2] if len(word) == 3 else None
                known = re.fullmatch(r"[A-Za-z0-9._/-]+", self.path) and ".." not in self.path
                body = b""
                if not known or not self.path.startswith(PATHS + "/"):
                    self.send_response(404)
                elif word == ["latest"] and outer.latest:
                    self.send_response(302)
                    self.send_header("Location", f"{PATHS}/tag/v{outer.latest}")
                elif word[0] == "tag" and len(word) == 2:
                    self.send_response(200)
                elif word[0] == "download" and file and file.is_file():
                    self.send_response(200)
                    body = file.read_bytes()
                else:
                    self.send_response(404)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                if self.command != "HEAD":
                    self.wfile.write(body)

            do_HEAD = do_GET

        self.plain, self.secure = (ThreadingHTTPServer(("127.0.0.1", 0), Handler) for _ in range(2))
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(server)
        self.secure.socket = context.wrap_socket(self.secure.socket, server_side=True)
        for httpd in (self.plain, self.secure):
            threading.Thread(target=httpd.serve_forever, daemon=True).start()


class Life:
    def __init__(self, platform: str, releases: Path) -> None:
        self.platform, self.releases = platform, releases
        self.systemd = platform == "fedora"
        self.home = Path(os.environ["HOME"])
        self.data = self.home / f".local/share/{NAME}"
        self.config = self.home / f".config/{NAME}"
        self.command = self.home / f".local/bin/{NAME}"
        self.suite_command = self.home / ".local/bin/bigscreen-suite"
        self.units = self.home / ".config/systemd/user"
        self.activation = self.home / ".local/share/dbus-1/services/org.bigscreen.Ambient.service"
        self.work = Path(tempfile.mkdtemp())
        self.server = Releases(releases, self.work)
        self.releases_url = f"http://127.0.0.1:{self.server.plain.server_address[1]}{PATHS}"
        kept = ("HOME", "USER", "XDG_RUNTIME_DIR", "DBUS_SESSION_BUS_ADDRESS")
        self.env = {name: os.environ[name] for name in kept} | {
            # On Fedora the one build here fails on purpose; it does without the cache.
            "PATH": f"{CACHED}:" * (platform == "alpine") + f"{self.home}/.local/bin:/usr/local/bin:/usr/bin:/bin",
            "LANG": "C.UTF-8",
            "WAYLAND_DISPLAY": "wayland-0",
            "PLASMA_AMBIENT_RELEASES": self.releases_url,
            "BIGSCREEN_SUITE_GITHUB": f"https://127.0.0.1:{self.server.secure.server_address[1]}",
            "CURL_CA_BUNDLE": str(self.server.ca),
            "SSL_CERT_FILE": str(self.server.ca),
        }

    # What the steps are made of ---------------------------------------------------------------

    def run(self, *argv, code: int | None = 0, **extra: str) -> str:
        done = subprocess.run([str(a) for a in argv], env={**self.env, **extra}, stdin=subprocess.DEVNULL,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=LONG)
        print(f"$ {' '.join(map(str, argv))}\n{done.stdout}[{done.returncode}]", flush=True)
        assert code is None or done.returncode == code, f"exit status {done.returncode}, not {code}:\n{done.stdout[-3000:]}"
        return done.stdout

    def get(self, *arguments: str, code: int = 0, **extra: str) -> str:
        """The one-line installation of the latest release."""
        script = self.releases / self.server.latest / "get.sh"
        return self.run("sh", script, *arguments, code=code, **extra)

    def log_in(self) -> None:
        screen = ["kwin_wayland", "--virtual", "--socket", "wayland-0", "--width", "1280", "--height", "720"]
        painted = {"KWIN_COMPOSE": "Q"}  # without a graphics card
        if self.systemd:
            # The nightly update, too, may only see this server.
            self.run("systemctl", "--user", "set-environment",
                     *(f"{name}={self.env[name]}" for name in ("WAYLAND_DISPLAY", "PLASMA_AMBIENT_RELEASES")))
            self.run("systemd-run", "--user", "--unit", "screen", "--setenv", "KWIN_COMPOSE=Q", *screen)
        else:
            with (self.work / "kwin.log").open("w") as log:
                self.screen = subprocess.Popen(screen, env=self.env | painted, stdout=log, stderr=log)
        socket = Path(self.env["XDG_RUNTIME_DIR"]) / "wayland-0"
        if not until(socket.exists):
            log = self.work / "kwin.log"
            raise AssertionError("no compositor: " + (log.read_text()[-2000:] if log.exists() else ""))

    def current(self) -> str:
        link = self.data / "current"
        return link.readlink().name if link.is_symlink() else ""

    def answers(self, version: str) -> bool:
        done = subprocess.run([self.command, "state"], env=self.env, capture_output=True, text=True, timeout=60)
        return re.search(rf'"version":\s*"{re.escape(version)}"', done.stdout) is not None

    def service(self, *arguments: str, code: int | None = 0) -> str:
        return self.run(self.suite_command, "service", *arguments, code=code)

    def runs(self, version: str) -> None:
        """`version` is what is installed, and its service is up and says so over D-Bus."""
        assert self.current() == version, f"{self.current()} is installed, not {version}"
        assert self.run(self.command, "--version").strip() == f"{NAME} {version}"
        assert until(lambda: self.answers(version)), f"the service of {version} does not answer"
        if self.systemd:
            self.run("systemctl", "--user", "is-active", SERVICE)
        else:
            self.service("status", SERVICE)
            self.no_units()
            assert self.screen.poll() is None, "the compositor ended"

    def no_units(self) -> None:
        assert not list(self.units.glob(f"{NAME}*")) and not self.activation.exists()

    def updates_on(self) -> bool:
        if self.systemd:
            return self.run("systemctl", "--user", "is-enabled", TIMER, code=None).strip() == "enabled"
        return json.loads(self.service("status", TIMER, "--json", code=None))["enabled"]

    def no_nightly_update(self) -> None:
        """It is on after an installation; off again here, so that updates come when a step wants them."""
        assert self.updates_on()
        if self.systemd:
            self.run("systemctl", "--user", "disable", "--now", TIMER)
            assert until(lambda: self.run("systemctl", "--user", "is-active", UPDATE, code=None).strip() == "inactive")
        else:
            self.service("auto-update", TIMER, "off")
        assert not self.updates_on()

    def settings_are_untouched(self) -> None:
        for name, content in SETTINGS.items():
            path = self.config / name
            assert path.read_text() == content, f"{name} was changed"
            assert path.stat().st_mode & 0o777 == 0o600, f"{name} is readable by others"

    def system_files(self) -> dict[str, bytes]:
        """What an installation leaves outside its own folder."""
        entries = sorted((self.home / ".local/share/applications").glob(f"{NAME}*.desktop"))
        files = [*sorted(self.units.glob(f"{NAME}*")), self.activation, *entries]
        return {str(path.relative_to(self.home)): path.read_bytes() for path in files if path.exists()}

    def invocations(self) -> dict[str, str]:
        """Every start of every unit of the user has an id of its own."""
        listed = self.run("systemctl", "--user", "list-units", "--all", "--plain", "--no-legend", "--full")
        found = {}
        for unit in (line.split()[0] for line in listed.splitlines() if line.strip()):
            shown = subprocess.run(["systemctl", "--user", "show", "-P", "InvocationID", "--", unit],
                                   env=self.env, capture_output=True, text=True)
            found[unit] = shown.stdout.strip()
        return found

    def update(self, code: int) -> str:
        """What happens at night: the unit on systemd, elsewhere the program the job runs."""
        if not self.systemd:
            return self.run(self.command, "update", code=code, PLASMA_AMBIENT_NIGHTLY="1")
        self.run("systemctl", "--user", "reset-failed", UPDATE, code=None)  # four starts an hour are its limit
        self.run("systemctl", "--user", "start", UPDATE, code=None)
        result = self.run("systemctl", "--user", "show", "-P", "ExecMainStatus", UPDATE).strip()
        said = self.run("journalctl", "--user", "--no-pager", "-o", "cat", "-n", "60", "-u", UPDATE, code=None)
        self.run("systemctl", "--user", "stop", UPDATE)  # a failed one would try again in five minutes
        assert result == str(code), f"the update ended with {result}, not {code}"
        return said

    def compiled(self) -> None:
        """What the compiler did so far, and what came out of its cache."""
        self.run("ccache", "--show-stats", CCACHE_DIR=str(CACHE))

    def record(self) -> str:
        return json.loads((self.data / "update-state.json").read_text())["result"]

    # The steps --------------------------------------------------------------------------------

    def static_check(self) -> None:
        """fits.awk and the suite's probe agree about real programs on this real system."""
        sys.path.insert(0, str(self.releases))
        import bigscreen_probe as probe

        host = probe.Host(self.env)
        tools = [shutil.which(name, path=self.env["PATH"]) for name in ("tar", "od", "awk", "sh")]
        places = {}
        for version in ("0.0.0", "9.0.0"):
            place = self.work / f"unpacked-{version}"
            place.mkdir()
            self.run("tar", "-xzf", self.releases / version / f"{NAME}-{version}-x86_64.tar.gz", "-C", place)
            places[version] = [*place.glob("*/bin/*")]
        system = [p for p in sorted(Path("/usr/bin").iterdir()) if p.is_file() and os.access(p, os.R_OK)]
        system = [p for p in system if p.open("rb").read(4) == b"\x7fELF"]
        system = system[:: max(1, len(system) // 25)] + [Path(shutil.which("kwin_wayland"))]
        places["the system"] = system
        for where, programs in places.items():
            assert programs
            for number, program in enumerate(programs):
                alone = self.work / f"one-{number}"
                alone.mkdir()
                copy = Path(shutil.copy(program, alone))
                theirs = sorted(code for code, _ in probe.unpacked(host, str(alone)))
                asked = subprocess.run(["awk", "-f", ROOT / "packaging/fits.awk", *tools, "--", copy],
                                       env={**self.env, "LC_ALL": "C"}, capture_output=True, text=True)
                ours = sorted(line.split("\t")[0] for line in asked.stdout.splitlines())
                print(f"{where}: {program.name}: {asked.stdout.strip() or 'fits'}")
                assert asked.stderr == "", asked.stderr
                assert ours == theirs, f"{program}: here {ours}, the suite's probe {theirs}"
                assert (asked.returncode == 0) == (ours == [])
                fits = where == "the system" or self.platform != "alpine"
                assert (ours == []) == fits, f"{program}: {asked.stdout}"
                shutil.rmtree(alone)

    def scripts_tests(self) -> None:
        """The tests of the scripts, with this system's own sh, awk, od, tar and mv."""
        for name in ("test_fits", "test_portable_install", "test_systemd_unchanged"):
            self.run("python3", ROOT / f"tests/portable/{name}.py",
                     SUITE_PROBE=str(self.releases / "bigscreen_probe.py"))

    def nothing_to_build_with(self) -> None:
        """What is missing is named, with each project's address: no package manager is known here."""
        self.server.latest = "0.0.0"
        said = self.get(code=1, PLASMA_AMBIENT_FORCE_SOURCE="1")
        for word in ("cmake and a C++ compiler are needed", "your system's package manager",
                     "https://cmake.org/download/", "Nothing that was installed before has been changed"):
            assert word in said, word
        assert not self.current() and not self.command.exists()

    def install_alone(self) -> None:
        """Without systemd and without the suite: installed, without services, and it says so."""
        self.server.latest = "0.0.0"
        assert self.platform != "alpine" or not CACHE.exists(), "the first build here compiles everything"
        said = self.get()
        if self.platform == "alpine":
            self.compiled()
        assert "installed WITHOUT its services" in said
        assert "plasma-bigscreen-suite/releases/latest/download/get.sh" in said
        built = "Building Plasma Ambient" in said
        assert built == (self.platform == "alpine"), "built here only where the prebuilt programs do not fit"
        why = self.data / f"current/share/{NAME}/BUILT_HERE"
        assert why.exists() == built, "a release built here says so"
        if built:
            assert "they do not fit this system" in said
            assert "they do not fit this system" in why.read_text()
        assert self.current() == "0.0.0"
        self.no_units()
        by_hand = subprocess.Popen([self.data / "current/bin/plasma-ambient-service"],
                                   env={**self.env, "QT_QPA_PLATFORM": "wayland"})
        try:
            assert until(lambda: self.answers("0.0.0")), "started by hand it does not answer"
        finally:
            by_hand.terminate()
            by_hand.wait(20)

    def uninstall_alone(self) -> None:
        self.get("--uninstall")
        self.is_gone()

    def is_gone(self) -> None:
        assert not self.data.exists() and not self.command.is_symlink()
        assert self.system_files() == {}
        marker = str(self.data).encode()
        left = []
        for path in Path("/proc").glob("[0-9]*/cmdline"):
            try:
                line = path.read_bytes()
            except OSError:  # it ended meanwhile
                continue
            if marker in line:
                left.append(line)
        assert left == [], left
        self.settings_are_untouched()

    def existing_television(self) -> None:
        """0.8.0 as published, updated by its own updater: nothing it had looks different, and nothing
        restarts but the service. And back: 0.8.0 runs again, with what this release left behind."""
        self.server.latest = "0.8.0"
        self.get()
        self.runs("0.8.0")
        assert self.updates_on()
        assert until(lambda: self.run("systemctl", "--user", "is-active", UPDATE, code=None).strip() == "inactive")
        files, before = self.system_files(), self.invocations()
        assert len(files) == 6, sorted(files)
        self.server.latest = "9.0.0"
        assert "updated to 9.0.0" in self.update(0)
        self.runs("9.0.0")
        assert self.system_files() == files, "the files outside Ambient's folder are byte for byte the same"
        after = self.invocations()
        changed = {unit for unit in before.keys() | after.keys() if before.get(unit) != after.get(unit)}
        print("restarted:", sorted(changed))
        assert SERVICE in changed and changed <= {SERVICE, UPDATE}, sorted(changed)
        assert not (self.data / "services.json").exists()
        self.settings_are_untouched()

        self.run("sh", self.data / f"releases/0.8.0/share/{NAME}/install.sh", "--activate", "0.8.0")
        self.runs("0.8.0")
        assert self.system_files() == files
        self.server.latest = "0.8.0"
        assert "is up to date" in self.run(self.command, "update")  # it reads this release's records
        self.settings_are_untouched()
        self.get("--uninstall")
        self.is_gone()

    def install(self) -> None:
        """By the suite, which chooses the program and says what runs the services."""
        self.server.latest = "0.0.0"
        self.server.plain_requests.clear()
        program = self.releases / "suite.pyz"
        said = self.run("python3", program, "install", "--self", program, "--only", "ambient")
        built = "Building Plasma Ambient" in said
        assert built == (self.platform == "alpine")
        again = f"{PATHS}/download/v0.0.0/{NAME}-0.0.0-x86_64.tar.gz"
        assert built or again not in self.server.plain_requests, "the suite's archive is used, not downloaded twice"
        self.runs("0.0.0")
        if not self.systemd:
            sys.path.insert(0, str(program))
            from bigscreen_suite.services import spec

            names = [service.name for service in spec.shipped(self.data / "services.json", NAME)]
            assert names == [NAME, f"{NAME}-update"]
        self.no_nightly_update()
        self.settings_are_untouched()

    def install_again(self) -> None:
        """The one-line installation over it: the same programs, services and files."""
        files = self.system_files()
        said = self.get("--no-auto-update")
        assert "WITHOUT" not in said
        self.runs("0.0.0")
        assert self.system_files() == files
        assert not self.updates_on(), "--no-auto-update leaves it off"
        assert [p.name for p in (self.data / "releases").iterdir()] == ["0.0.0"]
        assert "nightly update is switched off and stays off" in self.get()
        assert not self.updates_on(), "a second installation does not turn it on"
        # Who turns it on keeps it on.
        if self.systemd:
            self.run("systemctl", "--user", "enable", "--now", TIMER)
        else:
            self.service("auto-update", TIMER, "on")
        assert "stays off" not in self.get()
        self.no_nightly_update()
        self.settings_are_untouched()

    def status(self) -> None:
        report = json.loads(self.run(self.suite_command, "status", "--json"))
        expected = "systemd-user" if self.systemd else "xdg-supervisor"
        assert report["suite"]["service_backend"] == expected
        row = next(row for row in report["components"] if row["component"] == NAME)
        assert (row["installed"], row["service"], row["updates"]) == ("0.0.0", "active", "off"), row
        # The suite can read what this release says it needs, and finds the services looked after.
        doctor = json.loads(self.run(self.suite_command, "doctor", "--json", code=None))
        codes = {finding["code"] for finding in doctor["findings"]}
        assert not codes & {"suite.advice-failed", "service.no-user-manager"}, codes
        needs = json.loads((self.data / "requirements.json").read_text())
        assert needs == json.loads((ROOT / "packaging/requirements.json").read_text())

    def upgrade(self) -> None:
        self.server.latest = "9.0.0"
        assert "updated to 9.0.0" in self.update(0)
        self.runs("9.0.0")
        record = self.record()
        assert record.startswith("Updated to v9.0.0")
        # Where the released programs do not fit, the update built them, and the record says it.
        here = "; built here, because the released programs cannot be used (they do not fit this system: "
        assert record.startswith("Updated to v9.0.0" + here) == (self.platform == "alpine"), record
        assert self.platform == "alpine" or record == "Updated to v9.0.0", record
        if self.platform == "alpine":
            assert "built_here" in self.run(self.command, "state")
            assert "is up to date; built here, because" in self.update(0)
        assert sorted(p.name for p in (self.data / "releases").iterdir()) == ["0.0.0", "9.0.0"]
        assert not self.updates_on(), "an update does not turn on what was turned off"
        self.settings_are_untouched()

    def failed_build(self) -> None:
        """The tools are there, and 9.0.3 does not compile: one night tries it, the next ones do not, and
        a person is obeyed. On Fedora the released programs are refused by hand."""
        self.server.latest = "9.0.3"
        force = {"PLASMA_AMBIENT_FORCE_SOURCE": "1"} if self.systemd else {}
        if self.systemd:
            self.run("systemctl", "--user", "set-environment", *(f"{name}={value}" for name, value in force.items()))
        building = "Building Plasma Ambient 9.0.3"
        said = self.update(0)  # not again within the hour either, which a failed run is
        assert building in said and "broken on purpose" in said, said
        record = self.record()
        assert record.startswith("v9.0.3 cannot be installed here: the released programs cannot be used ("), record
        assert "and the build failed. It is built again only for Update now" in record, record
        failed = self.data / "build-failed"
        assert failed.read_text().startswith("9.0.3\n")
        self.server.plain_requests.clear()
        said = self.update(0)
        assert "Staying on Plasma Ambient 9.0.0. v9.0.3 cannot be installed here" in said, said
        assert self.systemd or building not in said, said  # the journal still has the first night
        assert not [path for path in self.server.plain_requests if "/download/" in path]
        assert self.record() == record
        assert building in self.run(self.command, "update", code=1, **force)
        assert self.record() == record and failed.exists()
        if self.systemd:
            self.run("systemctl", "--user", "unset-environment", *force)
        self.runs("9.0.0")
        assert not self.updates_on()
        self.settings_are_untouched()

    def crashing_upgrade(self) -> None:
        """9.0.2 takes its name on the bus and ends, again and again: what runs the services stops
        trying, and 9.0.0 has to run again all the same, at once and for good."""
        files = self.system_files()
        self.server.latest = "9.0.2"
        said = self.update(1)
        assert "going back to 9.0.0" in said and "going back failed" not in said, said
        self.runs("9.0.0")
        assert self.record() == "v9.0.2 did not start; back to 9.0.0"
        if self.systemd:
            ended = self.run("journalctl", "--user", "--no-pager", "-o", "cat", "-u", SERVICE)
            assert "Start request repeated too quickly" in ended, "it did not reach the unit's limit"
        process = self.process()
        time.sleep(10)
        assert process and self.process() == process, "9.0.0 did not stay up"
        self.runs("9.0.0")
        assert self.system_files() == files
        self.settings_are_untouched()

    def process(self) -> str:
        """The process that has Ambient's name on the bus."""
        return self.run("dbus-send", "--session", "--print-reply=literal", "--dest=org.freedesktop.DBus",
                        "/org/freedesktop/DBus", "org.freedesktop.DBus.GetConnectionUnixProcessID",
                        "string:org.bigscreen.Ambient").split()[-1]

    def failed_upgrade(self) -> None:
        """9.0.1 passes its self-check and does not stay up: 9.0.0 is back, and 9.0.1 not tried again."""
        files = self.system_files()
        self.server.latest = "9.0.1"
        said = self.update(1)
        assert "going back to 9.0.0" in said, said
        self.runs("9.0.0")
        assert self.record() == "v9.0.1 did not start; back to 9.0.0"
        assert self.system_files() == files
        assert "is up to date" in self.update(0)
        self.runs("9.0.0")
        self.settings_are_untouched()

    def uninstall(self) -> None:
        self.run(self.suite_command, "uninstall", "--only", "ambient")
        self.is_gone()
        self.run(self.suite_command, "uninstall")
        assert not self.suite_command.exists()
        if self.platform == "alpine":
            self.compiled()

    # All of it --------------------------------------------------------------------------------

    def steps(self) -> list:
        alone = [self.install_alone, self.uninstall_alone]
        first = {
            "fedora": [self.existing_television],
            "alpine": [self.scripts_tests, *alone],
            "unknown": [self.nothing_to_build_with, *alone],
        }[self.platform]
        builds = [] if self.platform == "unknown" else [self.failed_build]
        return [self.static_check, *first, self.install, self.install_again, self.status, self.upgrade,
                *builds, self.failed_upgrade, self.crashing_upgrade, self.uninstall]

    def logs(self) -> None:
        for log in [*(self.home / ".local/share/bigscreen-suite/state/log").glob("*.log"), self.work / "kwin.log"]:
            if log.exists():
                print(f"--- {log.name}\n{log.read_text(errors='replace')[-6000:]}")
        if self.systemd:
            self.run("journalctl", "--user", "--no-pager", "-n", "150", code=None)


def main(platform: str, releases: Path, result: Path) -> int:
    life = Life(platform, releases)
    life.config.mkdir(parents=True)
    for name, content in SETTINGS.items():
        (life.config / name).write_text(content)
        (life.config / name).chmod(0o600)
    suite, failed = ET.Element("testsuite", name=platform), ""
    for step in [life.log_in, *life.steps()]:
        name = step.__name__
        case = ET.SubElement(suite, "testcase", classname=f"{platform}_{name}", name=name)
        began = time.monotonic()
        print(f"\n== {platform}: {name}", flush=True)
        if failed:
            ET.SubElement(case, "failure", message=f"not run, because {failed} failed")
            continue
        try:
            step()
        except Exception as error:  # noqa: BLE001 - whatever went wrong is the result of this step
            failed = name
            traceback.print_exc(file=sys.stdout)
            message = "".join(c for c in f"{type(error).__name__}: {error}" if c.isprintable() or c == "\n")
            ET.SubElement(case, "failure", message=message[:4000])
            life.logs()
        case.set("time", f"{time.monotonic() - began:.1f}")
        print(f"== {name}: {'FAILED' if failed else 'ok'}", flush=True)
    ET.ElementTree(suite).write(result, encoding="utf-8", xml_declaration=True)
    return 1 if failed else 0


if __name__ == "__main__":
    # The threads of the server and a compositor would keep the process.
    code = main(sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3]))
    sys.stdout.flush()
    os._exit(code)
