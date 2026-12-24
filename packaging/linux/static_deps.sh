#!/usr/bin/env bash
# Runs while the build image is made: fills /opt/static with static libraries, their
# pkg-config files and bpftool.
set -euo pipefail

prefix=/opt/static
sources=/opt/sources/bpftool
system_libs="/usr/lib/$(gcc -print-multiarch)"
hardening="-O2 -fPIE -fstack-protector-strong -fstack-clash-protection -fcf-protection=full
    -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2"

mkdir -p "$prefix/lib/pkgconfig" "$prefix/bin"

# The bootstrap build has the two commands the project needs (btf, gen) and no extra dependency.
make -s -C "$sources/src" -j4 bootstrap
install -m 755 "$sources/src/bootstrap/bpftool" "$prefix/bin/bpftool"

make -s -C "$sources/libbpf/src" -j4 BUILD_STATIC_ONLY=1 OBJDIR=/tmp/libbpf CFLAGS="${hardening//$'\n'/ }" \
    PREFIX="$prefix" LIBDIR="$prefix/lib" install install_uapi_headers
rm -rf /tmp/libbpf
# The project compiles its BPF programs without asking pkg-config where the libbpf headers are.
ln -s "$prefix/include/bpf" /usr/include/bpf

for name in elf z drm; do
    ln -s "$system_libs/lib$name.a" "$prefix/lib/lib$name.a"
done

write_pc() { # name version cflags libs
    printf '%s\n' "Name: $1" "Description: static $1" "Version: $2" "Cflags: $3" "Libs: -L$prefix/lib $4" \
        >"$prefix/lib/pkgconfig/$1.pc"
}
version_of() { dpkg-query -W -f '${source:Upstream-Version}' "$1"; }

libbpf_version="$(sed -n 's/^Version: *//p' "$prefix/lib/pkgconfig/libbpf.pc")"
write_pc libbpf "$libbpf_version" "-I$prefix/include" "-lbpf -lelf -lz"
write_pc libdrm "$(version_of libdrm-dev)" "-I/usr/include/libdrm" "-ldrm"
