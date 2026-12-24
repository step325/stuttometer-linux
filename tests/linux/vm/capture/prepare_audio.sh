# shellcheck shell=bash
# Adds a sound card made of software to the payload: kernel modules, module loader, ALSA files.
: "${payload:?}" "${here:?}"
modules="${VM_MODULES:-/usr/lib/modules/$(uname -r)}/kernel/sound"
mkdir -p "$payload/modules"
for module in soundcore core/snd core/snd-timer core/snd-pcm drivers/snd-dummy; do
    zstd -q -d "$modules/$module.ko.zst" -o "$payload/modules/${module##*/}.ko"
done
cp -L -- /usr/bin/kmod "$payload/bin/insmod"
cp -rL -- /usr/share/alsa "$payload/alsa"
cc -O2 -Wall -Wextra -Werror "$here/../../fixtures/pressure/underrun.c" -o "$payload/bin/underrun" -lasound
