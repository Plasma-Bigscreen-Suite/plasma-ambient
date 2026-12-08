#!/bin/sh
# Installs Plasma Ambient for the current user, from an unpacked release or from source. Nothing
# here runs as root. A release is staged and checked under releases/<version> before anything
# installed is touched; `current` is switched in one rename.
#
#   install.sh [--from DIR] [--source-tarball FILE] [--no-auto-update] [--stage-only]
#   install.sh --activate VERSION
#   install.sh --uninstall
#
# Exit status: 0 done, 1 failed (nothing installed was changed), 2 usage, 76 the prebuilt binaries
# do not fit and no source was given (get.sh then downloads the source and asks again).
# PLASMA_AMBIENT_FORCE_SOURCE=1 builds from source even when the prebuilt binaries fit.
set -eu

usage() {
    cat <<'USAGE'
Usage: install.sh [options]
  --from DIR             an unpacked release (bin/, share/, BUILD_INFO); default: this script's
  --source-tarball FILE  the release's source, built when the prebuilt binaries do not fit
  --no-auto-update       leave the daily update timer off
  --stage-only           put the release beside the running one, switch nothing
  --activate VERSION     switch to a staged release and restart the service
  --uninstall            remove Plasma Ambient; ~/.config/plasma-ambient stays
  -h, --help             this text
USAGE
}

say() { printf '%s\n' "$*"; }
fail() {
    printf 'install.sh: %s\n' "$*" >&2
    exit 1
}

