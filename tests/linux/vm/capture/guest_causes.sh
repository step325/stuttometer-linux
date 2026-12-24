# shellcheck shell=bash
# One capture per kind of stall. Every stall is injected $count times, more with CAPTURE_REPEAT.
count=$((2 * repeat))
stalls() { # kind value: starts are further apart than a slow stall plus 1.4 s without reports
    local i
    for ((i = 0; i < count; i++)); do
        printf '%s\n' --stall "$1@$((800 + i * 2400)):$2"
    done
}

scenario() { # name [kind value]
    local name="$1" injected=()
    (($# == 3)) && mapfile -t injected < <(stalls "$2" "$3")
    capture_game "$VM_OUT/$name" --tier full -- --threads --fps 60 --present-us 2000 --present-via procaddr \
        --duration-s "$(((5 * count + 1) / 2))" "${injected[@]}"
}

disk_hogs() { # keeps the queue of the scratch disk full, so that single requests take long
    local i
    for ((i = 0; i < 8; i++)); do # few processes with huge reads: a busy disk, idle CPUs
        dd if=/dev/zero of="$VM_SCRATCH/hog$i" bs=64M count=1 oflag=direct status=none
        while dd if="$VM_SCRATCH/hog$i" of=/dev/null bs=64M iflag=direct status=none; do :; done &
    done
}

scenario clean
scenario sleep stall-sleep 100
scenario cpu stall-cpu 100:threads=4:cpu=1
scenario major_fault stall-pagefault 16:major=1
scenario minor_fault stall-pagefault 128
scenario alloc stall-alloc 384
scenario graphics_pipeline stall-pipeline 60
scenario compute_pipeline stall-pipeline 60:compute=1:worker=1
scenario disk_quick stall-disk 160
disk_hogs
# Other frames come late too on a busy disk, and their cooldown hides some stalls: inject more.
# 24 MiB: a fast host serves 8 MiB in 30 ms, too short to be seen.
count=$((4 * repeat))
scenario disk_busy stall-disk 24
