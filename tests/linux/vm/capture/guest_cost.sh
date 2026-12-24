# shellcheck shell=bash
# Not a test: measures what the capture costs. The same game with and without it, in turn.
cpu_ns() { # pid: time on a CPU of all its threads
    local total=0 ran file
    for file in "/proc/$1/task/"*/schedstat; do
        read -r ran _ <"$file" && total=$((total + ran))
    done
    echo "$total"
}

run_once() { # name capture_options...
    local dir="$VM_OUT/$1" player capture=0 before own=0
    shift
    mkdir -p "$dir" && chmod 777 "$dir"
    as_player /payload/game/fake_game --wait-stop --threads --present-us 0 --present-via procaddr --fps 500 \
        --duration-s 9 --out "$dir/truth.json" &
    player=$!
    sleep 0.5
    if (($# > 0)); then
        "$STT" --run-as player --target-pid "$player" --output-dir /tmp/player/cost "$@" >"$dir/capture.log" 2>&1 &
        capture=$!
        wait_for "Watching the frames" "$dir/capture.log"
        own=$(cpu_ns "$capture")
    fi
    before=$(cpu_ns "$player")
    kill -CONT "$player"
    sleep 5
    /payload/bin/ping_pong 1 >"$dir/round_ns.txt"
    echo "$(($(cpu_ns "$player") - before))" >"$dir/game_cpu_ns.txt"
    if ((capture > 0)); then
        echo "$(($(cpu_ns "$capture") - own))" >"$dir/capture_cpu_ns.txt"
    fi
    wait "$player"
    if ((capture > 0)); then
        kill -INT "$capture"
        wait "$capture"
    fi
}

for ((i = 0; i < 5 * repeat; i++)); do
    run_once "off_$i"
    run_once "on_$i" --tier full
done
