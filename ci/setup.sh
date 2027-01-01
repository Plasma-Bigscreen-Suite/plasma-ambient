#!/bin/sh
# ci/setup.sh test|lint|kwin|contract|ccache|sdk ...: run as root inside CI's containers, installs
# the packages of the given profiles from the distribution's own archive.
#   Fedora (test, lint, kwin, contract): the desktop jobs, on Fedora's Qt and KWin.
#   Ubuntu 24.04 (sdk, or test sdk): the release build and the tests on the Qt the release is
#   built with, Qt 6.8.3 from the Qt SDK (aqtinstall, ci/sdk.txt) in /opt/qt. Ubuntu supplies the
#   compiler, CMake, the Wayland scanner and the system libraries that Qt links; its own Qt is
#   too old and is not used.
# `contract` also installs the suite's contract kit (ci/contract-kit.txt), `ccache` the compiler
# cache of ci.yml's test jobs. No job that builds or installs a release asks for that one.
# KDE neon's packages are installed by the neon-live workflow only, which is not required.
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
# shellcheck source=/dev/null
. /etc/os-release
profiles=" $* "
has() { case "$profiles" in *" $1 "*) return 0 ;; *) return 1 ;; esac; }
[ $# -gt 0 ] || { echo "usage: ci/setup.sh test|lint|kwin|contract|ccache|sdk ..." >&2; exit 2; }
for profile in "$@"; do
    case "$ID:$profile" in
        fedora:test | fedora:lint | fedora:kwin | fedora:contract | fedora:ccache | \
            ubuntu:test | ubuntu:sdk | ubuntu:ccache) ;;
        *) echo "no profile $profile on $ID" >&2; exit 2 ;;
    esac
done

if [ "$ID" = fedora ]; then
    # make: what CMake uses in a source install on the television, where Ninja need not be there.
    packages="gcc-c++ cmake make ninja-build pkgconf-pkg-config wayland-devel qt6-qtbase-devel
        qt6-qtdeclarative-devel qt6-qtwayland-devel qt6-qtmultimedia dbus-daemon dbus-tools
        python3-pip git findutils tar gzip gawk coreutils"
    ! has test || packages="$packages mesa-dri-drivers dejavu-sans-fonts openssl curl"
    ! has contract || packages="$packages python3.12"
    ! has lint || packages="$packages ShellCheck"
    ! has ccache || packages="$packages ccache"
    ! has kwin || packages="$packages kwin mesa-dri-drivers mesa-libEGL libcap util-linux shadow-utils"
    # shellcheck disable=SC2086
    dnf -y -q install --setopt=install_weak_deps=False $packages
    if has kwin; then
        # A container has no CAP_SYS_NICE, and the kernel refuses a program that asks for it.
        kwin=$(command -v kwin_wayland)
        [ -z "$(getcap "$kwin")" ] || setcap -r "$kwin"
    fi
else
    has sdk || { echo "Ubuntu's Qt is too old: add the profile sdk" >&2; exit 2; }
    # From libgl1 on: what the SDK's Qt, its FFmpeg media backend and the tests need at run time.
    packages="build-essential cmake ninja-build pkg-config binutils git ca-certificates curl openssl
        python3-venv dbus-daemon dbus-bin libwayland-dev libgl-dev libegl-dev libxkbcommon-dev
        libfontconfig1-dev libgl1 libegl1 libopengl0 libgl1-mesa-dri libglib2.0-0t64
        libdbus-1-3 libgssapi-krb5-2 libpulse0 libx11-6 libxext6 libxrandr2 libdrm2 libva2
        libva-drm2 libva-x11-2 fonts-dejavu-core"
    ! has ccache || packages="$packages ccache"
    export DEBIAN_FRONTEND=noninteractive
    apt-get update
    # shellcheck disable=SC2086
    apt-get install -y --no-install-recommends $packages
fi

if has contract; then
    sh "$here/tools.sh" contract
else
    sh "$here/tools.sh"
fi

if has sdk; then
    qt=/opt/qt/6.8.3/gcc_64
    [ -d "$qt" ] || {
        python3 -m venv /opt/aqt-venv && /opt/aqt-venv/bin/pip install --quiet -r "$here/sdk.txt"
        # Qt Multimedia is for the tests' videos; the release build does not link it.
        /opt/aqt-venv/bin/aqt install-qt linux desktop 6.8.3 linux_gcc_64 -m qtmultimedia -O /opt/qt
    }
    # A library the SDK's Qt needs and Ubuntu did not install would only show as a test that
    # behaves oddly (a video that never starts): name it here instead.
    for library in Gui DBus Network Qml Quick QuickControls2 WaylandClient Multimedia; do
        ldd "$qt/lib/libQt6$library.so.6"
    done >/tmp/sdk-libraries
    for plugin in platforms/libqoffscreen.so multimedia/libffmpegmediaplugin.so tls/libqopensslbackend.so; do
        ldd "$qt/plugins/$plugin"
    done >>/tmp/sdk-libraries
    if grep 'not found' /tmp/sdk-libraries | sort -u | grep .; then
        echo "the Qt SDK needs the libraries above" >&2
        exit 1
    fi
fi
