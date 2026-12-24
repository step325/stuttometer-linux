#!/usr/bin/env bash
# Installs on a GitHub runner (Ubuntu 26.04) what the build and the tests need, from the
# repositories of the distribution. Not for a PC: it changes the system.
# usage: install_packages.sh [vm]    vm: also what the live tests need, and access to /dev/kvm
set -euo pipefail

[[ "${GITHUB_ACTIONS:-}" == true ]] || { echo "install_packages: only for GitHub runners" >&2; exit 2; }

# qt6-base-dev is for the launcher, which is built when Qt 6.5 or newer is found; its tests draw text.
# The tests copy programs such as "sleep" under other names: the ones that Ubuntu installs by default
# refuse that, so the GNU versions take their place. The guest of the VM is made of them too.
# "fish" is there because the launcher prints a command line that must also work in that shell.
packages=(bpftool clang cmake coreutils-from-gnu coreutils-from-uutils- fish fontconfig fonts-dejavu-core
    g++ libbpf-dev libdrm-dev libelf-dev llvm make ninja-build pkg-config qt6-base-dev zlib1g-dev)
if [[ "${1:-}" == vm ]]; then
    packages+=(cpio e2fsprogs gawk jq kmod libasound2-data libasound2-dev qemu-system-x86 zstd)
fi

sudo apt-get -o Acquire::Retries=5 update -q
sudo DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=5 install -y -q --no-install-recommends \
    --allow-remove-essential "${packages[@]}"

[[ "${1:-}" != vm ]] || sudo chmod 666 /dev/kvm

echo "::group::Versions"
for tool in g++ clang cmake bpftool qemu-system-x86_64 qmake6 ls; do
    command -v "$tool" >/dev/null || continue
    echo "$tool: $("$tool" --version 2>&1 | head -n 2 | paste -sd' ')"
done
echo "libbpf: $(pkg-config --modversion libbpf)"
echo "::endgroup::"
