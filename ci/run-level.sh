#!/bin/sh
# ci/run-level.sh unit|component|integration|contract: builds everything with coverage and the
# test hooks, runs one CTest label (or, for `contract`, the suite's contract kit against the
# service), writes JUnit into $CI_RESULTS_DIR and Cobertura into $CI_COVERAGE_DIR (defaults under
# build/). The television's build directory runs the same script.
set -eu
level=$1
: "${CI_RESULTS_DIR:=build/results}" "${CI_COVERAGE_DIR:=build/coverage}"
mkdir -p "$CI_RESULTS_DIR" "$CI_COVERAGE_DIR"
generator=
command -v ninja >/dev/null 2>&1 && generator="-G Ninja"
# shellcheck disable=SC2086
cmake -S . -B build $generator -DCMAKE_BUILD_TYPE=Debug -DAMBIENT_COVERAGE=ON -DAMBIENT_TEST_HOOKS=ON -DAMBIENT_WERROR=ON
cmake --build build -j"$(nproc)"
find build -name '*.gcda' -delete
status=0
if [ "$level" = contract ]; then
    # The kit runs the service on its own private bus with a scrubbed environment and stops it
    # with SIGTERM, so the service writes its coverage data. No endpoint leaves the machine.
    "${CONTRACT:-bigscreen-contract}" check ambient --launch build/src/service/plasma-ambient-service \
        --env "PLASMA_AMBIENT_ENDPOINTS=$(realpath tests/fixtures/endpoints-offline.json)" \
        --junitxml "$CI_RESULTS_DIR/contract.xml" || status=$?
else
    ctest --test-dir build -L "$level" --output-on-failure \
          --output-junit "$(realpath "$CI_RESULTS_DIR")/$level.xml" || status=$?
fi
"${GCOVR:-gcovr}" --config ci/gcovr.cfg --cobertura "$CI_COVERAGE_DIR/coverage.xml" --print-summary build
exit "$status"
