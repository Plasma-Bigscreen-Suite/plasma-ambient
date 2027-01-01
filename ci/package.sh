#!/bin/sh
# ci/package.sh VERSION: the release files in dist/: the source tarball (with a VERSION file), the
# x86_64 tarball built against the oldest supported Qt (6.8.3 from the Qt SDK in /opt/qt, see
# `ci/setup.sh sdk`), artifacts.json (what the programs need, read from them), get.sh and
# SHA256SUMS. Runs in ubuntu:24.04, the televisions' base. Fails
# when a program uses private Qt API, carries a test hook or an RPATH, or does not start on Qt
# 6.8.3, and when the suite (ci/suite.txt) would not accept artifacts.json or services.json. In CI,
# package.yml then checks the symbol versions the programs need.
set -eu
version=$1
case "$version" in
    [0-9]*.[0-9]*.[0-9]*) ;;
    *) echo "usage: ci/package.sh MAJOR.MINOR.PATCH" >&2; exit 2 ;;
esac
qt=${QT_SDK:-/opt/qt/6.8.3/gcc_64}
name=plasma-ambient-$version
dist=$(pwd)/dist
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
rm -rf "$dist"
mkdir -p "$dist"

# 1. The source, as committed, plus its version.
git archive --format=tar --prefix="$name/" HEAD >"$work/source.tar"
mkdir "$work/$name"
echo "$version" >"$work/$name/VERSION"
tar -rf "$work/source.tar" -C "$work" "$name/VERSION"
gzip -n -9 <"$work/source.tar" >"$dist/$name-source.tar.gz"

# 2. The programs, built with the SDK's Qt.
generator=
command -v ninja >/dev/null 2>&1 && generator="-G Ninja"
# shellcheck disable=SC2086
cmake -S . -B "$work/build" $generator -DCMAKE_BUILD_TYPE=Release -DAMBIENT_TESTS=OFF \
    -DAMBIENT_VERSION="$version" -DCMAKE_PREFIX_PATH="$qt" -DCMAKE_INSTALL_PREFIX="$work/$name-x86_64"
cmake --build "$work/build" -j"$(nproc)"
cmake --install "$work/build" --strip
tree=$work/$name-x86_64
grep -qx "version=$version" "$tree/share/plasma-ambient/BUILD_INFO"
grep -qx "qt=6.8.3" "$tree/share/plasma-ambient/BUILD_INFO" || {
    echo "not built with the Qt SDK:" >&2
    cat "$tree/share/plasma-ambient/BUILD_INFO" >&2
    exit 1
}
LD_LIBRARY_PATH="$qt/lib" LD_BIND_NOW=1 QT_QPA_PLATFORM=offscreen "$tree/bin/plasma-ambient-service" --self-check
for program in "$tree"/bin/*; do
    if objdump -T "$program" | grep -q Qt_6_PRIVATE_API; then
        echo "$program uses private Qt API" >&2
        exit 1
    fi
    if grep -q PLASMA_AMBIENT_IDLE_FIFO "$program"; then
        echo "$program contains a test hook" >&2
        exit 1
    fi
    if readelf -d "$program" | grep -qE 'RPATH|RUNPATH'; then
        echo "$program has an RPATH" >&2
        exit 1
    fi
done
# The installer's own question about these programs, with the television's awk (mawk): they fit where
# the SDK's Qt is found, and where it is not, that is what is named.
check_fit() {
    mawk -f packaging/fits.awk "$(command -v tar)" "$(command -v od)" "$(command -v mawk)" /bin/sh -- "$tree"/bin/*
}
said=$(LC_ALL=C LD_LIBRARY_PATH="$qt/lib" check_fit) && [ -z "$said" ] || {
    echo "fits.awk under mawk refuses programs that start here: $said" >&2
    exit 1
}
if said=$(LC_ALL=C LD_LIBRARY_PATH='' check_fit) ||
    ! printf '%s\n' "$said" | grep "^binary\.library-missing.*plasma-ambient-service: libQt6Core\.so\.6 is not installed\$"; then
    echo "fits.awk under mawk does not miss Qt 6: $said" >&2
    exit 1
fi
echo "fits.awk under mawk: fits with Qt 6.8.3, and Qt is missed without it"
tar -C "$work" -czf "$dist/$name-x86_64.tar.gz" "$name-x86_64"

# 3. What the programs need, for the suite's choice before a download. The compiler was given no
# processor, so its own default is what they are for.
march=$(c++ -Q --help=target | sed -n 's/^[[:space:]]*-march=[[:space:]]*\([^[:space:]]*\).*/\1/p')
[ "$march" = x86-64 ] || { echo "the compiler builds for $march, not for every x86_64" >&2; exit 1; }
sh ci/suite.sh "$work/suite"
python3 -I ci/artifacts.py --suite "$work"/suite/bigscreen-suite-*.pyz --version "$version" \
    --cpu-level x86-64-v1 "$dist"
SUITE_PROBE="$work/suite/bigscreen_probe.py" python3 tests/portable/test_fits.py

# 4. The installer that fetches them, and the checksums.
cp packaging/get.sh "$dist/get.sh"
(cd "$dist" && sha256sum "$name-source.tar.gz" "$name-x86_64.tar.gz" artifacts.json get.sh >SHA256SUMS)
ls -l "$dist"
