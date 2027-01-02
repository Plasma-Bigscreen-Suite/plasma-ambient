#!/bin/sh
# The whole life of an installation on a real system, with real programs, a real compositor and what
# really runs services there:
#
#   run.sh fedora|alpine|unknown INPUTS RESULTS    on a machine with docker, from the repository
#
#   fedora    systemd with a user manager: what a television has
#   alpine    musl, busybox and no systemd: the programs are built there, the suite runs the services
#   unknown   glibc without systemd, an os-release that says nothing, no package manager
#
# INPUTS has the release files of version 0.0.0 (ci/package.sh). The checkout is mounted read-only;
# RESULTS gets the JUnit file. Images are pinned by digest. The rest of the file runs inside:
# `prepare` as root, `test` as the person tv.
#
# One commit is built here many times: the same source again, or with another version or another
# main.cpp. Each of these builds runs in full, but what the compiler has already made in this container
# it does not make again: $cached is a folder for PATH with a compiler that goes through ccache. The
# cache begins empty, so the first build compiles everything, and it ends with the container. Only
# these builds use it: the release files under test come from ci/package.sh, which has no cache.
set -eu

platform=$1
here=/src/tests/platforms
cached=/opt/cached
case $platform in
    fedora | unknown)
        image=fedora:45@sha256:a7d72ba2745b100a3351087472e5ee7b2450af7cf331e7673007e3817612839c ;;
    alpine) image=alpine:3.25@sha256:deacde40308b959536d03736c06b3d40e090189155a25fe244ec5c606cf9dc2e ;;
    *) echo "run.sh: fedora, alpine or unknown, not $platform" >&2; exit 2 ;;
esac

prepare() {
    if [ "$platform" = alpine ]; then
        # busybox stays what sh, awk, od, sha256sum, tar, mv and mktemp are.
        apk add --no-cache python3 curl openssl dbus kwin mesa-dri-gallium mesa-egl mesa-gles libcap-utils \
            font-dejavu cmake make g++ qt6-qtbase-dev qt6-qtdeclarative-dev qt6-qtwayland-dev wayland-dev \
            qt6-qtmultimedia ccache
        adduser -D -u 1000 tv
    else
        dnf install -y -q --setopt=install_weak_deps=False python3 curl openssl dbus-daemon dbus-tools kwin \
            mesa-dri-drivers mesa-libEGL libcap util-linux shadow-utils dejavu-sans-fonts tar gzip gawk \
            cmake make gcc-c++ qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtwayland-devel wayland-devel \
            qt6-qtmultimedia ccache
        [ "$platform" != fedora ] || dnf install -y -q --setopt=install_weak_deps=False \
            systemd systemd-pam dbus-broker
        useradd --create-home --uid 1000 tv
    fi
    # A container has no CAP_SYS_NICE, and the kernel refuses a program that asks for it.
    kwin=$(command -v kwin_wayland)
    [ -z "$(getcap "$kwin")" ] || setcap -r "$kwin"
    # Every build is in a new folder under /tmp; paths below it are made relative, so that they compare.
    mkdir "$cached"
    for compiler in cc c++; do
        printf '#!/bin/sh\nCCACHE_DIR=/tmp/compiler-cache CCACHE_BASEDIR=/tmp exec ccache %s "$@"\n' \
            "$(command -v "$compiler")" >"$cached/$compiler"
        chmod 755 "$cached/$compiler"
    done
    PATH="$cached:$PATH" python3 "$here/releases.py" "$platform" /inputs /opt/releases
    [ "$platform" = alpine ] || CCACHE_DIR=/tmp/compiler-cache ccache --show-stats
    if [ "$platform" != fedora ]; then
        # The suite starts its supervisor from the desktop's autostart where there is a Plasma desktop.
        printf '#!/bin/sh\nexit 0\n' >/usr/local/bin/plasmashell
        chmod 755 /usr/local/bin/plasmashell
        mkdir -p /run/user/1000
        chown 1000:1000 /run/user/1000
        chmod 700 /run/user/1000
    fi
    if [ "$platform" = unknown ]; then
        rm -f /etc/os-release /usr/lib/os-release
        printf 'NAME="?"\nID=%%%%\nVERSION_ID\n' >/etc/os-release
        # Nor the tools to build with: whatever is installed there has to be the prebuilt programs.
        rm -rf "$cached"
        rm -f /usr/bin/dnf /usr/bin/dnf5 /usr/bin/dnf-3 /usr/bin/yum /usr/bin/microdnf /usr/bin/rpm-ostree \
            /usr/bin/cmake
    fi
}

