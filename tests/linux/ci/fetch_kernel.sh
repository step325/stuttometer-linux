#!/usr/bin/env bash
# Unpacks a kernel for the VM test bench, without installing it: the generic one of the distribution
# (Ubuntu), or with "oldest" a 6.6, the oldest series that the program supports. The kernel of the
# hosted runners has no sound and is readable by root only.
# usage: fetch_kernel.sh DIR [oldest]
# Prints VM_KERNEL=... and VM_MODULES=..., the variables that the bench reads.
set -euo pipefail

(($# == 1)) || [[ $# == 2 && "$2" == oldest ]] || { echo "usage: fetch_kernel.sh DIR [oldest]" >&2; exit 2; }
mkdir -p -- "$1"
dir="$(cd -- "$1" && pwd)"

fetch_distribution() {
    # linux-image-generic only depends on the packages of the current version.
    release="$(apt-cache depends linux-image-generic | sed -n 's/^ *Depends: linux-image-\([0-9].*-generic\)$/\1/p')"
    [[ "$release" =~ ^[0-9][0-9a-z.-]+$ ]] || { echo "fetch_kernel: no generic kernel found" >&2; exit 1; }
    packages=("linux-image-$release" "linux-modules-$release")
    extra="linux-modules-extra-$release"
    [[ -z "$(apt-cache search --names-only "^$extra\$")" ]] || packages+=("$extra")

    # A mirror that sends a few kB/s never fails: once it used up the hour of the whole job.
    local attempt
    for attempt in 1 2 3; do
        timeout 300 apt-get -o Acquire::Retries=5 download -q "${packages[@]}" >&2 && return
        echo "fetch_kernel: attempt $attempt failed or took more than 5 minutes" >&2
    done
    exit 1
}

# Built by Ubuntu from the unmodified sources. The sums are fixed here: the server is not trusted.
fetch_oldest() {
    local url=https://kernel.ubuntu.com/mainline/v6.6.166/amd64 package
    release=6.6.166-0606166-generic
    cat >SHA256SUMS <<'EOF'
8b2489eef11875c8e79fb837ebc2c65596f32a80659bc6f210d3e738865e1f20  linux-image-unsigned-6.6.166-0606166-generic_6.6.166-0606166.202612191447_amd64.deb
04f7eae581e0be5ab33fcb7cb21013ca60a6dc0fac9bfff425e4fdeb973f9f16  linux-modules-6.6.166-0606166-generic_6.6.166-0606166.202612191447_amd64.deb
EOF
    while read -r _ package; do
        curl -fsS --retry 5 --speed-limit 100000 --speed-time 60 -O "$url/$package"
    done <SHA256SUMS
    sha256sum -c SHA256SUMS >&2
}

cd -- "$dir"
if [[ "${2:-}" == oldest ]]; then fetch_oldest; else fetch_distribution; fi
for package in ./*.deb; do
    dpkg-deb -x "$package" root
done
rm -f ./*.deb

modules="$(find "$dir/root" -type d -path "*/modules/$release" -print -quit)"
[[ -r "$dir/root/boot/vmlinuz-$release" && -d "$modules/kernel" ]] \
    || { echo "fetch_kernel: unexpected package contents" >&2; exit 1; }
echo "VM_KERNEL=$dir/root/boot/vmlinuz-$release"
echo "VM_MODULES=$modules"
