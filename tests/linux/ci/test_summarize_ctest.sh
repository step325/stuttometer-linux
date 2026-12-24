#!/usr/bin/env bash
# Tests of summarize_ctest.py: skipped tests are named, and a run that proves nothing fails.
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf -- "${work:?}"' EXIT
failures=0

check() { # name expected actual
    if [[ "$2" == "$3" ]]; then
        echo "ok   $1"
    else
        echo "FAIL $1: expected '$2', got '$3'"
        failures=$((failures + 1))
    fi
}

passed() { echo "<testcase name=\"$1\" time=\"1.5\" status=\"run\"/>"; }
failed() { echo "<testcase name=\"$1\" time=\"2\" status=\"fail\"><failure message=\"Failed\"/></testcase>"; }
skipped() { echo "<testcase name=\"$1\" time=\"3\" status=\"notrun\"><skipped message=\"SKIP_RETURN_CODE=77\"/></testcase>"; }

summarize() { # testcases...; sets rc and out
    printf '%s\n' '<?xml version="1.0" encoding="UTF-8"?>' '<testsuite name="x">' "$@" '</testsuite>' >"$work/junit.xml"
    : >"$work/summary.md"
    rc=0
    out="$(GITHUB_STEP_SUMMARY="$work/summary.md" python3 -B "$here/summarize_ctest.py" "$work/junit.xml" 2>&1)" || rc=$?
}

summarize "$(passed a)" "$(passed b)"
check "all passed: exit code" 0 "$rc"
check "all passed: counts" "ctest: 2 passed, 0 failed, 0 skipped" "$(head -n 1 <<<"$out")"

summarize "$(passed a)" "$(skipped vm_x)"
check "one skipped: exit code" 0 "$rc"
check "one skipped: counts" "ctest: 1 passed, 0 failed, 1 skipped" "$(head -n 1 <<<"$out")"
check "one skipped: named" yes "$(grep -q '^::warning::.*vm_x' <<<"$out" && echo yes || echo no)"
check "one skipped: in the summary of the job" yes "$(grep -q 'vm_x.*skipped' "$work/summary.md" && echo yes || echo no)"

summarize "$(skipped vm_x)" "$(skipped vm_y)"
check "all skipped: exit code" 1 "$rc"
check "all skipped: said" yes "$(grep -q '^::error::' <<<"$out" && echo yes || echo no)"

# ctest itself reports the failure: this script must not hide it.
summarize "$(skipped vm_x)" "$(failed vm_y)"
check "one failed: exit code" 1 "$rc"
check "one failed: counts" "ctest: 0 passed, 1 failed, 1 skipped" "$(head -n 1 <<<"$out")"

summarize
check "no test at all: exit code" 1 "$rc"

echo "failures: $failures"
((failures == 0))
