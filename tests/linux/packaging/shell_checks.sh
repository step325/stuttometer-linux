# shellcheck shell=bash
# Shared by the tests of the packaging scripts. Sourced: gives $work, removed at the end.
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

run() { # command...; sets rc and out, which holds both outputs
    rc=0
    # shellcheck disable=SC2034
    out="$("$@" 2>&1)" || rc=$?
}

says() { # text; "yes" when the last command printed it
    [[ "$out" == *"$1"* ]] && echo yes || echo "no: $out"
}

finish() {
    echo "failures: $failures"
    ((failures == 0))
}
