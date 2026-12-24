# shellcheck shell=bash
# Memory without a free huge page: the game's large allocation has to compact and reclaim.
echo always >/sys/kernel/mm/transparent_hugepage/enabled
echo always >/sys/kernel/mm/transparent_hugepage/defrag
echo 0 >/proc/sys/vm/compaction_proactiveness
compactions() { sed -n 's/^compact_stall //p' /proc/vmstat; }

# Whether the kernel has to compact depends on its own background work, which a slow host gives more
# time. The stimulus is repeated until the kernel's counter moves; the check then judges that attempt.
for attempt in 1 2 3; do
    echo "attempt $attempt"
    rm -rf "${VM_OUT:?}/compaction"
    free_mb="$(awk '/^MemAvailable/ { print int($2 / 1024) }' /proc/meminfo)"
    /payload/bin/fragment "$((free_mb - 150))" >/tmp/fragment.log &
    fragment=$!
    wait_for ready /tmp/fragment.log
    cat /proc/buddyinfo /proc/meminfo >"$VM_OUT/memory.txt"
    cp /proc/vmstat "$VM_OUT/before.txt"
    stalls_before=$(compactions)
    capture_game "$VM_OUT/compaction" --tier standard -- --threads --fps 60 --present-us 2000 --duration-s 3 \
        --stall stall-alloc@1000:200
    cp /proc/vmstat "$VM_OUT/after.txt"
    (($(compactions) == stalls_before)) || break
    kill "$fragment"
    wait "$fragment" || true
done
