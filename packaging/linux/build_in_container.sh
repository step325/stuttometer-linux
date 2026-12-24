#!/usr/bin/env bash
# Runs inside the build container, without network: compiles /src (read only) and leaves the
# release in /out, with the launcher that build_launcher_in_container.sh left there. Environment: JOBS, SOURCE_DATE_EPOCH, SOURCE_COMMIT, KERNEL_RELEASE,
# WITH_FIXTURES (1 also builds the fake game used by the VM check, outside the archive).
set -euo pipefail

src=/src out=/out build=/build/cmake btf=/sys/kernel/btf/vmlinux
stage="$out/stage"

# FetchContent gets the sources unpacked in the image: they must be what CMakeLists.txt asks for.
check_pinned_sources() {
    local name version hash
    while read -r name version hash; do
        [[ "$name" == bpftool+libbpf ]] && continue
        grep -q "SHA256=$hash" "$src/CMakeLists.txt" || {
            echo "CMakeLists.txt no longer uses $name $version ($hash): update the Containerfile" >&2
            exit 1
        }
    done </opt/sources/versions.txt
}

# Section garbage collection drops the unused parts of the static libraries: one of them,
# std::random_device, would ask for a newer glibc than the rest.
compile() {
    cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc -Wl,--gc-sections" \
        -DSTUTTO_VMLINUX_BTF="$btf" \
        -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
        -DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=/opt/sources/json \
        -DFETCHCONTENT_SOURCE_DIR_CLI11=/opt/sources/cli11
    ninja -C "$build" -j "$JOBS" stuttometer stuttometer-vkprobe
}

copy_licenses() { # directory
    local package
    mkdir -p "$1"
    for package in libdrm-dev libelf-dev zlib1g-dev; do
        cp -L "/usr/share/doc/$package/copyright" "$1/${package%-dev}.txt"
    done
    cp -L /usr/share/doc/libstdc++-12-dev/copyright "$1/libstdc++-libgcc.txt"
    cp /opt/sources/bpftool/libbpf/LICENSE "$1/libbpf.txt"
    cp /opt/sources/bpftool/libbpf/LICENSE.BSD-2-Clause /opt/sources/bpftool/libbpf/LICENSE.LGPL-2.1-only "$1/"
    cp /opt/sources/json/LICENSE.MIT "$1/nlohmann_json.txt"
    cp /opt/sources/cli11/LICENSE "$1/CLI11.txt"
    cp "$src/docs/linux-port/THIRD-PARTY-DATA.md" "$1/anticheat-data.md"
    # The texts the Debian files refer to.
    cp -L /usr/share/common-licenses/{GPL-2,GPL-3,LGPL-2.1,LGPL-3} "$1/"
}

write_build_info() { # file
    {
        echo "commit: $SOURCE_COMMIT"
        echo "kernel BTF for vmlinux.h: $KERNEL_RELEASE, sha256 $(sha256sum <"$btf" | cut -d' ' -f1)"
        echo "compiler: $(g++ --version | head -n 1)"
        echo "BPF compiler: $(clang --version | head -n 1)"
        echo "sources with SHA256 (see packaging/linux/Containerfile):"
        sed 's/^/  /' /opt/sources/versions.txt
        echo "Debian packages linked statically, from snapshot.debian.org ($(grep -oE -m1 '[0-9]{8}T[0-9]{6}Z' /etc/apt/sources.list)):"
        dpkg-query -W -f '  ${source:Package} ${source:Version}\n' libdrm-dev libelf-dev zlib1g-dev libstdc++-12-dev
        echo "Debian packages of the C library (linked dynamically, headers and start files only):"
        dpkg-query -W -f '  ${source:Package} ${source:Version}\n' libc6-dev
        cat "$out/launcher-info.txt"
    } >"$1"
}

check_pinned_sources
compile
mkdir -p "$stage"
install -m 755 "$build/stuttometer" "$build/stuttometer-vkprobe" "$stage/"
install -m 755 "$src/packaging/linux/install.sh" "$stage/"
install -m 644 "$src/LICENSE" "$stage/LICENSE"
[[ -f "$src/README.md" ]] && install -m 644 "$src/README.md" "$stage/README.md"
copy_licenses "$stage/licenses"
write_build_info "$stage/BUILD-INFO.txt"

checksums() { (cd "$stage" && find . -type f ! -name SHA256SUMS -printf '%P\0' | sort -z | xargs -0 sha256sum >SHA256SUMS); }
checksums # inside the archive: install.sh reads them
name="stuttometer-$("$src/packaging/linux/version.sh")-x86_64"
tar --sort=name --mtime="@$SOURCE_DATE_EPOCH" --owner=0 --group=0 --numeric-owner --mode='u=rwX,go=rX' \
    --transform "s,^\.,$name," -C "$stage" -cf - . | gzip -9n >"$out/$name.tar.gz"
mv "$out/$name.tar.gz" "$stage/"
checksums # with the archive

if [[ "$WITH_FIXTURES" == 1 ]]; then
    make -s -C "$src/tests/linux/fixtures/fake_game" -j "$JOBS" OUT="$out/fixtures"
fi
