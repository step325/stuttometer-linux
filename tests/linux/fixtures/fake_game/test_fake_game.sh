#!/usr/bin/env bash
# Unit tests for the fake game on the host, without root.
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
out="${OUT:-$here/.build}"
work="$(mktemp -d)"
trap 'rm -rf -- "${work:?}"' EXIT

for api in vulkan egl glx; do
    "$out/fake_game" --api "$api" --fps 100 --duration-s 0.3 --present-us 1000 \
        --out "$work/$api.json"
done

cat >"$work/scenario" <<'SPEC'
# one stall per line
stall-sleep@200:80
stall-cpu@500:60:threads=4:cpu=0
stall-disk@800:4
stall-pagefault@1000:16
stall-pagefault@1100:4:major=1
stall-alloc@1200:32
SPEC
"$out/fake_game" --fps 60 --duration-s 1.6 --threads --disk-dir "$work" \
    --scenario "$work/scenario" --out "$work/scenario.json"

for bad in "stall-nope@1:1" "stall-sleep@1" "stall-sleep@-1:5" "stall-sleep@1:5:foo=1"; do
    if "$out/fake_game" --duration-s 0.1 --stall "$bad" --out "$work/bad.json" 2>/dev/null; then
        echo "FAIL: accepted invalid stall '$bad'"
        exit 1
    fi
done

# Calls through vkGetDeviceProcAddr, mixed calls and pipeline compilation.
for via in export procaddr mixed; do
    "$out/fake_game" --present-via "$via" --fps 100 --duration-s 0.3 --out "$work/via_$via.json"
done
"$out/fake_game" --fps 60 --duration-s 1 --disk-dir "$work" --stall stall-pipeline@100:40 \
    --stall stall-pipeline@300:40:compute=1:worker=1 --stall stall-pipeline@500:40:export=1 \
    --out "$work/pipeline.json"
for bad in "--present-via nope" "--api egl --present-via procaddr" \
    "--api glx --stall stall-pipeline@1:1"; do
    read -ra args <<<"$bad"
    if "$out/fake_game" --duration-s 0.1 "${args[@]}" --out "$work/bad.json" 2>/dev/null; then
        echo "FAIL: accepted '$bad'"
        exit 1
    fi
done

# The log has a line for each frame after the first second; a library can be loaded while the game runs.
"$out/fake_game" --fps 100 --duration-s 1.5 --mangohud-log "$work" --load-late "$out/libfakeegl.so@200" --out "$work/log.json"
rows=$(grep -c '^[0-9]' "$work"/fake_game_*.csv)
((rows >= 45 && rows <= 51)) || { echo "FAIL: $rows rows in the MangoHud log"; exit 1; }
if "$out/fake_game" --duration-s 0.1 --load-late "$out/missing.so@0" --out "$work/bad.json" 2>/dev/null; then
    echo "FAIL: a missing late library was accepted"
    exit 1
fi

# The driver functions have no symbol, and fake_vkprobe tells where they are.
if nm -D --defined-only "$out/libfake_icd.so" | grep -E 'QueuePresent|Pipelines'; then
    echo "FAIL: driver functions are in .dynsym"
    exit 1
fi
"$out/fake_vkprobe" >"$work/offsets.txt"

python3 -I "$here/check_truth.py" "$work" "$out"
echo "fake_game tests passed"
