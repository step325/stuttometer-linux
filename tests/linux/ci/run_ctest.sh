#!/usr/bin/env bash
# Runs ctest and says in plain words how many tests passed, failed and were skipped.
# usage: run_ctest.sh BUILD_DIR [CTEST_OPTION...]
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
(($# >= 1)) && [[ -d "$1" ]] || { echo "usage: run_ctest.sh BUILD_DIR [CTEST_OPTION...]" >&2; exit 2; }
build="$(cd -- "$1" && pwd)"
shift

rc=0
rm -f -- "$build/ctest.xml"
ctest --test-dir "$build" --output-on-failure --no-tests=error --output-junit "$build/ctest.xml" "$@" || rc=$?
python3 -B "$here/summarize_ctest.py" "$build/ctest.xml" || rc=$((rc ? rc : 1))
exit "$rc"
