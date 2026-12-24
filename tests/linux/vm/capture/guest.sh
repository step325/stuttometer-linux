#!/usr/bin/bash
# Runs inside the VM as root: one case per invocation.
set -euo pipefail

readonly PLAYER=1000
readonly STT=/payload/bin/stuttometer
export LD_LIBRARY_PATH=
echo "player:x:$PLAYER:$PLAYER::/tmp/player:/bin/bash" >>/etc/passwd
echo "player:x:$PLAYER:" >>/etc/group
mkdir -p /tmp/player
chmod 777 "$VM_OUT" "$VM_SCRATCH" /tmp/player

# Replaces the calling (sub)shell, so that $! is the PID of the program itself.
as_player() { exec /payload/bin/setpriv --reuid "$PLAYER" --regid "$PLAYER" --clear-groups "$@"; }

fail() { echo "guest: $*" >&2; exit 1; }

wait_for() { # pattern file
    local i
    for ((i = 0; i < 400; i++)); do
        grep -q -- "$1" "$2" 2>/dev/null && return 0
        sleep 0.1
    done
    cat "$2" >&2
    fail "no '$1' in $2 after 40 s"
}

# Capture of one paused game: starts it, attaches, lets it run, stops the capture.
# Files: truth.json, events.ndjson, report_*.json, capture.log, status.txt
capture_game() { # out_dir capture_options -- game_options
    local dir="$1" options=() game capture i
    shift
    while [[ "$1" != -- ]]; do options+=("$1"); shift; done
    shift
    mkdir -p "$dir"
    chmod 777 "$dir"
    as_player /payload/game/fake_game --wait-stop --disk-dir "$VM_SCRATCH" "$@" --out "$dir/truth.json" &
    game=$!
    for ((i = 0; i < 100; i++)); do
        grep -q '^State:.T' "/proc/$game/status" 2>/dev/null && break
        sleep 0.05
    done
    code_bytes "$game" "$dir/before.code"
    "$STT" --run-as player --target-pid "$game" --dump-events "$dir/events.ndjson" --output-dir "$dir" \
        "${options[@]}" >"$dir/capture.log" 2>&1 &
    capture=$!
    wait_for "${capture_ready:-Watching the frames}" "$dir/capture.log"
    cp "/proc/$capture/status" "$dir/status.txt"
    kill -CONT "$game"
    [[ -z "${code_after_s:-}" ]] || { sleep "$code_after_s" && code_bytes "$game" "$dir/during.code"; }
    wait "$game" || fail "the game failed"
    sleep 0.7 # the last trigger needs its post window
    kill -INT "$capture"
    wait "$capture" || { cat "$dir/capture.log" >&2; fail "the capture failed"; }
}

# First byte of the driver's present function, in the memory of process $1.
present_offset=$(as_player /payload/game/fake_vkprobe | sed -n 's/^vkQueuePresentKHR \([^ ]*\) .*/\1/p')
present_byte() {
    local range map_offset start
    read -r range _ map_offset _ < <(grep 'r-xp.*libfake_icd.so' "/proc/$1/maps")
    start=$((0x${range%-*} + present_offset - 0x$map_offset))
    dd if="/proc/$1/mem" iflag=skip_bytes,count_bytes skip="$start" count=1 status=none | /payload/bin/od -An -tx1 | tr -d ' '
}

# The code of the graphics libraries as it is in the memory of process $1: a probe changes a byte of it.
code_bytes() { # pid file
    local range start end
    while read -r range _; do
        start=$((0x${range%-*})) end=$((0x${range#*-}))
        dd if="/proc/$1/mem" iflag=skip_bytes,count_bytes skip="$start" count=$((end - start)) status=none
    done < <(grep 'r-xp.*libfake' "/proc/$1/maps") >"$2"
}

# CPU time the host took away from the VM: "uptime_seconds stolen_ticks cpus" every 50 ms. A timer
# interrupt that the host suspends half way looks milliseconds long from in here.
sample_steal() {
    local up stolen cpus
    cpus=$(grep -c '^cpu[0-9]' /proc/stat)
    mkfifo "$VM_SCRATCH/never" && exec 9<>"$VM_SCRATCH/never"
    while :; do
        read -r _ _ _ _ _ _ _ _ stolen _ </proc/stat
        read -r up _ </proc/uptime
        echo "$up $stolen $cpus"
        read -rt 0.05 <&9 || true
    done
}
sample_steal >"$VM_OUT/steal.txt" &

case_name="$1"
# shellcheck disable=SC2034
repeat="$2"
# shellcheck source=/dev/null
source "/payload/guest_$case_name.sh"
