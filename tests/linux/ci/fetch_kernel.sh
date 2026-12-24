#!/usr/bin/env bash
# Unpacks the generic kernel of the distribution (Ubuntu) for the VM test bench, without
# installing it. The kernel of the hosted runners has no sound and is readable by root only.
# usage: fetch_kernel.sh DIR
# Prints VM_KERNEL=... and VM_MODULES=..., the variables that the bench reads.
set -euo pipefail

(($# == 1)) || { echo "usage: fetch_kernel.sh DIR" >&2; exit 2; }
mkdir -p -- "$1"
dir="$(cd -- "$1" && pwd)"

# linux-image-generic only depends on the packages of the current version.
release="$(apt-cache depends linux-image-generic | sed -n 's/^ *Depends: linux-image-\([0-9].*-generic\)$/\1/p')"
[[ "$release" =~ ^[0-9][0-9a-z.-]+$ ]] || { echo "fetch_kernel: no generic kernel found" >&2; exit 1; }
packages=("linux-image-$release" "linux-modules-$release")
extra="linux-modules-extra-$release"
[[ -z "$(apt-cache search --names-only "^$extra\$")" ]] || packages+=("$extra")

cd -- "$dir"
apt-get -o Acquire::Retries=5 download -q "${packages[@]}" >&2
for package in ./*.deb; do
    dpkg-deb -x "$package" root
done
rm -f ./*.deb

modules="$(find "$dir/root" -type d -path "*/modules/$release" -print -quit)"
[[ -r "$dir/root/boot/vmlinuz-$release" && -d "$modules/kernel" ]] \
    || { echo "fetch_kernel: unexpected package contents" >&2; exit 1; }
echo "VM_KERNEL=$dir/root/boot/vmlinuz-$release"
echo "VM_MODULES=$modules"
