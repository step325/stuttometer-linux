#!/usr/bin/env bash
# Builds and runs every fuzz harness. Usage: run_fuzz.sh [seconds per harness, default 60]
#
# Fails when a harness finds a crash, a timeout, a leak or too much memory. Failing inputs are
# kept in <build>/fuzz/artifacts, found inputs in <build>/fuzz/corpus, logs in <build>/fuzz/logs;
# git ignores the build directory.
#
# Environment: STUTTO_FUZZ_BUILD_DIR, STUTTO_FUZZ_ONLY ("elf maps" runs only those).
set -euo pipefail

seconds=${1:-60}
[[ $seconds =~ ^[1-9][0-9]*$ ]] || { echo "usage: $0 [seconds]" >&2; exit 2; }

readonly SRC=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
readonly REPO=$(cd "$SRC/../../.." && pwd)
readonly BUILD=${STUTTO_FUZZ_BUILD_DIR:-$REPO/build-linux-fuzz}
readonly WORK=$BUILD/fuzz
readonly MAX_JOBS=4
readonly INPUT_TIMEOUT=5  # seconds for one input
readonly -a ALL=(elf maps vkprobe events text names config_gui config_cli redaction mangohud anticheat)

# harness: longest input, memory limit in MB, dictionary
declare -rA LIMITS=(
  [elf]="16384 1024 elf"
  [maps]="16384 512 maps"
  [vkprobe]="16384 512 vkprobe"
  [events]="9345 1024 -"
  [text]="4096 512 -"
  [names]="9216 512 -"
  [config_gui]="8192 512 config"
  [config_cli]="8192 512 config"
  [redaction]="4096 512 redaction"
  [mangohud]="32768 512 mangohud"
  [anticheat]="8192 512 anticheat"
)

export ASAN_OPTIONS=quarantine_size_mb=64:detect_stack_use_after_return=1:malloc_context_size=8
export UBSAN_OPTIONS=print_stacktrace=1
export TMPDIR=$WORK/tmp  # fuzz_names keeps its fake /proc here

build() {
  cmake -S "$REPO" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSTUTTO_FUZZ=ON \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ >"$WORK/logs/configure.log" ||
    { cat "$WORK/logs/configure.log"; return 1; }
  nice -n 10 cmake --build "$BUILD" --target stuttometer_fuzzers -- -j4
}

run_one() {
  local name=$1 max_len rss dict seeds=()
  read -r max_len rss dict <<<"${LIMITS[$name]}"
  mkdir -p "$WORK/corpus/$name" "$WORK/artifacts/$name"
  for dir in "$SRC/corpus/$name" "$WORK/seeds/$name"; do
    [[ -d $dir ]] && seeds+=("$dir")
  done
  local args=(-max_total_time="$seconds" -max_len="$max_len" -rss_limit_mb="$rss" -timeout="$INPUT_TIMEOUT"
    -print_final_stats=1 -artifact_prefix="$WORK/artifacts/$name/")
  [[ $dict == - ]] || args+=(-dict="$SRC/dict/$dict.dict")
  # New inputs go to the first directory; the stored seeds are only read.
  # exec: the trap below then stops the fuzzer itself, not a shell around it.
  exec nice -n 10 "$BUILD/fuzz_$name" "${args[@]}" "$WORK/corpus/$name" "${seeds[@]}" >"$WORK/logs/$name.log" 2>&1
}

report() {
  local name=$1 status=$2 log=$WORK/logs/$1.log runs cov
  runs=$(sed -n 's/^stat::number_of_executed_units: *//p' "$log" | tail -n 1)
  cov=$(grep -oE 'cov: [0-9]+ ft: [0-9]+' "$log" | tail -n 1 || true)
  printf '%-11s %-7s runs %-10s %s\n' "$name" "$([[ $status == 0 ]] && echo ok || echo "FAILED")" "${runs:-?}" "${cov:-}"
  [[ $status == 0 ]] || grep -E 'ERROR:|runtime error:|FUZZ_CHECK|terminate called|what\(\):|SUMMARY:|Test unit written' "$log" | sed 's/^/    /' || true
}

mkdir -p "$WORK/logs" "$TMPDIR"
build

read -r -a names <<<"${STUTTO_FUZZ_ONLY:-${ALL[*]}}"
trap 'kill $(jobs -p) 2>/dev/null || true' EXIT
trap 'exit 130' INT TERM
declare -A pids=()
for name in "${names[@]}"; do
  [[ -n ${LIMITS[$name]:-} ]] || { echo "unknown harness: $name" >&2; exit 2; }
  while (($(jobs -rp | wc -l) >= MAX_JOBS)); do wait -n || true; done
  run_one "$name" &
  pids[$name]=$!
done

failed=0
for name in "${names[@]}"; do
  status=0
  wait "${pids[$name]}" || status=$?
  ((status == 0)) || failed=1
  report "$name" "$status"
done
rm -rf "$TMPDIR"
exit "$failed"
