#!/bin/sh
# ci/run-level.sh unit|component|integration|contract: builds everything with coverage and the
# test hooks, runs one CTest label (or, for `contract`, the suite's contract kit against the
# service), writes JUnit into $CI_RESULTS_DIR and Cobertura into $CI_COVERAGE_DIR (defaults under
# the build directory). The television's build directory runs the same script.
# With QT_SDK set (such as /opt/qt/6.8.3/gcc_64, see `ci/setup.sh sdk`), everything is built
# against and run on that Qt, in build-sdk/, instead of the system's: the Qt the release is built
# with, so a difference between Qt versions (an overload one picks and the other does not) fails
# here too. The build checks it really got that Qt.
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
# The contract kit needs the service only, and its job does not compile the tests. The files it
# leaves out are still counted in the levels, which build everything.
target=all
[ "$level" != contract ] || target=plasma-ambient-service
cmake --build "$build" -j"$(nproc)" --target "$target"
find "$build" -name '*.gcda' -delete
status=0
if [ "$level" = contract ]; then
    # The kit runs the service on its own private bus with a scrubbed environment and stops it
    # with SIGTERM, so the service writes its coverage data. No endpoint leaves the machine.
    "${CONTRACT:-bigscreen-contract}" check ambient --launch "$build/src/service/plasma-ambient-service" \
        --env "PLASMA_AMBIENT_ENDPOINTS=$(realpath tests/fixtures/endpoints-offline.json)" \
        --junitxml "$CI_RESULTS_DIR/contract.xml" || status=$?
else
    # Each test has its own bus, ports and folders; what needs the machine to itself is RUN_SERIAL.
    ctest --test-dir "$build" -L "$level" --parallel "$(nproc)" --output-on-failure \
          --output-junit "$(realpath "$CI_RESULTS_DIR")/$level.xml" || status=$?
fi
"${GCOVR:-gcovr}" --config ci/gcovr.cfg --cobertura "$CI_COVERAGE_DIR/coverage.xml" --print-summary "$build"
exit "$status"
