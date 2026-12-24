#!/usr/bin/bash
# Stands in for stuttometer-vkprobe: same output format, offsets of the fake driver.
# The guest has no GPU, so the real helper has nothing to load there.
set -euo pipefail

echo "stt-vkprobe 1"
printf 'gpu Fake \xc2\x9b31m GPU\n' # a driver chooses its name: an escape in one character
while read -r name offset path; do
    case "$name" in
        vkQueuePresentKHR) api=1 ;;
        vkCreateGraphicsPipelines) api=4 ;;
        vkCreateComputePipelines) api=5 ;;
        *) exit 1 ;;
    esac
    echo "site $api $(stat -c '%d %i' "$path") $((offset)) $path"
done < <(/payload/game/fake_vkprobe)
echo "end"
