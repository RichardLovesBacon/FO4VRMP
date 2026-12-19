#!/bin/sh
# Builds the host tests and runs them: the check for edits on a machine without Visual Studio.
set -e
cd "$(dirname "$0")/.."
export PATH="$PWD/.venv/bin:$PATH"
cmake --build build-host 2>&1 | grep -E "error|warning:" | grep -v _deps || true
cmake --build build-host >/dev/null
ctest --test-dir build-host --output-on-failure "$@"
