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
# PLASMA_AMBIENT_FORCE_SOURCE=1 builds from source even when the prebuilt binaries fit. Into the file
# PLASMA_AMBIENT_REPORT names, if any, goes one line that says why this release cannot be installed;
# a release that was built here says why in its share/plasma-ambient/BUILT_HERE. The updater writes
# both into its record. A release whose build failed here is in build-failed in the data folder, with
# the reason: the nightly update does not build it again. no-auto-update there remembers that option.
#
# Whether prebuilt binaries fit is read from the files (fits.awk) before any of them is run. What
# runs the services is found out by choose_services below: unit files that are there stay in use, and
# else the suite says it with BIGSCREEN_SERVICE_BACKEND (its docs/contracts.md, section 19). No
# distribution is asked for by name: package managers only word the instructions this prints.
set -eu

usage() {
    cat <<'USAGE'
Usage: install.sh [options]
  --from DIR             an unpacked release (bin/, share/, BUILD_INFO); default: this script's
  --source-tarball FILE  the release's source, built when the prebuilt binaries do not fit
  --no-auto-update       turn the nightly update off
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

have() { command -v "$1" >/dev/null 2>&1; }

# Runs fits.awk, which compares programs with this system by reading them. Arguments: its last ones.
fits() {
    for tool in tar od awk sh; do
        path=$(command -v "$tool") && set -- "$path" "$@"
    done
    LC_ALL=C awk -f "$here/fits.awk" "$@"
}

# The Qt the programs will run with.
runtime_qt() {
    if command -v qtpaths6 >/dev/null 2>&1; then
        qtpaths6 --qt-version 2>/dev/null && return 0
    fi
    if command -v qmake6 >/dev/null 2>&1; then
        qmake6 -query QT_VERSION 2>/dev/null && return 0
    fi
    # Qt's tools have other names or are not installed: the newest version its library defines.
    minor=$(fits --highest libQt6Core.so.6 Qt_6. 2>/dev/null) && echo "6.$minor"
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
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)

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

# What runs the services: sets `services` to
#   systemd  its user manager: unit files and systemctl, as it always was
#   suite    `bigscreen-suite service`, which does what systemctl would on any other system
#   none     nothing here; the person is told so
# `called` to 1 when the suite runs this script: it starts and stops the services itself then; and
# `leaving` to 1 when systemd has them and it was asked that it gives them up.
# services.json in the data folder is the record that it is not systemd, and its "backend" which of
# the other two: the programs read it too.
suite_command=$bin/bigscreen-suite
called=0
leaving=0
# The suite puts its command there and nowhere else, and the programs look there (suiteservice.cpp).
find_suite() { [ -x "$suite_command" ]; }
# How the suite answers for unit $1: 0 it is up, 3 it is not, 4 it does not know it, else it cannot
# say (a suite from before `service`), or nothing the suite could start runs it here (9).
suite_status() {
    answer=$("$suite_command" service status "$1" --json 2>/dev/null) && code=0 || code=$?
    case "$(printf '%s' "$answer" | tr -d '[:space:]')" in
        *'"backend":"none"'* | *'"backend":"systemd-user"'*) return 9 ;;
    esac
    return "$code"
}
suite_knows() {
    suite_status "$1" && code=0 || code=$?
    [ "$code" = 0 ] || [ "$code" = 3 ]
}
# What services.json says runs the services; one without "backend" is from the suite.
recorded() {
    case "$(tr -d '[:space:]' <"$data/services.json")" in
        *'"backend":"none"'*) echo none ;;
        *) echo suite ;;
    esac
}
choose_services() {
    wanted=${BIGSCREEN_SERVICE_BACKEND:-}
    [ -z "$wanted" ] || called=1
    # What an installation has, stays: a shell in a container, over ssh or under su may not see it,
    # and neither may a suite that runs there. Leaving systemd takes the word of the person, as in
    # the suite: the exact name of what runs the services instead, or auto, which never means none.
    if [ -f "$units/plasma-ambient.service" ]; then
        case "$wanted:${BIGSCREEN_SUITE_SERVICE_BACKEND:-}" in
            systemd-user:* | :*) ;;
            "$wanted:$wanted") leaving=1 ;;
            none:*) wanted=refused ;;
            *:auto) leaving=1 ;;
            *) wanted=refused ;;
        esac
        [ "$wanted" != refused ] ||
            fail "systemd runs the services of this installation, and BIGSCREEN_SERVICE_BACKEND is $BIGSCREEN_SERVICE_BACKEND.
