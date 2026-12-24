#!/usr/bin/env bash
# Builds the fake game and the probe, runs them in the VM, checks the reports.
# SMOKE_INJECT_MS (default 100) changes the injected stall: use 0 to prove the check fails.
# SMOKE_BREAK=procaddr|mixed|egl|glx breaks that probe on purpose: the run must fail.
# SMOKE_OUT=dir keeps the JSON reports.
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
inject="${SMOKE_INJECT_MS:-100}"
[[ "$inject" =~ ^[0-9]+$ ]] || { echo "SMOKE_INJECT_MS must be a number" >&2; exit 2; }
broken="${SMOKE_BREAK:-}"
[[ "$broken" =~ ^(procaddr|mixed|egl|glx)?$ ]] || { echo "unknown SMOKE_BREAK" >&2; exit 2; }

work="$(mktemp -d)"
trap 'rm -rf -- "${work:?}"' EXIT
trap 'exit 130' INT TERM HUP
reports="${SMOKE_OUT:-$work/reports}"

make -s -C "$here/../../fixtures/fake_game" -j4 OUT="$work/payload"
make -s -C "$here" -j4 OUT="$work/obj" BIN="$work/payload"
cp -- "$here/smoke_guest.sh" "$work/payload/"

"$here/../run_in_vm.sh" --payload "$work/payload" --out "$reports" --timeout 90 -- \
    /usr/bin/bash smoke_guest.sh "$inject" "$broken"
python3 -I "$here/check_smoke.py" "$reports"
echo "smoke passed"
