# shellcheck shell=bash
# A game with an anti-cheat gets no probe; one that loads it later loses its probes at once.
note() { echo "$2" >"$VM_OUT/$1.txt"; }
folder() { mkdir -p "$VM_OUT/$1" && chmod 777 "$VM_OUT/$1"; }

# Starts the paused game given as a command, then a capture that has to end by itself. Reads the byte of the
# present function and all graphics code while the capture runs.
refused() { # name capture_seconds command...
    local dir="$VM_OUT/$1" limit="$2" rc=0 i player capture
    folder "$1"
    shift 2
    "$@" --wait-stop --threads --fps 60 --duration-s 1 --out "$dir/truth.json" &
    player=$!
    sleep 0.5
    code_bytes "$player" "$dir/before.code"
    "$STT" --run-as player --target-pid "$player" --dump-events "$dir/events.ndjson" --output-dir "$dir" \
        >"$dir/capture.log" 2>&1 &
    capture=$!
    for ((i = 0; i < limit * 20; i++)); do
        kill -0 "$capture" 2>/dev/null || break
        code_bytes "$player" "$dir/during_$i.code"
        sleep 0.05
    done
    kill -0 "$capture" 2>/dev/null && kill -KILL "$capture"
    wait "$capture" || rc=$?
    note "${dir##*/}/rc" "$rc"
    code_bytes "$player" "$dir/after.code"
    kill -CONT "$player"
    rc=0
    wait "$player" || rc=$?
    note "${dir##*/}/game_rc" "$rc"
}

protected_game() { as_player env LD_LIBRARY_PATH= /payload/protected/fake_game "$@"; }
steam_game() { as_player env SteamAppId=730 /payload/game/fake_game "$@"; }
# Looks like a Windows game whose folder cannot be told.
lost_game() { cd / && as_player /usr/bin/bash -c 'exec -a "Q:\nowhere\game.exe" /payload/game/fake_game "$@"' bash "$@"; }

refused signature 10 protected_game
refused steam_id 10 steam_game
refused unclear 15 lost_game

# The library comes two seconds after the first frame, with the probes in place.
dir="$VM_OUT/late"
folder late
as_player /payload/game/fake_game --wait-stop --threads --fps 60 --duration-s 5 --present-via procaddr \
    --load-late /payload/runtime/v2/easyanticheat_x64.so@2000 --out "$dir/truth.json" &
player=$!
sleep 0.5
note late/before "$(present_byte "$player")"
"$STT" --run-as player --target-pid "$player" --dump-events "$dir/events.ndjson" --output-dir "$dir" >"$dir/capture.log" 2>&1 &
capture=$!
wait_for "Watching the frames" "$dir/capture.log"
note late/during "$(present_byte "$player")"
kill -CONT "$player"
for ((i = 0; i < 80; i++)); do kill -0 "$capture" 2>/dev/null && sleep 0.05; done
note late/after "$(present_byte "$player")"
kill -KILL "$capture" 2>/dev/null || true # it has to end by itself
rc=0
wait "$capture" || rc=$?
note late/rc "$rc"
rc=0
wait "$player" || rc=$?
note late/game_rc "$rc"

# Without the name of a game nothing starts: it would mean a probe in every program.
rc=0
"$STT" --run-as player --output-dir /tmp/player/none >"$VM_OUT/no_target.log" 2>&1 || rc=$?
note no_target "$rc"
