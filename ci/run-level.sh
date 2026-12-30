#!/bin/sh
# ci/run-level.sh unit|component|integration|contract: builds everything with coverage and the
# test hooks, runs one CTest label (or, for `contract`, the suite's contract kit against the
# service), writes JUnit into $CI_RESULTS_DIR and Cobertura into $CI_COVERAGE_DIR (defaults under
# the build directory). The television's build directory runs the same script.
# With QT_SDK set (such as /opt/qt/6.8.3/gcc_64, see `ci/setup.sh sdk`), everything is built
# against and run on that Qt, in build-sdk/, instead of the system's: the Qt the release is built
# with, so a difference between Qt versions (an overload one picks and the other does not) fails
# here too. The build checks it really got that Qt.
# In CI a test that skips itself fails the level: everything the tests need is installed there.
set -eu
level=$1
build=build
prefix=
if [ -n "${QT_SDK:-}" ]; then
    build="build-sdk"
    prefix="-DCMAKE_PREFIX_PATH=$QT_SDK"
fi
: "${CI_RESULTS_DIR:=$build/results}" "${CI_COVERAGE_DIR:=$build/coverage}"
mkdir -p "$CI_RESULTS_DIR" "$CI_COVERAGE_DIR"
generator=
command -v ninja >/dev/null 2>&1 && generator="-G Ninja"
# shellcheck disable=SC2086
cmake -S . -B "$build" $generator $prefix -DCMAKE_BUILD_TYPE=Debug -DAMBIENT_COVERAGE=ON -DAMBIENT_TEST_HOOKS=ON -DAMBIENT_WERROR=ON
if [ -n "${QT_SDK:-}" ]; then
    # /opt/qt/6.8.3/gcc_64: the version is the folder above.
    expected=$(basename "$(dirname "$QT_SDK")")
    grep -qx "qt=$expected" "$build/BUILD_INFO" || {
        echo "not configured with the Qt in $QT_SDK:" >&2
        cat "$build/BUILD_INFO" >&2
        exit 1
    }
fi
cmake --build "$build" -j"$(nproc)"
find "$build" -name '*.gcda' -delete
status=0
if [ "$level" = contract ]; then
    # The kit runs the service on its own private bus with a scrubbed environment and stops it
    # with SIGTERM, so the service writes its coverage data. No endpoint leaves the machine.
    "${CONTRACT:-bigscreen-contract}" check ambient --launch "$build/src/service/plasma-ambient-service" \
        --env "PLASMA_AMBIENT_ENDPOINTS=$(realpath tests/fixtures/endpoints-offline.json)" \
        --junitxml "$CI_RESULTS_DIR/contract.xml" || status=$?
else
    ctest --test-dir "$build" -L "$level" --output-on-failure \
          --output-junit "$(realpath "$CI_RESULTS_DIR")/$level.xml" || status=$?
fi
if [ -n "${CI:-}" ] && grep -l '<skipped' "$CI_RESULTS_DIR"/*.xml; then
    echo "a test skipped itself" >&2
    status=1
fi
"${GCOVR:-gcovr}" --config ci/gcovr.cfg --cobertura "$CI_COVERAGE_DIR/coverage.xml" --print-summary "$build"
exit "$status"
