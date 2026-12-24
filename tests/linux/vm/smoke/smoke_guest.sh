#!/usr/bin/bash
# Runs inside the VM: one fake game per case, each traced by smoke_probe.
# Arguments: sleep stall of the main case in ms (0: none), check to break (or empty).
set -euo pipefail

inject="$1" broken="${2:-}"
offsets="$(./fake_vkprobe)"

driver() { # function name: probe location inside the fake driver
    echo "libfake_icd.so@$(awk -v name="$1" '$1 == name { print $2 }' <<<"$offsets")"
}

run_case() { # name probe... -- game options...
    local name="$1" game probes=()
    shift
    while [[ "$1" != -- ]]; do
        probes+=("$1")
        shift
    done
    shift
    mkdir -p "$VM_OUT/$name"
    ./fake_game --wait-stop --threads --fps 60 --present-us 2000 --disk-dir "$VM_SCRATCH" \
        "$@" --out "$VM_OUT/$name/truth.json" &
    game=$!
    ./smoke_probe "$game" "$VM_OUT/$name/events.json" "${probes[@]}"
    wait "$game"
}

export_present="present:libfakevulkan.so:vkQueuePresentKHR"
driver_present="present:$(driver vkQueuePresentKHR)"

stalls=(--stall stall-pagefault@2000:4:major=1)
((inject > 0)) && stalls+=(--stall "stall-sleep@1000:$inject")
run_case export "$export_present" -- --duration-s 3 "${stalls[@]}"

# Break "procaddr": probe only the export, which a real game never crosses.
probe="$driver_present"
[[ "$broken" == procaddr ]] && probe="$export_present"
run_case procaddr "$probe" "pipeline:$(driver vkCreateGraphicsPipelines)" -- \
    --duration-s 1.5 --present-via procaddr --stall stall-pipeline@500:50:worker=1

# Break "mixed": no outermost call rule, so crossing two probes counts twice.
[[ "$broken" == mixed ]] && export SMOKE_NO_DEDUP=1
run_case mixed "$export_present" "$driver_present" \
    "pipeline:libfakevulkan.so:vkCreateComputePipelines" \
    "pipeline:$(driver vkCreateComputePipelines)" -- \
    --duration-s 1.5 --present-via mixed --stall stall-pipeline@500:50:compute=1:export=1
unset SMOKE_NO_DEDUP

# Break "egl" or "glx": probe a function that the frames never call.
egl=eglSwapBuffers glx=glXSwapBuffers
[[ "$broken" == egl ]] && egl=fake_present_set_us
[[ "$broken" == glx ]] && glx=fake_present_set_us
run_case egl "present:libfakeegl.so:$egl" -- --duration-s 1.5 --api egl
run_case glx "present:libfakegl.so:$glx" -- --duration-s 1.5 --api glx
