#!/bin/sh
# ci/neon-live.sh check|setup: KDE neon's live "user" archive, for .github/workflows/neon-live.yml
# only (ci/neon_free.py fails when anything else uses this). Run as root inside ubuntu:24.04;
# the workflow gives the archive's address in NEON_ARCHIVE.
#   check  fails with an annotation when the archive does not answer.
#   setup  adds the archive and installs the Qt and KWin the televisions run, for every test
#          level, the contract kit and ci/verify-package.sh.
# The keyring is vendored and pinned by hash; its primary key fingerprint is
# 444D ABCF 3667 D028 3F89 4EDD E6D4 7362 5575 1E5D.
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
: "${NEON_ARCHIVE:?}"

outage() {
    echo "::error title=KDE neon archive unavailable::$1 No test ran on neon's packages."
    echo "**KDE neon archive unavailable**: $1 No test ran on neon's packages." \
        >>"${GITHUB_STEP_SUMMARY:-/dev/null}"
    exit 1
}

case "${1:-}" in
    check)
        release=$NEON_ARCHIVE/dists/noble/InRelease
        status=$(curl -sSL --retry 3 --max-time 60 -o /dev/null -w '%{http_code}' "$release") || status="no answer"
        [ "$status" = 200 ] || outage "$release: $status."
        echo "$release answers"
        ;;
    setup)
        echo "c4b8558bd2df11bfb3d35f736a2554cc62def7f40815520b3ee404bce4435412  $here/neon-archive-keyring.asc" | sha256sum -c -
        install -D -m 644 "$here/neon-archive-keyring.asc" /etc/apt/keyrings/neon-archive-keyring.asc
        printf 'Types: deb\nURIs: %s\nSuites: noble\nComponents: main\nSigned-By: /etc/apt/keyrings/neon-archive-keyring.asc\n' \
            "$NEON_ARCHIVE" >/etc/apt/sources.list.d/neon.sources
        export DEBIAN_FRONTEND=noninteractive
        apt-get update || outage "apt-get update failed with the archive added."
        apt-get install -y --no-install-recommends \
            build-essential cmake ninja-build pkg-config qt6-base-dev qt6-declarative-dev \
            qt6-wayland-dev qt6-wayland qt6-multimedia libwayland-dev dbus-daemon dbus-bin \
            python3-venv git openssl ca-certificates curl libgl1-mesa-dri libegl-mesa0 kwin-wayland ||
            outage "The archive's packages could not be installed."
        sh "$here/tools.sh" contract
        ;;
    *) echo "usage: ci/neon-live.sh check|setup" >&2; exit 2 ;;
esac
