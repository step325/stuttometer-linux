#!/usr/bin/env bash
# Runs a release on a CPU without AVX, with the C library of a generic distribution: the
# start sequence with the self-check, then a live capture of the fake game.
# usage: check_in_vm.sh DIST FIXTURES [CPU [IMAGE]]
#   DIST, FIXTURES  from "build_release.sh --out DIST --fixtures FIXTURES"
#   CPU             QEMU model (default Nehalem: x86-64-v2, no AVX)
#   IMAGE           container image whose files make the guest (default: the build base image)
# The image is only unpacked: root exists inside the VM alone.
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
vm="$here/../../tests/linux/vm"
(($# >= 2 && $# <= 4)) && [[ -x "$1/stuttometer" && -x "$2/fake_game" ]] \
    || { echo "usage: check_in_vm.sh DIST FIXTURES [CPU [IMAGE]]" >&2; exit 2; }
dist="$1" fixtures="$2" cpu="${3:-Nehalem}"
image="${4:-$(sed -n 's/^FROM \(.*\) AS programs$/\1/p' "$here/Containerfile")}"

work="$(mktemp -d)" container=""
cleanup() {
    [[ -z "$container" ]] || podman rm --force "$container" >/dev/null
    rm -rf -- "${work:?}"
}
trap cleanup EXIT
trap 'exit 130' INT TERM HUP

mkdir -p "$work/rootfs" "$work/payload/bin" "$work/payload/game"
container="$(podman create --network=none "$image" true)"
podman export "$container" | tar -x -C "$work/rootfs" --no-same-owner --exclude='dev/*'

cp -- "$dist/stuttometer" "$work/payload/bin/"
cp -- "$vm/capture/fake_driver_probe.sh" "$work/payload/bin/stuttometer-vkprobe"
cp -- "$dist/stuttometer-vkprobe" "$work/payload/bin/real-vkprobe"
cp -L -- "$work/rootfs/usr/bin/setpriv" "$work/payload/bin/"
cp -a -- "$fixtures/." "$work/payload/game/"
cp -- "$vm"/capture/guest*.sh "$work/payload/"

in_vm() { # out_dir command...
    local out="$1"
    shift
    "$vm/run_in_vm.sh" --cpu "$cpu" --rootfs-from "$work/rootfs" --payload "$work/payload" \
        --out "$out" --timeout "${VM_LIMIT:-150}" -- "$@"
}

# The guest has no Vulkan driver: the real helper must start and say so, not crash.
in_vm "$work/out/start" /usr/bin/bash -c '
    grep -m1 "model name" /proc/cpuinfo
    echo "instruction sets: $(grep -m1 ^flags /proc/cpuinfo | grep -oE " (sse4_2|avx|avx2|avx512f)\>" | paste -sd" ")"
    /lib64/ld-linux-x86-64.so.2 --version | head -n 1
    export LD_LIBRARY_PATH=
    user() { bin/setpriv --reuid 1000 --regid 1000 --clear-groups "$@"; }
    user bin/stuttometer --version || exit 1
    rc=0
    user bin/real-vkprobe 2>&1 || rc=$?
    echo "stuttometer-vkprobe: exit $rc"
    ((rc < 126))'

for name in self_check frames; do
    in_vm "$work/out/$name" /usr/bin/bash guest.sh "$name" 1
    PYTHONPATH= PYTHONDONTWRITEBYTECODE=1 python3 "$vm/capture/check_$name.py" "$work/out/$name"
    [[ "$name" != self_check ]] || sed 's/^/    /' "$work/out/$name/ready.log"
    echo "$name passed"
done
