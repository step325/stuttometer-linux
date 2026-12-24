#!/usr/bin/env bash
# Runs one regression test of the BPF programs in the VM, on the objects of a build.
# usage: run_regress_test.sh BUILD_DIR threads|disk
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
(($# == 2)) || { echo "usage: run_regress_test.sh BUILD_DIR threads|disk" >&2; exit 2; }
build="$(cd -- "$1" && pwd)" name="$2"
case "$name" in
    threads) object=sched sources=(threads.c) ;;
    disk) object=block sources=(disk.c direct_io.c) ;;
    *) echo "unknown case: $name" >&2; exit 2 ;;
esac

work="$(mktemp -d)"
trap 'rm -rf -- "${work:?}"' EXIT
trap 'exit 130' INT TERM HUP
cp -- "$build/bpf/$object.bpf.o" "$here/guest.sh" "$work/"
cc -O2 -std=gnu17 -D_GNU_SOURCE -Wall -Wextra -Werror -I"$here/../../../../bpf" "$here/bpf_fixture.c" "${sources[@]/#/$here/}" \
    -o "$work/$name" -lbpf
# Some distributions build this disk scheduler as a module.
bfq="${VM_MODULES:-/usr/lib/modules/$(uname -r)}/kernel/block/bfq.ko.zst"
if [[ "$name" == disk && -e "$bfq" ]]; then
    zstd -q -d "$bfq" -o "$work/bfq.ko"
    cp -L -- /usr/bin/kmod "$work/insmod"
fi
"$here/../run_in_vm.sh" --payload "$work" --timeout 90 -- /usr/bin/bash guest.sh "$name"
echo "$name passed"
