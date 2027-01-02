"""What the installer's Python tests share: a throw-away television with stubs in its PATH, releases
whose programs are scripts, and minimal ELF files. Standard library only; it runs anywhere with a
POSIX shell. Nothing reaches the real home, session, service manager or network."""

from __future__ import annotations

import hashlib
import os
import shutil
import struct
import subprocess
import tarfile
import tempfile
from pathlib import Path

SOURCE = Path(__file__).resolve().parents[2]
PACKAGING = SOURCE / "packaging"
STUBS = SOURCE / "tests/fixtures/stubs"
TOOLS = (
    "sh awk cat cp cut date dirname grep gzip head ln mkdir mktemp mv nice nproc od readlink rm rmdir sed tail tar tr"
).split()

# The suite's command as far as a component sees it (`service`), as a script that logs what it is
# asked. ~/suite/UNIT: it knows that unit; ~/suite/UNIT.on: it is enabled. $STUB_SUITE_FAIL: a verb
# that fails. Who enables the service has told it of the timer too, as in the suite.
SUITE = """#!/bin/sh
echo "bigscreen-suite $*" >>"$STUB_LOG"
[ "$1" = service ] && [ "${STUB_SUITE_OLD:-}" = "" ] || exit 2
case "$2" in
    status)
        backend=${STUB_SUITE_BACKEND:-xdg-supervisor}
        if [ -e "$HOME/suite/$3" ]; then load=loaded code=0; else load=not-found code=4; fi
        enabled=false
        [ ! -e "$HOME/suite/$3.on" ] || enabled=true
        printf '{"name": "%s", "load": "%s", "active": "%s", "enabled": %s, "backend": "%s"}\\n' \\
            "$3" "$load" "${STUB_SUITE_ACTIVE:-active}" "$enabled" "$backend"
        exit $code
        ;;
esac
[ "${STUB_SUITE_FAIL:-}" != "$2" ] || exit 1
mkdir -p "$HOME/suite"
: >"$HOME/suite/$3"
case "$2" in
    enable) : >"$HOME/suite/$3.on"; : >"$HOME/suite/plasma-ambient-update.timer" ;;
    disable) rm -f "$HOME/suite/$3.on" ;;
esac
"""


def write(path: Path, content: str | bytes, mode: int = 0o644) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content.encode() if isinstance(content, str) else content)
    path.chmod(mode)
    return path


def script(name: str) -> str:
    return f'#!/bin/sh\necho "{name} $*" >>"$STUB_LOG"\n'


