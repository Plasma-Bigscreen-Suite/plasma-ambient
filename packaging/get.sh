#!/bin/sh
# Install or upgrade Plasma Ambient from its latest release, with one line:
#
#   curl -fsSL https://raw.githubusercontent.com/Plasma-Bigscreen-Suite/plasma-ambient/main/packaging/get.sh | sh
#
# Options go to the release's install.sh, after "sh -s --":
#
#   curl -fsSL .../get.sh | sh -s -- --no-auto-update
#
# PLASMA_AMBIENT_VERSION=v1.2.3 installs that release instead of the latest;
# PLASMA_AMBIENT_RELEASES replaces https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases.
# Nothing here runs as root. Every download is checked against the release's SHA256SUMS before
# anything is unpacked; the source is downloaded only when the prebuilt binaries do not fit.
set -eu

# All of it is in a function that runs on the last line, so a download that stops halfway runs
# nothing.
main() {
    releases=${PLASMA_AMBIENT_RELEASES:-https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases}
    version=${PLASMA_AMBIENT_VERSION:-}

    for tool in curl tar sha256sum; do
        command -v "$tool" >/dev/null 2>&1 || { echo "get.sh needs $tool" >&2; exit 1; }
    done

    if [ -z "$version" ]; then
        # The latest release's page redirects to the release, whose address ends in its tag.
        page=$(curl -fsSL --max-time 20 -o /dev/null -w '%{url_effective}' "$releases/latest") || page=
        case "$page" in
            */releases/tag/*) version=${page##*/} ;;
            *)
                echo "Cannot find the latest release of Plasma Ambient. Is this computer online?" >&2
                exit 1
                ;;
        esac
    fi
    case "$version" in
        */* | *' '* | v*[!0-9.]*)
            echo "Not a release version: $version" >&2
            exit 1
            ;;
        v[0-9]*.[0-9]*.[0-9]*) ;;
        *)
            echo "Not a release version: $version" >&2
            exit 1
            ;;
    esac
    number=${version#v}

    work=$(mktemp -d "${TMPDIR:-/tmp}/plasma-ambient-get.XXXXXX")
    trap 'rm -rf "$work"' EXIT

    # Downloads release files $@ and checks them against SHA256SUMS.
    fetch() {
        for file in "$@"; do
            curl -fsSL --max-time 300 -o "$work/$file" "$releases/download/$version/$file" || {
                echo "Cannot download $file of Plasma Ambient $version." >&2
                exit 1
            }
            grep -q "  $file\$" "$work/SHA256SUMS" || {
                echo "$file is not listed in SHA256SUMS; nothing was installed." >&2
                exit 1
            }
        done
        (cd "$work" && sha256sum -c --ignore-missing --quiet SHA256SUMS) || {
            echo "The downloads do not match SHA256SUMS; nothing was installed." >&2
            exit 1
        }
    }

    echo "Downloading Plasma Ambient $version"
    curl -fsSL --max-time 60 -o "$work/SHA256SUMS" "$releases/download/$version/SHA256SUMS" || {
        echo "Cannot download SHA256SUMS of Plasma Ambient $version." >&2
        exit 1
    }
    source=plasma-ambient-$number-source.tar.gz
    if [ "$(uname -m)" = x86_64 ]; then
        prebuilt=plasma-ambient-$number-x86_64.tar.gz
        fetch "$prebuilt"
        mkdir "$work/release"
        tar -xzf "$work/$prebuilt" -C "$work/release" --strip-components=1
        status=0
        sh "$work/release/share/plasma-ambient/install.sh" --from "$work/release" "$@" || status=$?
        [ "$status" = 76 ] || exit "$status"
        # The prebuilt binaries do not fit: the same install from source.
        fetch "$source"
        sh "$work/release/share/plasma-ambient/install.sh" --from "$work/release" \
            --source-tarball "$work/$source" "$@"
    else
        fetch "$source"
        mkdir "$work/source"
        tar -xzf "$work/$source" -C "$work/source" --strip-components=1
        sh "$work/source/packaging/install.sh" "$@"
    fi
}

main "$@"
