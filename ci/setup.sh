#!/bin/sh
# ci/setup.sh test|lint|kwin|contract|sdk ...: run as root inside ubuntu:24.04. Adds the KDE neon
# "user" archive (the Qt the televisions run) and installs the packages of the given profiles.
# `contract` also installs the suite's contract kit (ci/contract-kit.txt) into /opt/kit-venv;
# `sdk` installs Qt 6.8.3 from the Qt SDK into /opt/qt with aqtinstall (ci/sdk.txt), for the
# release build and the tests on that Qt (with Qt Multimedia, which the tests' videos use; the
# release build does not link it).
# The keyring is vendored and pinned by hash; its primary key fingerprint is
# 444D ABCF 3667 D028 3F89 4EDD E6D4 7362 5575 1E5D.
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
echo "c4b8558bd2df11bfb3d35f736a2554cc62def7f40815520b3ee404bce4435412  $here/neon-archive-keyring.asc" | sha256sum -c -
install -D -m 644 "$here/neon-archive-keyring.asc" /etc/apt/keyrings/neon-archive-keyring.asc
printf 'Types: deb\nURIs: http://archive.neon.kde.org/user\nSuites: noble\nComponents: main\nSigned-By: /etc/apt/keyrings/neon-archive-keyring.asc\n' \
    > /etc/apt/sources.list.d/neon.sources
packages="build-essential cmake ninja-build pkg-config qt6-base-dev qt6-declarative-dev qt6-wayland-dev qt6-multimedia libwayland-dev dbus-daemon dbus-bin python3-venv"
for profile in "$@"; do
    case "$profile" in
        test) packages="$packages qt6-wayland libgl1-mesa-dri openssl ca-certificates curl" ;;
        lint) packages="$packages shellcheck" ;;
        kwin) packages="$packages kwin-wayland libegl-mesa0" ;;
        contract) packages="$packages git" ;;
        sdk) packages="$packages git binutils libgl-dev libegl-dev libxkbcommon-dev libfontconfig1-dev" ;;
        *) echo "unknown profile: $profile" >&2; exit 2 ;;
    esac
done
export DEBIAN_FRONTEND=noninteractive
apt-get update
# shellcheck disable=SC2086
apt-get install -y --no-install-recommends $packages
python3 -m venv /opt/ci-venv && /opt/ci-venv/bin/pip install --quiet -r "$here/requirements.txt"
ln -sf /opt/ci-venv/bin/gcovr /usr/local/bin/gcovr
ln -sf /opt/ci-venv/bin/clang-format /usr/local/bin/clang-format
case " $* " in
    *" contract "*)
        python3 -m venv /opt/kit-venv && /opt/kit-venv/bin/pip install --quiet -r "$here/contract-kit.txt"
        ln -sf /opt/kit-venv/bin/bigscreen-contract /usr/local/bin/bigscreen-contract ;;
esac
case " $* " in
    *" sdk "*)
        [ -d /opt/qt/6.8.3/gcc_64 ] || {
            python3 -m venv /opt/aqt-venv && /opt/aqt-venv/bin/pip install --quiet -r "$here/sdk.txt"
            /opt/aqt-venv/bin/aqt install-qt linux desktop 6.8.3 linux_gcc_64 -m qtmultimedia -O /opt/qt
        } ;;
esac
