#!/usr/bin/env bash
# Runs a command as root inside a throwaway QEMU/KVM guest booted with the host kernel.
# Exit code: the command's own; 124 on timeout, 125 on a harness or guest failure.
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=lib/build_initramfs.sh
source "$here/lib/build_initramfs.sh"

usage() {
    echo "usage: run_in_vm.sh [--mem MB] [--cpus N] [--timeout SEC] [--out DIR]" \
        "[--cpu MODEL] [--rootfs-from DIR] --payload DIR -- COMMAND [ARG...]" >&2
    exit 2
}

fail() {
    echo "run_in_vm: $*" >&2
    exit 125
}

mem=1536 cpus=4 cpu=host limit=60 rootfs="" payload="" out_dir="" work="" qemu_pid=""
command=()

parse_args() {
    while (($#)); do
        [[ "$1" == -- ]] && break
        (($# >= 2)) || usage
        case "$1" in
            --mem) mem="$2" ;;
            --cpus) cpus="$2" ;;
            --cpu) cpu="$2" ;;
            --rootfs-from) rootfs="$2" && [[ -d "$rootfs" ]] || usage ;;
            --timeout) limit="$2" ;;
            --payload) payload="$2" ;;
            --out) out_dir="$2" ;;
            *) usage ;;
        esac
        shift 2
    done
    [[ "${1:-}" == -- ]] && (($# >= 2)) || usage
    [[ "$mem" =~ ^[0-9]+$ && "$cpus" =~ ^[0-9]+$ && "$limit" =~ ^[0-9]+$ ]] || usage
    [[ "$cpu" =~ ^[A-Za-z0-9][A-Za-z0-9._,+=-]*$ ]] || usage
    [[ -d "$payload" ]] || usage
    payload="$(cd -- "$payload" && pwd -P)"
    shift
    command=("$@")
}

cleanup() {
    [[ -n "$qemu_pid" ]] && kill -KILL "$qemu_pid" 2>/dev/null
    [[ -n "$work" ]] && rm -rf -- "${work:?}"
    return 0
}

find_kernel() {
    local image="${VM_KERNEL:-/usr/lib/modules/$(uname -r)/vmlinuz}"
    [[ -r "$image" ]] || fail "kernel image not readable: $image (set VM_KERNEL)"
    echo "$image"
}

prepare_images() {
    [[ -z "$rootfs" ]] || use_rootfs "$rootfs" || fail "not a usable root filesystem: $rootfs"
    add_guest_tools "$work/root"
    add_payload "$work/root" "$payload" || fail "cannot prepare the payload"
    cp -- "$here/guest/init.sh" "$work/root/init"
    chmod 755 "$work/root/init"
    printf '%s\0' "${command[@]}" >"$work/root/vm/cmd"
    pack_initramfs "$work/root" "$work/initramfs.cpio"
    rm -rf -- "${work:?}/root"
    truncate -s 300M "$work/out.img"
    truncate -s 1G "$work/scratch.img"
    mke2fs -q -F -t ext4 "$work/scratch.img"
}

port_args() { # name...
    local name
    for name in "$@"; do
        printf '%s\n' -chardev "file,id=$name,path=$name" \
            -device "virtserialport,chardev=$name,name=vm.$name"
    done
}

disk_args() { # file serial
    printf '%s\n' -drive "file=$1.img,if=none,id=$1,format=raw,cache=unsafe" \
        -device "virtio-blk-pci,drive=$1,serial=$2"
}

# Starts qemu (relative paths inside $work) and waits for it, up to the time limit.
boot_vm() { # kernel
    local ports disks deadline
    mapfile -t ports < <(port_args stdout stderr status)
    mapfile -t disks < <(disk_args out vmout && disk_args scratch vmscratch)
    cd -- "$work"
    setpriv --pdeathsig KILL -- qemu-system-x86_64 \
        -machine q35,accel=kvm -cpu "$cpu" -smp "$cpus" -m "$mem" \
        -nodefaults -no-user-config -no-reboot -display none -monitor none -nic none \
        -kernel "$1" -initrd initramfs.cpio \
        -append "console=ttyS0 quiet panic=-1 oops=panic" \
        -serial file:console -device virtio-serial-pci "${ports[@]}" "${disks[@]}" \
        </dev/null >qemu.log 2>&1 &
    qemu_pid=$!
    cd - >/dev/null
    deadline=$((${EPOCHREALTIME/[.,]/} + limit * 1000000))
    while kill -0 "$qemu_pid" 2>/dev/null; do
        ((${EPOCHREALTIME/[.,]/} > deadline)) && return 124
        sleep 0.1
    done
    wait "$qemu_pid" || return 125
    qemu_pid=""
}

# The guest produced this archive: accept plain files and directories only.
extract_out() {
    [[ -n "$out_dir" ]] || return 0
    local listing
    listing="$(tar -tvf "$work/out.img")" || fail "corrupt output archive"
    if grep -q '^[^-d]' <<<"$listing"; then
        fail "output archive holds special files, not extracted"
    fi
    mkdir -p -- "$out_dir"
    tar -xf "$work/out.img" -C "$out_dir" --no-same-owner --no-same-permissions
}

report_failure() { # reason
    echo "run_in_vm: $1; last console lines:" >&2
    tail -n 80 "$work/console" >&2 2>/dev/null || true
    cat "$work/qemu.log" >&2 2>/dev/null || true
}

main() {
    parse_args "$@"
    [[ -w /dev/kvm ]] || fail "/dev/kvm is not writable"
    local kernel rc=0 status=""
    kernel="$(find_kernel)"
    work="$(mktemp -d)"
    trap cleanup EXIT
    trap 'exit 130' INT TERM HUP
    prepare_images
    boot_vm "$kernel" || rc=$?
    cat "$work/stdout" 2>/dev/null || true
    cat "$work/stderr" >&2 2>/dev/null || true
    if ((rc == 124)); then
        report_failure "timeout after ${limit}s"
        exit 124
    fi
    status="$(tr -dc '0-9' <"$work/status" 2>/dev/null)" || true
    if ((rc != 0)) || [[ -z "$status" ]]; then
        report_failure "the guest ended without a result"
        exit 125
    fi
    extract_out
    exit "$status"
}

main "$@"