Nothing was changed. To take them from systemd on purpose:
  BIGSCREEN_SUITE_SERVICE_BACKEND=$BIGSCREEN_SERVICE_BACKEND bigscreen-suite install"
        if [ "$leaving" = 0 ]; then
            services=systemd
            have systemctl || [ "$called" = 1 ] ||
                fail "systemd runs the services of this installation, and there is no systemctl here.
Nothing was changed. If this system has no systemd any more, let the suite take them over:
  BIGSCREEN_SUITE_SERVICE_BACKEND=auto bigscreen-suite install"
            return
        fi
    fi
    if [ "$called" = 1 ]; then
        case "$wanted" in
            systemd-user) services=systemd ;;
            none) services=none ;;
            *) services=suite ;;
        esac
    elif [ -n "$activate" ] && [ -f "$data/services.json" ]; then
        # A switch changes the release, not who runs it: a suite that does not answer now fails it.
        services=$(recorded)
        [ "$services" = suite ] || ! find_suite || ! suite_knows plasma-ambient.service || services=suite
    elif [ -f "$data/services.json" ] && find_suite && suite_knows plasma-ambient.service; then
        services=suite
    elif systemctl --user show-environment >/dev/null 2>&1; then
        services=systemd
    elif find_suite; then
        suite_status plasma-ambient.service && code=0 || code=$?
        case "$code" in
            0 | 3 | 4) services=suite ;;
            *) services=none ;;
        esac
    else
        services=none
    fi
}
# Stops the units and takes them out of systemd, before anything of theirs is removed: a unit whose
# file is gone cannot be disabled, and its links stay.
leave_systemd() {
    if systemctl --user show-environment >/dev/null 2>&1; then
        for unit in plasma-ambient-update.timer plasma-ambient.service; do
            [ ! -f "$units/$unit" ] || systemctl --user disable --now "$unit" ||
                fail "could not disable $unit; systemd keeps the services, and nothing was switched"
        done
    fi
    # Without a manager that answers, its links go by hand.
    for link in "$units"/*.wants/plasma-ambient.service "$units"/*.wants/plasma-ambient-update.timer; do
        [ -L "$link" ] || continue
        rm -f "$link"
        rmdir "${link%/*}" 2>/dev/null || true
    done
}
# What systemctl --user does elsewhere: suite_service VERB UNIT.
suite_service() {
    [ -x "$suite_command" ] || { say "bigscreen-suite was not found, so $2 could not be asked to $1." >&2; return 1; }
    "$suite_command" service "$1" "$2"
}

if [ "$uninstall" = 1 ]; then
    described=0
    [ ! -f "$data/services.json" ] || described=1
    if [ "$described" = 1 ] && [ -z "${BIGSCREEN_SERVICE_BACKEND:-}" ] && find_suite; then
        for unit in plasma-ambient-update.timer plasma-ambient.service; do
            if suite_knows "$unit" && ! suite_service disable "$unit"; then
                fail "could not stop $unit; installed files were kept. Fix the service error and retry --uninstall"
            fi
        done
    fi
    for unit in plasma-ambient-update.timer plasma-ambient.service; do
        if [ -f "$units/$unit" ] && ! systemctl --user disable --now "$unit"; then
            fail "could not stop $unit; installed files were kept. Fix the user service error and retry --uninstall"
        fi
    done
    rm -f "$units/plasma-ambient.service" "$units/plasma-ambient-update.service" \
        "$units/plasma-ambient-update.timer" "$dbus_dir/org.bigscreen.Ambient.service" \
        "$apps_dir/plasma-ambient.desktop" "$apps_dir/plasma-ambient-url.desktop" "$bin/plasma-ambient"
    rm -rf "$data"
    [ "$described" = 1 ] || systemctl --user daemon-reload 2>/dev/null || true
    say "Plasma Ambient is removed. Its settings stay in $config/plasma-ambient and its pictures in"
    say "${XDG_CACHE_HOME:-$HOME/.cache}/plasma-ambient; remove those folders too to forget everything."
    exit 0
fi

# Writes the units and the D-Bus activation file of release $1, or without systemd its description
# of the services; what it needs, and the desktop entries.
render() {
    share=$1/share/plasma-ambient
    mkdir -p "$apps_dir" "$bin"
    if [ "$services" = systemd ]; then
        mkdir -p "$units" "$dbus_dir"
        for unit in plasma-ambient.service plasma-ambient-update.service; do
            sed -e "s|@DATA@|$data|g" "$share/systemd/$unit.in" >"$units/$unit"
        done
        cp "$share/systemd/plasma-ambient-update.timer" "$units/plasma-ambient-update.timer"
        sed -e "s|@DATA@|$data|g" "$share/dbus/org.bigscreen.Ambient.service.in" \
            >"$dbus_dir/org.bigscreen.Ambient.service"
        rm -f "$data/services.json"
    else
        # The folder as JSON text, then as sed's replacement.
        folder=$(printf '%s' "$data" | sed -e 's/[\\"]/\\&/g' | sed -e 's/[\\&|]/\\&/g')
        sed -e "s|@DATA@|$folder|g" -e "s|@BACKEND@|$services|" "$share/services.json.in" >"$data/services.json.new"
        replace "$data/services.json.new" "$data/services.json"
        # Units that systemd gave up (leave_systemd) are not used, and D-Bus could start the service
        # through them only.
        rm -f "$units/plasma-ambient.service" "$units/plasma-ambient-update.service" \
            "$units/plasma-ambient-update.timer" "$dbus_dir/org.bigscreen.Ambient.service"
    fi
    # What this release needs, for the suite's `doctor`; one without it must not leave the last one's.
    if [ -f "$share/requirements.json" ]; then
        cp "$share/requirements.json" "$data/requirements.json.new"
        replace "$data/requirements.json.new" "$data/requirements.json"
    else
        rm -f "$data/requirements.json"
    fi
    for entry in plasma-ambient.desktop plasma-ambient-url.desktop; do
        sed -e "s|@BIN@|$bin|g" "$share/applications/$entry.in" >"$apps_dir/$entry"
    done
}

# Renames $1 over $2, also when $2 is a link to a folder: GNU's, busybox's and BSD's mv.
replace() {
    mv -T "$1" "$2" 2>/dev/null || mv -h "$1" "$2" 2>/dev/null || fail "could not write $2"
}

# Points `current` at release $1 in one rename, and everything that names it.
switch_to() {
    [ "$leaving" = 0 ] || leave_systemd
    ln -sfn "$1" "$data/current.new"
    replace "$data/current.new" "$data/current"
    render "$1"
    ln -sfn "$data/current/bin/plasma-ambient" "$bin/plasma-ambient.new"
    replace "$bin/plasma-ambient.new" "$bin/plasma-ambient"
    [ "$services" != systemd ] || systemctl --user daemon-reload
    [ "$leaving" = 0 ] || systemctl --user daemon-reload 2>/dev/null || true
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database "$apps_dir" || true
    fi
    if command -v xdg-mime >/dev/null 2>&1; then
        xdg-mime default plasma-ambient-url.desktop x-scheme-handler/plasma-ambient || true
    fi
}

# Whether the nightly update was switched off: in Ambient Settings, with systemctl or with
# --no-auto-update. Only an installation from nothing turns it on, and one that did not get as far as
# the timer (unfinished) switched nothing off. What runs the timer knows best; where nothing does,
# no-auto-update in the data folder says it, for the day something will.
unfinished=$data/unfinished
declined=$data/no-auto-update
switched_off() {
    timer=plasma-ambient-update.timer
    # The suite sets it itself after an installation that it asked for.
    [ "$services:$called" != suite:1 ] || return 1
    if [ ! -e "$unfinished" ]; then
        # Units that are there are asked also when systemd is about to give them up.
        if [ -e "$units/$timer" ]; then
            case "$(systemctl --user is-enabled "$timer" 2>/dev/null)" in
                disabled | masked*) return 0 ;;
                ?*) return 1 ;;
            esac
        elif [ "$services" = suite ] && suite_knows "$timer"; then
            case "$(printf '%s' "$answer" | tr -d '[:space:]')" in
                *'"enabled":false'*) return 0 ;;
                *) return 1 ;;
            esac
        fi
    fi
    [ -e "$declined" ]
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
    choose_services
    previous=$(readlink "$data/current" 2>/dev/null || true)
    switch_to "$target"
    case "$services" in
        systemd)
            # Starts by hand count for the unit's limit too: a release that ended again and again
            # would keep the one before, which the updater goes back to, from being started.
            systemctl --user reset-failed plasma-ambient.service 2>/dev/null || true
            systemctl --user restart plasma-ambient.service
            ;;
        suite) suite_service restart plasma-ambient.service ;;
        none) say "Nothing here restarts Plasma Ambient: log out and in, or start it again yourself." ;;
    esac
    prune "$previous"
    say "Plasma Ambient $activate is active."
    exit 0
fi

# What to install: an unpacked release (--from, or the release this script came with), or the
# source tree this script is part of.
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

[ "$stage_only" = 1 ] || choose_services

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

# Why the files of the prebuilt binaries do not fit this system; empty when nothing speaks against
# them. They are read, not run: another processor's or C library's program must not be started, and
# not under a compatibility layer either.
misfit() {
    { have awk && have od; } || { echo "they cannot be checked without awk and od"; return; }
    reasons=$(fits -- "$release"/bin/* 2>&1) && return
    echo "they do not fit this system: $(printf '%s\n' "$reasons" | awk -F '\t' '
        { printf "%s%s", (NR > 1 ? "; " : ""), (NF > 1 ? $2 : $0) }')"
}

# Why the prebuilt binaries cannot be used; empty when they can.
prebuilt_problem() {
    [ -n "$release" ] || { echo "there are no prebuilt binaries here"; return; }
    [ -z "${PLASMA_AMBIENT_FORCE_SOURCE:-}" ] || { echo "PLASMA_AMBIENT_FORCE_SOURCE is set"; return; }
    [ "$(uname -m)" = "$arch" ] || { echo "they are for $arch, this is $(uname -m)"; return; }
    have=$(runtime_qt)
    { [ -n "$have" ] && ver_ge "$have" "$qt"; } || { echo "they need Qt $qt or newer, this has ${have:-no Qt}"; return; }
    misfit
}

# How to install what building needs, in the words of the package manager that is here. The names
# are in capabilities.toml, by family; without a package manager it knows, what is needed is named
# with each project's address.
package_lines() {
    root="as root: "
    if have sudo; then root="sudo "; elif have doas; then root="doas "; fi
    family=
    prefix=
    after=
    if have nixos-rebuild; then
        family=nix
        command="add to environment.systemPackages in your NixOS configuration, then run nixos-rebuild switch:"
    elif [ -e "${AMBIENT_ROOT:-}/run/ostree-booted" ]; then
        family=rpm-fedora
        if have rpm-ostree; then
            command="${root}rpm-ostree install"
            after="then restart the computer"
        else
            command="add these packages to your image definition, rebuild the image and switch to it:"
        fi
    elif have transactional-update; then
        family=rpm-suse
        command="${root}transactional-update pkg install"
        after="then restart the computer"
    elif have zypper; then family=rpm-suse command="${root}zypper install"
    elif have dnf; then family=rpm-fedora command="${root}dnf install"
    elif have apk; then family=apk command="${root}apk add"
    elif have apt || have apt-get; then family=deb command="${root}apt install"
    elif have pacman; then family=pacman command="${root}pacman -S --needed"
    elif have xbps-install; then family=xbps command="${root}xbps-install -S"
    elif have emerge; then family=portage command="${root}emerge --ask"
    elif have nix; then family=nix prefix="nixpkgs#" command="nix profile install"
    fi
    if [ -z "$family" ]; then
        say "  install these with your system's package manager, or build them from source:"
        sed -n -e 's/^title = "\(.*\)"$/    \1:/p' -e 's/^source = "\(.*\)"$/      \1/p' "$here/capabilities.toml"
        return
    fi
    names=$(sed -n "s/^$family = \"\(.*\)\"\$/$prefix\1/p" "$here/capabilities.toml" | tr '\n' ' ')
    say "  $command ${names% }"
    [ -z "$after" ] || say "  $after"
}

# The nightly update runs this, not a person: systemd names the process it started, which is the
# updater (an older release's too), and the suite's job says it itself (services.json). A terminal may
# have systemd's variable from what it was started by, which is another program.
nightly() {
    [ -z "${PLASMA_AMBIENT_NIGHTLY:-}" ] || return 0
    case "${SYSTEMD_EXEC_PID:-}" in '' | *[!0-9]*) return 1 ;; esac
    case "$(tr '\0' ' ' 2>/dev/null <"${AMBIENT_ROOT:-}/proc/$SYSTEMD_EXEC_PID/cmdline")" in
        *"/plasma-ambient update "*) return 0 ;;
    esac
    return 1
}

report() { [ -z "${PLASMA_AMBIENT_REPORT:-}" ] || printf '%s\n' "$1" >"$PLASMA_AMBIENT_REPORT"; }

# The tools were there and building this release failed all the same: says why ($1), and writes it down
# for the updates of what is installed.
again="It is built again only for Update now, plasma-ambient update or a newer release."
build_failed() {
    say "Plasma Ambient $version cannot be installed: $1." >&2
    say "Nothing that was installed before has been changed." >&2
    why="the released programs cannot be used ($problem), and $1"
    if [ -n "$current" ]; then
        say "$again" >&2
        why="$why. $again"
        printf '%s\n%s\n' "$version" "$why" >"$data/build-failed"
    fi
    report "$why"
    exit 1
}

cannot_build() {
    say "Plasma Ambient $version cannot be installed: $1." >&2
    say "To build it from source, install the tools once:" >&2
    package_lines >&2
    say "Nothing that was installed before has been changed." >&2
    lines=$(package_lines | tr -s ' \n' ' ')
    report "the released programs cannot be used ($problem), and $1. Install the tools once: ${lines# }"
    exit 1
}

build_from_source() {
    if [ "$stage_only" = 1 ] && [ "$(head -n 1 "$data/build-failed" 2>/dev/null)" = "$version" ] && nightly; then
        report "$(sed -n 2p "$data/build-failed")"
        fail "building Plasma Ambient $version failed here before; it is not built again by night"
    fi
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
    generator=
    if ! have make; then
        have ninja || cannot_build "make or ninja is needed to build it"
        generator="-G Ninja"
    fi
    jobs=$(nproc 2>/dev/null || echo 2)
    gently=
    moc=
    if [ "$stage_only" = 1 ]; then
        # An update, and somebody may be watching: half of the processors, four at most, and only what
        # is left of them. Qt's moc would take all of them for itself.
        jobs=$((jobs / 2))
        [ "$jobs" -ge 1 ] || jobs=1
        [ "$jobs" -le 4 ] || jobs=4
        ! have nice || gently="nice -n 19"
        moc="-DCMAKE_AUTOGEN_PARALLEL=$jobs"
    fi
    say "Building Plasma Ambient $version from source (this takes a few minutes)"
    rm -rf "$stage"
    # What is not there is found out here: that is no failed build, and the next night looks again.
    # shellcheck disable=SC2086
    $gently cmake $generator -S "$src" -B "$work/build" -DCMAKE_BUILD_TYPE=Release -DAMBIENT_TESTS=OFF $moc \
        -DAMBIENT_VERSION="$version" -DCMAKE_INSTALL_PREFIX="$stage" >"$work/build.log" 2>&1 ||
        cannot_build "the build could not be configured (are the Qt 6.8 development files there?)"
    # Written down before it begins: the updater gives up on a build that takes too long, and a computer
    # can run out of memory; neither leaves a moment to write. Nothing ends a build at 45 minutes (2700 s):
    # that only tells two kinds of a polite end (HUP, INT, TERM) apart. Before it, the television was
    # switched off, and the build did not fail. After it, this is taken for what systemd does to the rest
    # when the updater gave up, after an hour (0.9.0's) or two, downloads included: that is a failure.
    # shellcheck disable=SC2034 # the trap uses it
    began=$(date +%s)
    trap '[ $(($(date +%s) - began)) -ge 2700 ] || rm -f "$data/build-failed"; exit 1' HUP INT TERM
    [ -z "$current" ] || printf '%s\n%s\n' "$version" \
        "the released programs cannot be used ($problem), and building it here did not finish. $again" >"$data/build-failed"
    # shellcheck disable=SC2086
    $gently cmake --build "$work/build" -j"$jobs" >>"$work/build.log" 2>&1 ||
        { tail -n 20 "$work/build.log" >&2; build_failed "the build failed"; }
    cmake --install "$work/build" >>"$work/build.log" 2>&1 || build_failed "the build could not be installed"
    self_check || build_failed "the programs it built do not start"
    trap - HUP INT TERM
    printf '%s\n' "$problem" >"$stage/share/plasma-ambient/BUILT_HERE"
}

target=$data/releases/$version
current=$(readlink "$data/current" 2>/dev/null || true)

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
if [ "$current" = "$target" ]; then
    rm -rf "$target.old"
    mv "$target" "$target.old"
    mv "$stage" "$target"
    rm -rf "$target.old"
else
    rm -rf "$target"
    mv "$stage" "$target"
fi
rm -f "$data/build-failed"

if [ "$stage_only" = 1 ]; then
    say "Plasma Ambient $version is staged."
    exit 0
fi

# 3. Switch, start, and keep the previous release for a rollback.
[ -n "$current" ] || : >"$unfinished"
stays_off=0
if [ "$auto_update" = 1 ] && switched_off; then stays_off=1; fi
[ "$auto_update$stays_off" = 10 ] || : >"$declined"
switch_to "$target"
started=1
if [ "$services" = systemd ]; then
    systemctl --user enable plasma-ambient.service
    systemctl --user restart plasma-ambient.service
    if [ "$stays_off" = 1 ]; then
        :
    elif [ "$auto_update" = 1 ]; then
        systemctl --user enable --now plasma-ambient-update.timer
    else
        systemctl --user disable --now plasma-ambient-update.timer 2>/dev/null || true
    fi
elif [ "$services" = suite ] && [ "$called" = 0 ]; then
    # One that is off is told so again: the suite may not have known of it.
    timer=enable
    [ "$auto_update$stays_off" = 10 ] || timer=disable
    suite_service enable plasma-ambient.service && suite_service restart plasma-ambient.service &&
        suite_service "$timer" plasma-ambient-update.timer || started=0
fi
# Reinstalling the running version adds no release, so the rollback one stays.
[ "$current" = "$target" ] || prune "$current"
[ "$started" = 1 ] || fail "Plasma Ambient $version is installed, but its services could not be started. See: $suite_command doctor"
rm -f "$unfinished"
# Something turned it on, or the person did since: what was said before does not count any more.
[ "$auto_update$stays_off" != 10 ] || rm -f "$declined"
say "Plasma Ambient $version is installed."
if [ "$stays_off" = 1 ]; then
    how="use Ambient Settings or"
    [ "$services" != none ] || how="run this again after"
    say "Its nightly update is switched off and stays off. To turn it on, $how:"
    case "$services" in
        systemd) say "  systemctl --user enable --now plasma-ambient-update.timer" ;;
        suite) say "  bigscreen-suite service auto-update plasma-ambient-update.timer on" ;;
        none) say "  rm '$declined'" ;;
    esac
fi
if [ "$services" = none ] && [ "$called" = 0 ]; then
    say "It was installed WITHOUT its services: nothing here starts it at login or updates it at night,"
    say "because no systemd user manager answers and the suite's command (bigscreen-suite) cannot do it."
    say "  To have both, install the suite, which can run services without systemd, then run this again:"
    say "    curl -fsSL https://github.com/Plasma-Bigscreen-Suite/plasma-bigscreen-suite/releases/latest/download/get.sh | sh"
    say "  When this system does use systemd, run this again from a terminal in your desktop session."
    say "  Until then, in your session: QT_QPA_PLATFORM=wayland $data/current/bin/plasma-ambient-service"
    say "  and to update: $bin/plasma-ambient update"
fi
