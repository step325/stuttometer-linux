# shellcheck shell=bash
# Frames from the kernel: by name and by process id. Then targets that are not there, and a source that cannot start.
for module in drm drm_kms_helper drm_shmem_helper vgem; do
    [[ ! -f "/payload/modules/$module.ko" ]] || /payload/bin/insmod "/payload/modules/$module.ko"
done
device="$(echo /dev/dri/renderD*)"
[[ -c "$device" ]] || fail "no graphics device"
chmod 666 "$device"

begin() { # name options: starts a capture
    dir="$VM_OUT/$1"
    shift
    mkdir -p "$dir" && chmod 777 "$dir"
    "${program:-$STT}" --run-as player --output-dir "$dir" --dump-events "$dir/events.ndjson" "$@" >"$dir/capture.log" 2>&1 &
    capture=$!
}
end() { # stops it and notes how it ended
    local rc=0
    kill -INT "$capture" 2>/dev/null || true
    wait "$capture" || rc=$?
    echo "$rc" >"$dir/rc"
}
play() { # frames stalled_frame: starts the game
    as_player /payload/bin/drm_game "$device" "$1" "$2" "$dir/truth.txt" &
    player=$!
}

begin by_name -t drm_game --frame-source kernel
sleep 1.5
play 300 200
echo "$player" >"$dir/pid"
wait "$player"
sleep 0.7 # the last trigger needs its post window
end

dir="$VM_OUT/by_pid" && mkdir -p "$dir" && chmod 777 "$dir"
play 300 200
echo "$player" >"$dir/pid"
sleep 0.3
begin by_pid --target-pid "$player" --frame-source kernel
wait "$player"
wait_for "target has ended" "$dir/capture.log"
kill -0 "$capture" && touch "$dir/still_running" # it only says so
end

begin missing --target-pid 999999
sleep 2
end

# Without its only source of frames a capture has no use: it ends by itself, with an error.
program=/payload/bin/stuttometer_blind
begin blind -t drm_game --frame-source kernel
for ((i = 0; i < 100; i++)); do
    kill -0 "$capture" 2>/dev/null || break
    sleep 0.1
done
kill -0 "$capture" 2>/dev/null && touch "$dir/still_running"
end