# True when the dot-separated version $1 is at least $2.
ver_ge() {
    a=$1
    b=$2
    while [ -n "$a$b" ]; do
        x=${a%%.*}
        y=${b%%.*}
        if [ "$a" = "$x" ]; then a=; else a=${a#*.}; fi
        if [ "$b" = "$y" ]; then b=; else b=${b#*.}; fi
        x=$(printf '%s' "$x" | tr -cd '0-9')
        y=$(printf '%s' "$y" | tr -cd '0-9')
        [ "${x:-0}" -gt "${y:-0}" ] && return 0
        [ "${x:-0}" -lt "${y:-0}" ] && return 1
    done
    return 0
}

# The Qt the programs will run with.
runtime_qt() {
    if command -v qtpaths6 >/dev/null 2>&1; then
        qtpaths6 --qt-version 2>/dev/null && return 0
    fi
    if command -v qmake6 >/dev/null 2>&1; then
        qmake6 -query QT_VERSION 2>/dev/null && return 0
    fi
    return 0
}

info_value() {
    sed -n "s/^$1=//p" "$2" | head -n 1
}

valid_version() {
    case "$1" in
        '' | */* | .* | *' '*) return 1 ;;
        [0-9]*.[0-9]*.[0-9]*) return 0 ;;
        *) return 1 ;;
    esac
}

data=${XDG_DATA_HOME:-$HOME/.local/share}/plasma-ambient
config=${XDG_CONFIG_HOME:-$HOME/.config}
units=$config/systemd/user
bin=$HOME/.local/bin
dbus_dir=${XDG_DATA_HOME:-$HOME/.local/share}/dbus-1/services
apps_dir=${XDG_DATA_HOME:-$HOME/.local/share}/applications
packages="cmake g++ qt6-base-dev qt6-declarative-dev qt6-wayland-dev libwayland-dev"

from=
source_tarball=
auto_update=1
stage_only=0
activate=
uninstall=0
while [ $# -gt 0 ]; do
    case "$1" in
        --from | --source-tarball | --activate)
            [ $# -ge 2 ] || { usage >&2; exit 2; }
            case "$1" in
                --from) from=$2 ;;
                --source-tarball) source_tarball=$2 ;;
                --activate) activate=$2 ;;
            esac
            shift
            ;;
        --no-auto-update) auto_update=0 ;;
        --stage-only) stage_only=1 ;;
        --uninstall) uninstall=1 ;;
        -h | --help)
            usage
            exit 0
            ;;
        *)
            printf 'install.sh: unknown option %s\n' "$1" >&2
            usage >&2
            exit 2
            ;;
    esac
    shift
done

[ "$(id -u)" != 0 ] || fail "run this as the television's user, not as root"

if [ "$uninstall" = 1 ]; then
    for unit in plasma-ambient-update.timer plasma-ambient.service; do
        if [ -f "$units/$unit" ] && ! systemctl --user disable --now "$unit"; then
            fail "could not stop $unit; installed files were kept. Fix the user service error and retry --uninstall"
        fi
    done
    rm -f "$units/plasma-ambient.service" "$units/plasma-ambient-update.service" \
        "$units/plasma-ambient-update.timer" "$dbus_dir/org.bigscreen.Ambient.service" \
        "$apps_dir/plasma-ambient.desktop" "$apps_dir/plasma-ambient-url.desktop" "$bin/plasma-ambient"
    rm -rf "$data"
    systemctl --user daemon-reload 2>/dev/null || true
    say "Plasma Ambient is removed. Its settings stay in $config/plasma-ambient and its pictures in"
    say "${XDG_CACHE_HOME:-$HOME/.cache}/plasma-ambient; remove those folders too to forget everything."
    exit 0
fi

# Writes the units, the D-Bus activation file and the desktop entries of release $1.
render() {
    share=$1/share/plasma-ambient
    mkdir -p "$units" "$dbus_dir" "$apps_dir" "$bin"
    for unit in plasma-ambient.service plasma-ambient-update.service; do
        sed -e "s|@DATA@|$data|g" "$share/systemd/$unit.in" >"$units/$unit"
    done
    cp "$share/systemd/plasma-ambient-update.timer" "$units/plasma-ambient-update.timer"
    sed -e "s|@DATA@|$data|g" "$share/dbus/org.bigscreen.Ambient.service.in" \
        >"$dbus_dir/org.bigscreen.Ambient.service"
    for entry in plasma-ambient.desktop plasma-ambient-url.desktop; do
        sed -e "s|@BIN@|$bin|g" "$share/applications/$entry.in" >"$apps_dir/$entry"
    done
}

# Points `current` at release $1 in one rename, and everything that names it.
switch_to() {
    ln -sfn "$1" "$data/current.new"
    mv -T "$data/current.new" "$data/current"
    render "$1"
    ln -sfn "$data/current/bin/plasma-ambient" "$bin/plasma-ambient.new"
    mv -T "$bin/plasma-ambient.new" "$bin/plasma-ambient"
    systemctl --user daemon-reload
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database "$apps_dir" || true
    fi
    if command -v xdg-mime >/dev/null 2>&1; then
        xdg-mime default plasma-ambient-url.desktop x-scheme-handler/plasma-ambient || true
    fi
}

# Keeps the current and the previous release ($1), removes older ones.
prune() {
    for dir in "$data/releases"/*; do
        [ -d "$dir" ] || continue
        [ "$dir" = "$(readlink "$data/current")" ] || [ "$dir" = "$1" ] || rm -rf "$dir"
    done
}

if [ -n "$activate" ]; then
    valid_version "$activate" || fail "not a version: $activate"
    target=$data/releases/$activate
    [ -x "$target/bin/plasma-ambient-service" ] || fail "release $activate is not staged"
    previous=$(readlink "$data/current" 2>/dev/null || true)
    switch_to "$target"
    systemctl --user restart plasma-ambient.service
    prune "$previous"
    say "Plasma Ambient $activate is active."
    exit 0
fi

# What to install: an unpacked release (--from, or the release this script came with), or the
# source tree this script is part of.
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
source_dir=
if [ -n "$from" ]; then
    release=$(CDPATH='' cd -- "$from" && pwd)
elif [ -f "$here/BUILD_INFO" ]; then
    release=$(CDPATH='' cd -- "$here/../.." && pwd)
else
    release=
    source_dir=$(CDPATH='' cd -- "$here/.." && pwd)
fi
if [ -n "$release" ]; then
    info=$release/share/plasma-ambient/BUILD_INFO
    [ -f "$info" ] || fail "$release is not a Plasma Ambient release"
    version=$(info_value version "$info")
    qt=$(info_value qt "$info")
    arch=$(info_value arch "$info")
else
    version=0.0.0-dev
    [ -f "$source_dir/VERSION" ] && version=$(head -n 1 "$source_dir/VERSION")
    qt=
    arch=
fi
valid_version "$version" || fail "cannot tell which version this is"

mkdir -p "$data/releases"
stage=$data/releases/$version.new
work=$(mktemp -d "${TMPDIR:-/tmp}/plasma-ambient-install.XXXXXX")
cleanup() {
    rm -rf "$work" "$stage"
}
trap cleanup EXIT
rm -rf "$stage"

self_check() {
    LD_BIND_NOW=1 QT_QPA_PLATFORM=offscreen "$stage/bin/plasma-ambient-service" --self-check >/dev/null 2>&1
}

# Why the prebuilt binaries cannot be used; empty when they can.
prebuilt_problem() {
    [ -n "$release" ] || { echo "there are no prebuilt binaries here"; return; }
    [ -z "${PLASMA_AMBIENT_FORCE_SOURCE:-}" ] || { echo "PLASMA_AMBIENT_FORCE_SOURCE is set"; return; }
    [ "$(uname -m)" = "$arch" ] || { echo "they are for $arch, this is $(uname -m)"; return; }
    have=$(runtime_qt)
    { [ -n "$have" ] && ver_ge "$have" "$qt"; } || { echo "they need Qt $qt or newer, this has ${have:-no Qt}"; return; }
}

cannot_build() {
    say "Plasma Ambient $version cannot be installed: $1." >&2
    say "To build it from source, install the tools once:" >&2
    say "  sudo apt install $packages" >&2
    say "Nothing that was installed before has been changed." >&2
    exit 1
}

build_from_source() {
    src=$source_dir
    if [ -z "$src" ]; then
        if [ -z "$source_tarball" ]; then
            say "The source of Plasma Ambient $version is needed."
            exit 76
        fi
        [ -f "$source_tarball" ] || cannot_build "$source_tarball does not exist"
        mkdir "$work/source"
        tar -xzf "$source_tarball" -C "$work/source" --strip-components=1 ||
            cannot_build "the source cannot be unpacked"
        src=$work/source
    fi
    if ! command -v cmake >/dev/null 2>&1 || ! { command -v c++ >/dev/null 2>&1 || command -v g++ >/dev/null 2>&1; }; then
        cannot_build "cmake and a C++ compiler are needed to build it"
    fi
    say "Building Plasma Ambient $version from source (this takes a few minutes)"
    rm -rf "$stage"
    cmake -S "$src" -B "$work/build" -DCMAKE_BUILD_TYPE=Release -DAMBIENT_TESTS=OFF \
        -DAMBIENT_VERSION="$version" -DCMAKE_INSTALL_PREFIX="$stage" >"$work/build.log" 2>&1 ||
        cannot_build "the build could not be configured (are the Qt 6.8 development files there?)"
    cmake --build "$work/build" -j"$(nproc 2>/dev/null || echo 2)" >>"$work/build.log" 2>&1 ||
        { tail -n 20 "$work/build.log" >&2; cannot_build "the build failed"; }
    cmake --install "$work/build" >>"$work/build.log" 2>&1 || cannot_build "the build could not be installed"
    self_check || cannot_build "the programs it built do not start"
}

# 1. Stage: the prebuilt binaries when they fit and start, else a build from source.
problem=$(prebuilt_problem)
if [ -z "$problem" ]; then
    mkdir -p "$stage"
    cp -R "$release/bin" "$release/share" "$stage/"
    self_check || problem="they do not start here"
fi
if [ -n "$problem" ]; then
    say "Not using the prebuilt binaries: $problem."
    build_from_source
fi

# 2. Keep it under its version. A release of the same version that is running is replaced only
# when it is switched to below; until then the staged copy waits beside it.
target=$data/releases/$version
current=$(readlink "$data/current" 2>/dev/null || true)
if [ "$current" = "$target" ]; then
    rm -rf "$target.old"
    mv "$target" "$target.old"
    mv "$stage" "$target"
    rm -rf "$target.old"
else
    rm -rf "$target"
    mv "$stage" "$target"
fi

if [ "$stage_only" = 1 ]; then
    say "Plasma Ambient $version is staged."
    exit 0
fi

# 3. Switch, start, and keep the previous release for a rollback.
switch_to "$target"
systemctl --user enable plasma-ambient.service
systemctl --user restart plasma-ambient.service
if [ "$auto_update" = 1 ]; then
    systemctl --user enable --now plasma-ambient-update.timer
else
    systemctl --user disable --now plasma-ambient-update.timer 2>/dev/null || true
fi
# Reinstalling the running version adds no release, so the rollback one stays.
[ "$current" = "$target" ] || prune "$current"
say "Plasma Ambient $version is installed."
