#!/bin/sh
# ci/tools.sh [contract]: the pinned Python tools of CI (ci/requirements.txt), each on the PATH;
# with `contract` also the suite's contract kit (ci/contract-kit.txt) in /opt/kit-venv.
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
python3 -m venv /opt/ci-venv && /opt/ci-venv/bin/pip install --quiet -r "$here/requirements.txt"
ln -sf /opt/ci-venv/bin/gcovr /usr/local/bin/gcovr
ln -sf /opt/ci-venv/bin/clang-format /usr/local/bin/clang-format
if [ "${1:-}" = contract ]; then
    # The televisions' Python. The kit's D-Bus library (dbus-next 0.2.3) does not load on 3.15.
    python3.12 -m venv /opt/kit-venv && /opt/kit-venv/bin/pip install --quiet -r "$here/contract-kit.txt"
    ln -sf /opt/kit-venv/bin/bigscreen-contract /usr/local/bin/bigscreen-contract
fi
