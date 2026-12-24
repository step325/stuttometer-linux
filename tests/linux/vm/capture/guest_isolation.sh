# shellcheck shell=bash
# Other users can neither be observed nor make the capture lose frames.
as_stranger() { exec /payload/bin/setpriv --reuid 1001 --regid 1001 --clear-groups "$@"; }
game=(/payload/game/fake_game --threads --present-us 500 --present-via procaddr)

# No target: every process that maps the driver is probed, but only the user's may report.
dir="$VM_OUT/foreign"
mkdir -p "$dir" && chmod 777 "$dir"
as_player "${game[@]}" --wait-stop --fps 60 --duration-s 2 --out "$dir/truth.json" &
own=$!
as_stranger "${game[@]}" --wait-stop --fps 60 --duration-s 2 --out "$dir/stranger.json" &
stranger=$!
"$STT" --run-as player --dump-events "$dir/events.ndjson" --output-dir "$dir" >"$dir/capture.log" 2>&1 &
capture=$!
wait_for "writes one breakpoint byte" "$dir/capture.log"
sleep 2 # the driver query and the probes follow
kill -CONT "$own" "$stranger"
wait "$own" "$stranger"
sleep 0.5
kill -INT "$capture"
wait "$capture"

# By name: the stranger's process has the same name and the lower PID, and must not take the place.
dir="$VM_OUT/namesake"
mkdir -p "$dir" && chmod 777 "$dir"
as_stranger "${game[@]}" --wait-stop --fps 60 --duration-s 2 --out "$dir/stranger.json" &
stranger=$!
sleep 0.3
as_player "${game[@]}" --wait-stop --fps 60 --duration-s 2 --out "$dir/truth.json" &
own=$!
sleep 0.3
"$STT" --run-as player -t fake_game --dump-events "$dir/events.ndjson" --output-dir "$dir" >"$dir/capture.log" 2>&1 &
capture=$!
wait_for "Watching the frames\|belongs to another user" "$dir/capture.log"
kill -CONT "$own" "$stranger"
wait "$own" "$stranger"
sleep 0.5
kill -INT "$capture"
wait "$capture"

# Renames by the million, with the name of the game, from another user and from the player.
as_stranger /payload/bin/rename_storm 4 fake_game >/tmp/storm.log &
storm=$!
as_player /payload/bin/rename_storm 1 fake_game >/tmp/storm_own.log &
storm_own=$!
wait_for ready /tmp/storm.log
wait_for ready /tmp/storm_own.log
capture_game "$VM_OUT/storm" --verbose -- --threads --fps 500 --present-us 500 --duration-s 7 --present-via procaddr
kill "$storm" "$storm_own"
