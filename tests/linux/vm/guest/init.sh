#!/usr/bin/bash
# PID 1 of the test VM: mounts, runs the requested command, reports back, powers off.
export PATH=/usr/bin HOME=/root TMPDIR=/tmp

poweroff_now() {
    sync
    echo o >/proc/sysrq-trigger
    sleep 30
}

setup_mounts() {
    mkdir -p /proc /sys /dev /tmp /run /payload /out /scratch
    mount -t proc proc /proc
    mount -t sysfs sysfs /sys
    mount -t devtmpfs devtmpfs /dev
    mkdir -p /dev/pts /dev/shm
    mount -t devpts devpts /dev/pts
    mount -t tmpfs tmpfs /dev/shm
    ln -sf /proc/self/fd /dev/fd
    mount -t tracefs tracefs /sys/kernel/tracing
    mount -t debugfs debugfs /sys/kernel/debug
    mount -t bpf bpf /sys/fs/bpf
    mount -t cgroup2 cgroup2 /sys/fs/cgroup
    mount -t tmpfs tmpfs /tmp
    mount -t tmpfs tmpfs /run
    mount -t tmpfs -o size=256m tmpfs /out
    # uprobes attach to an inode: keep the payload on a tmpfs.
    mount -t tmpfs tmpfs /payload
    cp -a /payload_image/. /payload/
    rm -rf /payload_image
}

block_device() { # serial
    local dev
    for dev in /sys/block/vd*; do
        [[ "$(cat "$dev/serial")" == "$1" ]] && echo "/dev/${dev##*/}"
    done
}

port_device() { # name; port names arrive asynchronously
    local port i
    for ((i = 0; i < 200; i++)); do
        for port in /sys/class/virtio-ports/*; do
            if [[ -e "$port/name" && "$(cat "$port/name")" == "$1" ]]; then
                echo "/dev/${port##*/}"
                return 0
            fi
        done
        sleep 0.02
    done
    return 1
}

# Kills whatever the command left behind, so that the output pipes close.
kill_leftovers() { # keep_pid...
    local dir pid
    for dir in /proc/[0-9]*; do
        pid="${dir#/proc/}"
        [[ " 1 $$ $* " == *" $pid "* ]] || kill -9 "$pid" 2>/dev/null
    done
}

run_command() {
    local out err status cmd out_pid err_pid rc
    out="$(port_device vm.stdout)" && err="$(port_device vm.stderr)" \
        && status="$(port_device vm.status)" || return 1
    mapfile -d '' cmd </vm/cmd
    mkfifo /run/vm.out /run/vm.err
    cat /run/vm.out >"$out" &
    out_pid=$!
    cat /run/vm.err >"$err" &
    err_pid=$!
    (
        export VM_OUT=/out VM_SCRATCH=/scratch
        LD_LIBRARY_PATH="$(cat /vm/ld_library_path)"
        [[ -n "$LD_LIBRARY_PATH" ]] && export LD_LIBRARY_PATH
        cd /payload && exec "${cmd[@]}"
    ) </dev/null >/run/vm.out 2>/run/vm.err
    rc=$?
    kill_leftovers "$out_pid" "$err_pid"
    wait "$out_pid" "$err_pid"
    # Only regular files and directories travel back to the host.
    (cd /out && find . \( -type f -o -type d \) -print0 \
        | tar --null --no-recursion -T - -cf "$(block_device vmout)") || return 1
    echo "$rc" >"$status"
}

setup_mounts
mount -t ext4 "$(block_device vmscratch)" /scratch
run_command
poweroff_now
