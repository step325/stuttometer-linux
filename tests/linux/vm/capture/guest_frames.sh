# shellcheck shell=bash
# Frames must be counted once, whatever way the game reaches the present function.
options=(--tier full)
game=(--threads --fps 60 --present-us 2000 --duration-s 2)

for via in export procaddr mixed; do
    capture_game "$VM_OUT/$via" "${options[@]}" -- "${game[@]}" --present-via "$via"
done
for api in egl glx; do
    capture_game "$VM_OUT/$api" "${options[@]}" -- "${game[@]}" --api "$api"
done

# No driver offsets: the capture must learn the driver function from the game itself.
mv /payload/bin/stuttometer-vkprobe /payload/bin/unused
capture_game "$VM_OUT/discovery" "${options[@]}" -- "${game[@]}" --present-via procaddr
mv /payload/bin/unused /payload/bin/stuttometer-vkprobe

# Capture first, game later, matched by name: the usual order.
dir="$VM_OUT/by_name"
mkdir -p "$dir" && chmod 777 "$dir"
"$STT" --run-as player --target-process fake_game --dump-events "$dir/events.ndjson" --output-dir "$dir" \
    "${options[@]}" >"$dir/capture.log" 2>&1 &
capture=$!
wait_for "writes one breakpoint byte" "$dir/capture.log" # stdout is buffered, stderr is not
sleep 1
cp "/proc/$capture/status" "$dir/status.txt"
(as_player /payload/game/fake_game "${game[@]}" --present-via procaddr --out "$dir/truth.json")
sleep 0.5
kill -INT "$capture"
wait "$capture" || fail "the capture failed"