class Television:
    """A home, a PATH of stubs and real tools, and the releases it can install."""

    def __init__(self, packaging: Path = PACKAGING, systemd: bool = True, tools=TOOLS) -> None:
        self._folder = tempfile.TemporaryDirectory(prefix="ambient-")
        self.root = Path(self._folder.name).resolve()
        self.packaging = packaging
        self.home, self.path = self.root / "home", self.root / "path"
        self.data = self.home / ".local/share/plasma-ambient"
        self.units = self.home / ".config/systemd/user"
        for folder in (self.home, self.path, self.root / "tmp", self.root / "libraries"):
            folder.mkdir()
        for tool in tools:
            real = shutil.which(tool)
            if real:
                (self.path / tool).symlink_to(real)
        self.sums("sha256sum")
        for stub in STUBS.iterdir():
            if stub.name != "systemctl" or systemd:
                (self.path / stub.name).symlink_to(stub)
        self.log = write(self.root / "stub.log", "")
        self.env = {
            "HOME": str(self.home),
            "PATH": str(self.path),
            "TMPDIR": str(self.root / "tmp"),
            "STUB_LOG": str(self.log),
            "STUB_QT": "6.12.0",
            "STUB_RELEASES_DIR": str(self.root / "published"),
            "LC_ALL": "C",
            "BIGSCREEN_SUITE_LIBDIRS": str(self.root / "libraries"),
        }

    def close(self) -> None:
        self._folder.cleanup()

    def sums(self, *names: str, busybox: bool = False) -> None:
        """Which programs for checksums there are: real answers, and only options busybox has."""
        for name in ("sha256sum", "shasum"):
            (self.path / name).unlink(missing_ok=True)
        python = shutil.which("python3")
        for name in names:
            refuse = 'case " $* " in *" --"*) echo "unrecognized option" >&2; exit 1 ;; esac\n' if busybox else ""
            write(
                self.path / name,
                f"#!/bin/sh\necho \"{name} $*\" >>\"$STUB_LOG\"\n{refuse}exec {python} -c '"
                "import hashlib,sys; print(hashlib.sha256(sys.stdin.buffer.read()).hexdigest() + \"  -\")'\n",
                0o755,
            )

    def suite(self) -> None:
        write(self.home / ".local/bin/bigscreen-suite", SUITE, 0o755)

    def tree(self, folder: Path, version: str, check: str = "0", program: bytes | None = None) -> Path:
        share = folder / "share/plasma-ambient"
        shutil.copytree(self.packaging, share, ignore=shutil.ignore_patterns("BUILD_INFO.in"))
        write(share / "BUILD_INFO", f"version={version}\nqt=6.8.3\narch=x86_64\n")
        write(folder / "bin/plasma-ambient-service", script(f"service {version}") + f"exit {check}\n", 0o755)
        write(folder / "bin/plasma-ambient", program or script(f"cli {version}"), 0o755)
        return share / "install.sh"

    def release(self, version: str, check: str = "0", program: bytes | None = None) -> Path:
        """An unpacked release and its source; returns the release's install.sh."""
        where = self.root / f"release-{version}"
        shutil.rmtree(where, ignore_errors=True)
        built = self.root / f"built-{version}"
        shutil.rmtree(built, ignore_errors=True)
        self.tree(built, version)
        self.env["STUB_BUILT_TREE"] = str(built)
        source = self.root / f"source/plasma-ambient-{version}"
        shutil.rmtree(source, ignore_errors=True)
        shutil.copytree(self.packaging, source / "packaging")
        write(source / "VERSION", version + "\n")
        with tarfile.open(self.source(version), "w:gz") as tar:
            tar.add(source, source.name)
        return self.tree(where, version, check, program)

    def source(self, version: str) -> Path:
        return self.root / f"plasma-ambient-{version}-source.tar.gz"

    def publish(self, version: str, **about) -> Path:
        """What get.sh downloads."""
        self.release(version, **about)
        folder = self.root / "published"
        shutil.rmtree(folder, ignore_errors=True)
        folder.mkdir()
        name = f"plasma-ambient-{version}-x86_64"
        with tarfile.open(folder / f"{name}.tar.gz", "w:gz") as tar:
            tar.add(self.root / f"release-{version}", name)
        shutil.copy(self.source(version), folder)
        write(
            folder / "SHA256SUMS",
            "".join(
                f"{hashlib.sha256(file.read_bytes()).hexdigest()}  {file.name}\n"
                for file in sorted(folder.glob("*.tar.gz"))
            ),
        )
        self.env["PLASMA_AMBIENT_VERSION"] = f"v{version}"
        return folder

    def run(self, path: Path, *arguments: str, **extra: str) -> subprocess.CompletedProcess:
        self.log.write_text("")
        return subprocess.run(
            [str(self.path / "sh"), str(path), *arguments],
            env={**self.env, **extra},
            cwd=self.home,
            stdin=subprocess.DEVNULL,
            capture_output=True,
            text=True,
            timeout=120,
        )

    def get(self, *arguments: str, **extra: str) -> subprocess.CompletedProcess:
        return self.run(self.packaging / "get.sh", *arguments, **extra)

    def logged(self, prefix: str = "") -> list[str]:
        return [line for line in self.log.read_text().splitlines() if line.startswith(prefix)]

    @property
    def current(self) -> str:
        link = self.data / "current"
        return os.path.basename(os.readlink(link)) if link.is_symlink() else ""

    def installed(self) -> dict[str, str]:
        """Every file and link of the home, but for the insides of the releases: {path: content}."""
        found = {}
        for path in sorted(self.home.rglob("*")):
            name = str(path.relative_to(self.home))
            if name.startswith(".local/share/plasma-ambient/releases/") and name.count("/") > 4:
                continue
            if path.is_symlink():
                found[name] = "-> " + os.readlink(path)
            elif path.is_file():
                found[name] = path.read_text()
            else:
                found[name] = "folder"
        return {name: content.replace(str(self.root), "@ROOT@") for name, content in found.items()}


# ELF files --------------------------------------------------------------------------------------

