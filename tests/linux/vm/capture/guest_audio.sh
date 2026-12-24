# shellcheck shell=bash
# Real ALSA underruns on a software sound card, played by another process than the game.
for module in soundcore snd snd-timer snd-pcm snd-dummy; do
    /payload/bin/insmod "/payload/modules/$module.ko"
done
mkdir -p /usr/share
ln -s /payload/alsa /usr/share/alsa
chmod 666 /dev/snd/*

(sleep 3; as_player /payload/bin/underrun 3 >"$VM_OUT/underruns.txt") &
player=$!
capture_game "$VM_OUT/audio" --tier standard -- --threads --fps 60 --present-us 2000 --duration-s 6
wait "$player" || fail "the underrun player failed"
