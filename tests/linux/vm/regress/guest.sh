#!/usr/bin/bash
# Runs inside the VM as root: one case per invocation.
set -euo pipefail

scratch_disk() { # name of the disk behind $VM_SCRATCH, once it is free
    local source
    source="$(awk -v dir="$VM_SCRATCH" '$2 == dir { print $1 }' /proc/mounts)"
    umount "$VM_SCRATCH"
    echo "${source#/dev/}"
}

[[ ! -e bfq.ko ]] || ./insmod bfq.ko
case "$1" in
    threads) ./threads ;;
    disk) ./disk "$(scratch_disk)" none mq-deadline bfq ;;
    *) exit 2 ;;
esac
