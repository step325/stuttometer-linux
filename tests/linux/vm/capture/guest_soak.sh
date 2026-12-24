# shellcheck shell=bash
# A long capture: $repeat minutes at 60 FPS with a stall every 20 s, memory and descriptors sampled every 5 s.
dir="$VM_OUT/soak"
mkdir -p "$dir/reports" && chmod 777 "$dir" "$dir/reports"
stalls=()
for ((i = 0; i < 3 * repeat; i++)); do
    case $((i % 3)) in
        0) stall=stall-sleep value=100 ;;
        1) stall=stall-pipeline value=60 ;;
        2) stall=stall-alloc value=128 ;;
    esac
    stalls+=(--stall "$stall@$((10000 + i * 20000)):$value")
done
as_player /payload/game/fake_game --wait-stop --threads --present-us 2000 --present-via procaddr --fps 60 \
    --duration-s $((60 * repeat)) "${stalls[@]}" --out "$dir/truth.json" &
game=$!
sleep 0.5
"$STT" --run-as player --target-pid "$game" --dump-events "$dir/events.ndjson" --output-dir "$dir/reports" \
    --session-file "$dir/session.jsonl" >"$dir/capture.log" 2>&1 &
capture=$!
wait_for "Watching the frames" "$dir/capture.log"
kill -CONT "$game"
while [[ -d "/proc/$game" && "$(</proc/"$game"/stat)" != *") Z "* ]]; do
    descriptors=("/proc/$capture/fd/"*)
    memory=$(sed -n 's/^VmRSS:[^0-9]*\([0-9]*\).*/\1/p' "/proc/$capture/status")
    threads=("/proc/$capture/task/"*)
    read -r up _ </proc/uptime
    echo "$up $memory ${#descriptors[@]} ${#threads[@]}" >>"$dir/samples.txt"
    sleep 5
done
wait "$game"
sleep 0.7
kill -INT "$capture"
wait "$capture"
