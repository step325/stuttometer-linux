# shellcheck shell=bash
# A graphics device made of software, and a game that sends it the request of the NVIDIA driver.
: "${payload:?}" "${here:?}"
modules="${VM_MODULES:-/usr/lib/modules/$(uname -r)}/kernel/drivers/gpu/drm"
mkdir -p "$payload/modules"
# Which of these are modules, and which are part of the kernel, differs between distributions. In the order of loading.
for module in drm drm_kms_helper drm_shmem_helper vgem/vgem; do
    [[ -f "$modules/$module.ko.zst" ]] || continue
    zstd -q -d "$modules/$module.ko.zst" -o "$payload/modules/${module##*/}.ko"
done
[[ -f "$payload/modules/vgem.ko" ]] || { echo "this kernel has no vgem module: nothing can be proved" >&2; exit 77; }
cp -L -- /usr/bin/kmod "$payload/bin/insmod"
cc -O2 -Wall -Wextra -Werror "$here/../../fixtures/drm_game.c" -o "$payload/bin/drm_game"
# A program whose BPF object names a function that no kernel has: this source cannot start.
LC_ALL=C sed 's/drm_ioctl/drm_ioctX/g' "$payload/bin/stuttometer" >"$payload/bin/stuttometer_blind"
chmod 755 "$payload/bin/stuttometer_blind"