GLIBC, MUSL = "/lib64/ld-linux-x86-64.so.2", "/lib/ld-musl-x86_64.so.1"
X86, ARM64 = 62, 183


def elf(
    machine: int = X86,
    bits: int = 64,
    order: str = "<",
    interpreter: str = "",
    requires: dict[str, list[str]] | None = None,
    weak: tuple[str, ...] = (),
    defines: tuple[str, ...] = (),
    cut: int = 0,
    search: str = "",
    rpath: str = "",
) -> bytes:
    """A minimal ELF file whose addresses are its file offsets: the libraries and versions it
    `requires`, the versions it `defines`, its own library folders (`search`, or `rpath` as older ones). `cut` bytes are missing at the end."""
    requires = requires or {}
    word = "Q" if bits == 64 else "I"
    names = bytearray(b"\0")

    def name(text: str) -> int:
        at = len(names)
        names.extend(text.encode() + b"\0")
        return at

    entries = [(1, name(library)) for library in requires]
    entries += [(tag, name(folders)) for tag, folders in ((15, rpath), (29, search)) if folders]
    given = wanted = b""
    versions = ["base", *defines] if defines else []
    for index, text in enumerate(versions):
        more = 28 if index + 1 < len(versions) else 0
        given += struct.pack(order + "HHHHIII", 1, index == 0, index + 1, 1, 0, 20, more)
        given += struct.pack(order + "II", name(text), 0)
    versioned = [(library, texts) for library, texts in requires.items() if texts]
    for index, (library, texts) in enumerate(versioned):
        more = 16 + 16 * len(texts) if index + 1 < len(versioned) else 0
        wanted += struct.pack(order + "HHIII", 1, len(texts), name(library), 16, more)
        for at, text in enumerate(texts):
            following = 16 if at + 1 < len(texts) else 0
            wanted += struct.pack(order + "IHHII", 0, 2 * (text in weak), 2, name(text), following)
    head, entry, step = (64, 56, 16) if bits == 64 else (52, 32, 8)
    program = interpreter.encode() + b"\0" if interpreter else b""
    dynamic_at = head + 3 * entry + len(program)
    names_at = dynamic_at + (len(entries) + 2 + 2 * bool(given) + 2 * bool(wanted)) * step
    given_at = names_at + len(names)
    wanted_at = given_at + len(given)
    entries.append((5, names_at))
    if given:
        entries += [(0x6FFFFFFC, given_at), (0x6FFFFFFD, len(versions))]
    if wanted:
        entries += [(0x6FFFFFFE, wanted_at), (0x6FFFFFFF, len(versioned))]
    entries.append((0, 0))
    dynamic = b"".join(struct.pack(order + ("qQ" if bits == 64 else "iI"), *pair) for pair in entries)
    total = wanted_at + len(wanted)

    def segment(kind: int, at: int, size: int) -> bytes:
        if bits == 64:
            return struct.pack(order + "IIQQQQQQ", kind, 4, at, at, at, size, size, 1)
        return struct.pack(order + "IIIIIIII", kind, at, at, at, size, size, 4, 1)

    out = b"\x7fELF" + bytes([bits // 32, 1 if order == "<" else 2, 1]) + bytes(9)
    out += struct.pack(
        order + "HHI" + word * 3 + "IHHHHHH", 3, machine, 1, 0, head, 0, 0, head, entry, 3, 0, 0, 0
    )
    out += segment(1, 0, total)
    out += segment(3, head + 3 * entry, len(program)) if program else segment(0, 0, 0)
    out += segment(2, dynamic_at, len(dynamic)) + program + dynamic + bytes(names) + given + wanted
    return out[: len(out) - cut]


def loader_cache(paths: list[str], old: bool = False) -> bytes:
    """glibc's /etc/ld.so.cache for these libraries; `old`: with the older format in front."""
    names = bytearray()
    entries = b""
    start = 48 + 24 * len(paths)
    for path in paths:
        at = start + len(names)
        names.extend(path.encode() + b"\0")
        entries += struct.pack("<iIIIQ", 0x303, at + path.rindex("/") + 1, at, 0, 0)
    new = b"glibc-ld.so.cache1.1" + struct.pack("<II", len(paths), len(names)) + bytes([2]) + bytes(19)
    front = b"ld.so-1.7.0\0" + struct.pack("<I", 1) + bytes(16) if old else b""
    return front + new + entries + bytes(names)