case ${2:-} in
    prepare) prepare ;;
    test)
        export HOME=/home/tv USER=tv XDG_RUNTIME_DIR=/run/user/1000 PYTHONDONTWRITEBYTECODE=1
        cd "$HOME"
        run="python3 $here/life.py $platform /opt/releases /results/integration.xml"
        # shellcheck disable=SC2086
        if [ "$platform" = fedora ]; then
            export DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus
            exec $run
        fi
        # shellcheck disable=SC2086
        exec dbus-run-session -- $run
        ;;
    *)
        inputs=$(realpath "$2")
        results=$(realpath "$3")
        name=ambient-$platform
        chmod 777 "$results"
        sh ci/suite.sh "$inputs/suite"
        if [ "$platform" = fedora ]; then
            # The release televisions have now, to be updated from.
            before=$inputs/before
            mkdir -p "$before"
            (
                cd "$before"
                grep -E '^[0-9a-f]{64}  ' "$OLDPWD/tests/platforms/before.txt" >SHA256SUMS
                version=$(sed -n 's/^version //p' "$OLDPWD/tests/platforms/before.txt")
                while read -r _ file; do
                    curl -fsSL --retry 3 -o "$file" "https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases/download/v$version/$file"
                done <SHA256SUMS
                sha256sum -c SHA256SUMS
            )
        fi
        set -- --name "$name" --volume "$PWD:/src:ro" --volume "$inputs:/inputs:ro" --volume "$results:/results"
        # An outage drill points hosts at 0.0.0.0 here; a container has a hosts file of its own.
        # Host names are single words.
        # shellcheck disable=SC2013
        for host in $(awk '$1 == "0.0.0.0" { print $2 }' /etc/hosts); do
            set -- "$@" --add-host "$host:0.0.0.0" --add-host "$host:::"
            echo "Not reachable in the container: $host"
        done
        trap 'docker logs "$name" 2>&1 | tail -n 50; docker rm --force "$name" >/dev/null' EXIT
        if [ "$platform" = fedora ]; then
            # systemd as process 1 needs its own cgroups, and to mount.
            docker run --detach "$@" --privileged --cgroupns private --env container=docker --tmpfs /run \
                "$image" sh -c "sh $here/run.sh fedora prepare >/results/prepare.log 2>&1 && exec /usr/lib/systemd/systemd"
            for attempt in $(seq 450); do
                state=$(docker exec "$name" systemctl is-system-running 2>/dev/null || true)
                case $state in running | degraded) break ;; esac
                [ "$(docker inspect --format '{{.State.Running}}' "$name")" = true ] && [ "$attempt" != 450 ] ||
                    { tail -n 80 "$results/prepare.log"; echo "run.sh: systemd did not start: $state"; exit 1; }
                sleep 2
            done
            docker exec "$name" loginctl enable-linger tv
            for attempt in $(seq 60); do
                docker exec "$name" test -S /run/user/1000/bus && break
                [ "$attempt" != 60 ] || { echo "run.sh: no user manager for tv"; exit 1; }
                sleep 1
            done
        else
            docker run --detach --init "$@" "$image" sleep 7200
            docker exec "$name" sh "$here/run.sh" "$platform" prepare >"$results/prepare.log" 2>&1 ||
                { tail -n 80 "$results/prepare.log"; exit 1; }
        fi
        sed -n '/^Built /p' "$results/prepare.log"
        tail -n 12 "$results/prepare.log"
        docker exec --user 1000 "$name" sh "$here/run.sh" "$platform" test
        ;;
esac
