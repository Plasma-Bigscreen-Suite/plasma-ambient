#!/bin/sh
# ci/qmllint.sh: lints the QML module; any qmllint warning fails.
set -eu
cd "$(dirname -- "$0")/.."
generator=
command -v ninja >/dev/null 2>&1 && generator="-G Ninja"
# shellcheck disable=SC2086
cmake -S . -B build-lint $generator -DAMBIENT_TESTS=OFF >/dev/null
status=0
cmake --build build-lint --target all_qmllint >build-lint/qmllint.log 2>&1 || status=$?
cat build-lint/qmllint.log
if [ "$status" -ne 0 ] || grep -q '^Warning' build-lint/qmllint.log; then
    echo "qmllint found problems" >&2
    exit 1
fi
