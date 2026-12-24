#!/usr/bin/env bash
# Runs one live capture case in the VM and checks its result on the host.
# usage: run_capture_test.sh BUILD_DIR CASE   (cases: the case_* functions of guest.sh)
# CAPTURE_OUT=dir keeps the files; CAPTURE_REPEAT=N repeats every scenario of "causes".
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
(($# == 2)) || { echo "usage: run_capture_test.sh BUILD_DIR CASE" >&2; exit 2; }
build="$(cd -- "$1" && pwd)" name="$2"
[[ "$name" =~ ^[a-z_]+$ ]] || { echo "invalid case name" >&2; exit 2; }

work="$(mktemp -d)"
trap 'rm -rf -- "${work:?}"' EXIT
trap 'exit 130' INT TERM HUP
out="${CAPTURE_OUT:-$work/out}"
payload="$work/payload"
mkdir -p -- "$payload/bin" "$payload/game"

cp -- "$build/stuttometer" "$payload/bin/"
cp -- "$here/fake_driver_probe.sh" "$payload/bin/stuttometer-vkprobe"
cp -- "$here"/guest*.sh "$payload/"
cp -L -- /usr/bin/setpriv "$payload/bin/"
make -s -C "$here/../../fixtures/fake_game" -j4 OUT="$payload/game"

extra="$here/prepare_$name.sh"
# shellcheck source=/dev/null
[[ -f "$extra" ]] && source "$extra"

"$here/../run_in_vm.sh" --payload "$payload" --out "$out" --timeout "${VM_LIMIT:-150}" --mem "${VM_MEM:-1536}" -- \
    /usr/bin/bash guest.sh "$name" "${CAPTURE_REPEAT:-1}"
PYTHONPATH= PYTHONDONTWRITEBYTECODE=1 python3 "$here/check_$name.py" "$out"
echo "$name passed"
