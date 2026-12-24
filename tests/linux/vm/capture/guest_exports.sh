# shellcheck shell=bash
# Every output at once, then the same with --redact. The game and one directory carry the
# user's name, and one directory is not valid UTF-8.
cp /payload/game/fake_game "/payload/game/player demo"
stalls=(--stall stall-sleep@800:100 --stall stall-pipeline@3200:60 --stall stall-alloc@5600:384)

# Leftovers of older sessions, to be rotated away.
# shellcheck disable=SC2016
make_old_reports='mkdir -p "$1"; for ((i = 1; i <= 105; i++)); do
    : >"$1/stutto_report_${i}_1.json"
    touch -d "2020-01-01 $((i / 60)):$((i % 60)):00" "$1/stutto_report_${i}_1.json"
done'

run_exports() { # out_dir capture_options...
    local dir="$1" game capture i
    shift
    mkdir -p "$dir"
    chmod 777 "$dir"
    (as_player /usr/bin/bash -c "$make_old_reports" _ "$dir/reports")
    as_player "/payload/game/player demo" --wait-stop --threads --fps 60 --present-us 2000 --present-via procaddr \
        --duration-s 8 "${stalls[@]}" --out "$dir/truth.json" &
    game=$!
    sleep 0.5
    "$STT" --run-as player --target-pid "$game" --refresh-hz 60 --output-dir "$dir/reports" --output "$dir/last.json" \
        --export-csv "$dir/last.csv" --session-file "$dir/home/player/session.jsonl" --dump-events - "$@" \
        >"$dir/events.ndjson" 2>"$dir/capture.log" &
    capture=$!
    wait_for "Watching the frames" "$dir/capture.log"
    kill -CONT "$game"
    wait "$game"
    sleep 0.7
    kill -INT "$capture"
    wait "$capture"
}

run_exports "$VM_OUT/plain"
run_exports "$VM_OUT/redacted" --redact --redact-addresses

# A directory name of raw bytes. Listed here: the way back to the host may change it. The CSV file cannot
# be written, and the message about it must not name the user.
odd=$'/tmp/player/r\xff'
as_player /payload/game/fake_game --wait-stop --fps 60 --duration-s 2 --present-us 2000 --stall stall-sleep@800:100 --out /tmp/player/t.json &
game=$!
sleep 0.5
"$STT" --run-as player --target-pid "$game" --output-dir "$odd" --max-reports 1 \
    --redact --export-csv /home/player/absent/last.csv >"$VM_OUT/odd.log" 2>&1 &
capture=$!
wait_for "Watching the frames" "$VM_OUT/odd.log"
kill -CONT "$game"
echo "$game" >"$VM_OUT/odd_pid.txt"
wait "$capture"
find "$odd" -name 'stutto_report_1_*.json' | wc -l >"$VM_OUT/odd_reports.txt"
wait "$game" || true
