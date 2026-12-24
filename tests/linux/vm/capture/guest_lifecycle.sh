# shellcheck shell=bash
# The game or the capture ends at an awkward moment.
game=(/payload/game/fake_game --threads --present-us 1000 --present-via procaddr)
note() { echo "$2" >"$VM_OUT/$1.txt"; }

# First byte of the driver's present function, in the memory of process $1.
present_offset=$(as_player /payload/game/fake_vkprobe | sed -n 's/^vkQueuePresentKHR \([^ ]*\) .*/\1/p')
present_byte() {
    local range map_offset start
    read -r range _ map_offset _ < <(grep 'r-xp.*libfake_icd.so' "/proc/$1/maps")
    start=$((0x${range%-*} + present_offset - 0x$map_offset))
    dd if="/proc/$1/mem" iflag=skip_bytes,count_bytes skip="$start" count=1 status=none | /payload/bin/od -An -tx1 | tr -d ' '
}

# SIGINT and SIGTERM in mid-capture: probes gone, files complete, game unharmed.
for signal in INT TERM; do
    dir="$VM_OUT/$signal"
    mkdir -p "$dir" && chmod 777 "$dir"
    as_player "${game[@]}" --wait-stop --fps 100 --duration-s 5 --stall stall-sleep@1000:100 --out "$dir/truth.json" &
    player=$!
    sleep 0.5
    note "$signal/before" "$(present_byte "$player")"
    "$STT" --run-as player --target-pid "$player" --dump-events "$dir/events.ndjson" --output-dir "$dir" \
        --session-file "$dir/session.jsonl" >"$dir/capture.log" 2>&1 &
    capture=$!
    wait_for "Watching the frames" "$dir/capture.log"
    note "$signal/during" "$(present_byte "$player")"
    kill -CONT "$player"
    sleep 2.5
    kill "-$signal" "$capture"
    rc=0
    wait "$capture" || rc=$?
    note "$signal/rc" "$rc"
    note "$signal/after" "$(present_byte "$player")"
    rc=0
    wait "$player" || rc=$?
    note "$signal/game_rc" "$rc"
done

# The game dies while the probes are being placed: 12 delays from 0 to 550 ms.
mkdir -p "$VM_OUT/dying" && chmod 777 "$VM_OUT/dying"
for ((i = 0; i < 12; i++)); do
    as_player "${game[@]}" --fps 100 --duration-s 20 --out /tmp/player/dying.json &
    player=$!
    sleep 0.3
    "$STT" --run-as player --target-pid "$player" --output-dir /tmp/player/dying >"$VM_OUT/dying/$i.log" 2>&1 &
    capture=$!
    sleep "$(printf '0.%03d' $((i * 50)))"
    kill -KILL "$player"
    wait "$player" 2>/dev/null || true
    sleep 0.6
    kill -INT "$capture" 2>/dev/null || true
    rc=0
    wait "$capture" || rc=$?
    note "dying/$i" "$rc"
done

# Waiting by name: the game runs, quits and starts again with another PID.
dir="$VM_OUT/restart"
mkdir -p "$dir" && chmod 777 "$dir"
"$STT" --run-as player -t fake_game --dump-events "$dir/events.ndjson" --output-dir "$dir" >"$dir/capture.log" 2>&1 &
capture=$!
sleep 1.5
for run in first second; do
    as_player "${game[@]}" --wait-stop --fps 60 --duration-s 4 --stall stall-sleep@2000:100 --out "$dir/$run.json" &
    player=$!
    wait_for "Watching the frames of process $player " "$dir/capture.log"
    kill -CONT "$player"
    wait "$player"
    sleep 2
done
kill -INT "$capture"
wait "$capture"

# A driver update under the running game: same file name, new file.
dir="$VM_OUT/stale"
mkdir -p "$dir" && chmod 777 "$dir"
as_player "${game[@]}" --wait-stop --fps 60 --duration-s 2 --out "$dir/truth.json" &
player=$!
sleep 0.5
note stale/before "$(present_byte "$player")"
cp /payload/game/libfake_icd.so /payload/game/updated.so
mv /payload/game/updated.so /payload/game/libfake_icd.so
"$STT" --run-as player --target-pid "$player" --output-dir "$dir" >"$dir/capture.log" 2>&1 &
capture=$!
wait_for "replaced on disk" "$dir/capture.log"
note stale/during "$(present_byte "$player")"
kill -CONT "$player"
rc=0
wait "$player" || rc=$?
note stale/game_rc "$rc"
kill -INT "$capture"
wait "$capture"
