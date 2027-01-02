"""The releases the platform tests install, made as root before them: /opt/releases/<version>/ for

    0.0.0   the release files of this commit, as ci/package.sh made them
    9.0.0   the same source, newer, with programs built on this system
    9.0.1   newer still, and broken: it passes its self-check and ends as soon as it is started
    9.0.2   newer still, and worse: it takes its name on the bus, which is when systemd calls it
            started, and ends a second later, every time
    9.0.3   (fedora, alpine) the released programs of 0.0.0 with a source that does not compile
    0.8.0   (fedora) the release televisions have now, as published

and suite.pyz, the suite's released program with 0.0.0 in its tested set. Where the published programs
cannot run (alpine), the three carry them all the same, so that they have to be passed over."""

from __future__ import annotations

import hashlib
import io
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NAME = "plasma-ambient"
NEW, BROKEN, CRASHING, UNBUILDABLE = "9.0.0", "9.0.1", "9.0.2", "9.0.3"
# Added to the source's CMakeLists.txt: what is installed as the service is this script.
ENDS = r"""
file(WRITE ${PROJECT_BINARY_DIR}/ends "#!/bin/sh
case \"$*\" in *--self-check*) exit 0 ;; esac
echo 'broken on purpose' >&2
exit 3
")
install(PROGRAMS ${PROJECT_BINARY_DIR}/ends DESTINATION bin RENAME plasma-ambient-service)
"""
# Its src/service/main.cpp.
CRASHES = r"""
#include "app.h"

#include <QCoreApplication>
#include <QDBusConnection>

#include <cstring>
#include <unistd.h>

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        if (std::strcmp(argv[i], "--self-check") == 0)
            return ambient::run(argc, argv);
    QCoreApplication app(argc, argv);
    if (!QDBusConnection::sessionBus().registerService(QStringLiteral("org.bigscreen.Ambient")))
        return 4;
    sleep(1);
    _exit(3);
}
"""


def run(*argv) -> None:
    subprocess.run([str(a) for a in argv], check=True)


def pack(folder: Path, name: str, target: Path) -> None:
    with tarfile.open(target, "w:gz") as tar:
        tar.add(folder, name)


def finish(release: Path, suite: Path, version: str) -> None:
    """artifacts.json, get.sh and SHA256SUMS beside the archives in `release`."""
    run(sys.executable, "-I", "-B", ROOT / "ci/artifacts.py", "--suite", suite, "--version", version, release)
    shutil.copy(ROOT / "packaging/get.sh", release)
    names = sorted(path.name for path in release.iterdir())
    sums = [f"{hashlib.sha256((release / name).read_bytes()).hexdigest()}  {name}\n" for name in names]
    (release / "SHA256SUMS").write_text("".join(sums))


def make(version: str, inputs: Path, out: Path, work: Path, suite: Path, build: bool) -> None:
    """A release of `version` from the source tarball of 0.0.0."""
    release = out / version
    release.mkdir()
    # Every version has the same paths below its own folder, for the compiler cache (run.sh).
    work = work / version
    work.mkdir()
    source = work / "source"
    with tarfile.open(inputs / f"{NAME}-0.0.0-source.tar.gz") as tar:
        tar.extractall(work, filter="data")
    (work / f"{NAME}-0.0.0").rename(source)
    (source / "VERSION").write_text(version + "\n")
    if version == BROKEN:
        with (source / "CMakeLists.txt").open("a") as file:
            file.write(ENDS)
    if version == CRASHING:
        (source / "src/service/main.cpp").write_text(CRASHES)
    if version == UNBUILDABLE:
        (source / "src/core/burnin.cpp").write_text("#error broken on purpose\n")
    pack(source, f"{NAME}-{version}", release / f"{NAME}-{version}-source.tar.gz")
    tree = work / f"{NAME}-{version}-x86_64"
    if build:
        made, began = work / "build", time.monotonic()
        run("cmake", "-S", source, "-B", made, "-DCMAKE_BUILD_TYPE=Release", "-DAMBIENT_TESTS=OFF",
            f"-DAMBIENT_VERSION={version}", f"-DCMAKE_INSTALL_PREFIX={tree}")
        run("cmake", "--build", made, "-j4")
        run("cmake", "--install", made, "--strip")
        print(f"Built {version} in {time.monotonic() - began:.0f} s", flush=True)
    else:
        with tarfile.open(inputs / f"{NAME}-0.0.0-x86_64.tar.gz") as tar:
            tar.extractall(work, filter="data")
        (work / f"{NAME}-0.0.0-x86_64").rename(tree)
        info = tree / f"share/{NAME}/BUILD_INFO"
        info.write_text(info.read_text().replace("version=0.0.0\n", f"version={version}\n"))
    pack(tree, tree.name, release / f"{NAME}-{version}-x86_64.tar.gz")
    finish(release, suite, version)


def pinned(suite: Path, out: Path) -> None:
    """The suite's program with this commit's release in its tested set."""
    sys.path.insert(0, str(suite))
    from bigscreen_suite import versions

    entry = hashlib.sha256((out / "0.0.0/get.sh").read_bytes()).hexdigest()
    with zipfile.ZipFile(suite) as old, (out / "suite.pyz").open("wb") as file:
        file.write(b"#!/usr/bin/env python3\n")
        inside = io.BytesIO()
        with zipfile.ZipFile(inside, "w", zipfile.ZIP_DEFLATED) as new:
            for item in old.infolist():
                data = old.read(item)
                if item.filename == "bigscreen_suite/data/versions.toml":
                    data = versions.rewrite(data.decode(), NAME, "0.0.0", entry).encode()
                new.writestr(item, data)
        file.write(inside.getvalue())
    (out / "suite.pyz").chmod(0o755)


def main(platform: str, inputs: Path, out: Path) -> None:
    out.mkdir(parents=True)
    suite = next((inputs / "suite").glob("bigscreen-suite-*.pyz"))
    (out / "0.0.0").mkdir()
    for path in inputs.iterdir():
        if path.is_file():
            shutil.copy(path, out / "0.0.0")
    if (inputs / "before").exists():
        shutil.copytree(inputs / "before", out / "0.8.0")
    shutil.copy(inputs / "suite/bigscreen_probe.py", out)
    with tempfile.TemporaryDirectory() as work:
        for version in (NEW, BROKEN, CRASHING):
            make(version, inputs, out, Path(work), suite, build=platform != "alpine")
        if platform != "unknown":  # nothing is built there
            make(UNBUILDABLE, inputs, out, Path(work), suite, build=False)
    pinned(suite, out)
    run("chmod", "-R", "a+rX", out)


if __name__ == "__main__":
    main(sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3]))
