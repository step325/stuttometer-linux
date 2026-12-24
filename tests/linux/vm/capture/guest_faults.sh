# shellcheck shell=bash
# What fails must be said, and must not take the rest down.
game=(/payload/game/fake_game --threads --present-us 1000 --present-via procaddr)

# Runs one capture of a paused game and keeps its exit code. The program is $program.
capture_faulty() { # out_dir game_options -- capture_options
    local dir="$1" options=() player capture rc=0
    shift
    while [[ "$1" != -- ]]; do options+=("$1"); shift; done
    shift
    mkdir -p "$dir" && chmod 777 "$dir"
    as_player "${game[@]}" --wait-stop "${options[@]}" --out "$dir/truth.json" &
    player=$!
    sleep 0.5
    "$program" --run-as player --target-pid "$player" "$@" >"$dir/capture.log" 2>&1 &
    capture=$!
    if wait_for "Watching the frames\|^error" "$dir/capture.log" && [[ -d "/proc/$capture" ]]; then
        kill -CONT "$player"
        during "$capture"
        wait "$player" || fail "the game failed"
        sleep 0.7
        kill -INT "$capture" 2>/dev/null || true
    else
        kill -KILL "$player"
    fi
    wait "$capture" || rc=$?
    echo "$rc" >"$dir/rc.txt"
}
during() { :; }
stalls=(--stall stall-alloc@1500:384 --stall stall-sleep@4000:100)

# One subsystem cannot be loaded.
program=/payload/bin/stt_no_memory
dir="$VM_OUT/no_memory"
capture_faulty "$dir" --fps 60 --duration-s 6 "${stalls[@]}" -- --output-dir "$dir" --dump-events "$dir/events.ndjson"
"$program" --run-as player --self-check >"$dir/self_check.log" 2>&1 || true

# None can.
program=/payload/bin/stt_refused
rc=0
mkdir -p "$VM_OUT/refused"
"$program" --run-as player --target-pid 1 --output-dir /tmp/player >"$VM_OUT/refused/capture.log" 2>&1 || rc=$?
echo "$rc" >"$VM_OUT/refused/rc.txt"

# The reader stands still until the ring buffer of the frames overflows, then goes on.
program="$STT"
during() { sleep 1; kill -STOP "$1"; sleep 18; kill -CONT "$1"; }
dir="$VM_OUT/overflow"
capture_faulty "$dir" --fps 1000 --present-us 0 --duration-s 23 --stall stall-sleep@21500:100 -- \
    --output-dir "$dir" --dump-events "$dir/events.ndjson"
during() { :; }

# The disk fills up: 64 KiB for all files together.
mkdir -p /tmp/player/full
/payload/bin/mount -t tmpfs -o size=64k,mode=777 tmpfs /tmp/player/full
dir="$VM_OUT/disk_full"
capture_faulty "$dir" --fps 200 --duration-s 6 "${stalls[@]}" -- --output-dir /tmp/player/full \
    --session-file /tmp/player/full/session.jsonl --dump-events /tmp/player/full/events.ndjson --export-csv /tmp/player/full/last.csv
cp /tmp/player/full/* "$dir/"

# The report directory exists, but the user cannot write there. Then one that cannot be made.
capture_faulty "$VM_OUT/read_only" --fps 60 --duration-s 6 "${stalls[@]}" -- --output-dir /etc
rc=0
"$STT" --run-as player -t game --output-dir /etc/never >"$VM_OUT/read_only/never.log" 2>&1 || rc=$?
echo "$rc" >"$VM_OUT/read_only/never_rc.txt"
[[ ! -e /etc/never ]] || fail "/etc/never was created"
