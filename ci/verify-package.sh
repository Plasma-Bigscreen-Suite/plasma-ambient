#!/bin/sh
# ci/verify-package.sh VERSION: installs dist/ the way a television does, after `ci/setup.sh test
# kwin` has put the KDE neon Qt in place: get.sh from a file:// release, as an ordinary user with
# a stub systemctl and a fresh home each time. The prebuilt programs must install and start; a
# forced build from the source tarball must too; the installed service must see idleness under
# a virtual KWin (it runs on a newer Qt than it was built with).
set -eu
version=$1
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
chmod 755 "$work"

# The release as GitHub serves it: <releases>/download/v<version>/<file>.
mkdir -p "$work/releases/download/v$version" "$work/stubs"
cp dist/* "$work/releases/download/v$version/"
# The stub expands its arguments when it runs, not here.
# shellcheck disable=SC2016
printf '#!/bin/sh\necho "systemctl $*" >>"$HOME/systemctl.log"\n' >"$work/stubs/systemctl"
chmod -R a+rX "$work"
chmod 755 "$work/stubs/systemctl"
id ambient >/dev/null 2>&1 || useradd --create-home ambient

# install HOME [VARIABLE=VALUE...]: get.sh as the user `ambient`; prints its output.
install_as_user() {
    home=$1
    shift
    mkdir -p "$home"
    chown ambient "$home"
    runuser -u ambient -- env -i PATH="$work/stubs:/usr/bin:/bin" HOME="$home" LANG=C.UTF-8 \
        PLASMA_AMBIENT_RELEASES="file://$work/releases" PLASMA_AMBIENT_VERSION="v$version" "$@" \
        sh "$work/releases/download/v$version/get.sh" 2>&1
}

check_installed() {
    home=$1
    test "$(readlink "$home/.local/share/plasma-ambient/current")" = \
        "$home/.local/share/plasma-ambient/releases/$version"
    test "$(runuser -u ambient -- "$home/.local/bin/plasma-ambient" --version)" = \
        "plasma-ambient $version"
    grep -q "systemctl --user restart plasma-ambient.service" "$home/systemctl.log"
}

echo "== prebuilt"
output=$(install_as_user "$work/prebuilt") || { echo "$output"; exit 1; }
echo "$output"
case "$output" in *"Building Plasma Ambient"*) echo "the prebuilt programs were not used" >&2; exit 1 ;; esac
check_installed "$work/prebuilt"

echo "== idleness under KWin, prebuilt service"
bash "$here/../tests/integration/test_idle_compositor.sh" \
    "$work/prebuilt/.local/share/plasma-ambient/current/bin/plasma-ambient-service"

echo "== from source"
output=$(install_as_user "$work/source" PLASMA_AMBIENT_FORCE_SOURCE=1) || { echo "$output"; exit 1; }
echo "$output"
case "$output" in *"Building Plasma Ambient $version from source"*) ;; *) echo "no source build" >&2; exit 1 ;; esac
check_installed "$work/source"
echo "the release files install and start, prebuilt and from source"
