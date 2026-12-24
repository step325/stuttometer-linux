# shellcheck shell=bash
# Builds the initramfs of the test VM without root. Sourced by run_in_vm.sh.

GUEST_TOOLS=(bash cat ls mkdir mkfifo cp mv rm rmdir ln chmod touch sleep uname id env tar
    head tail wc sort uniq cut tr tee seq paste stat readlink basename dirname date
    nproc taskset chrt nice ionice timeout dd sync find grep sed gawk mount umount dmesg jq
    true false echo printf test kill)

# Root of another distribution to take tools and libraries from. Empty: the host.
BASE_ROOT=""
BASE_LOADER=/lib64/ld-linux-x86-64.so.2

use_rootfs() { # directory
    BASE_ROOT="$(cd -- "$1" && pwd -P)" && [[ "$BASE_ROOT" != / ]] || return 1
    base_file "$BASE_LOADER" >/dev/null && base_file /usr/bin/bash >/dev/null
}

# Prints where a file of the root filesystem really is. Absolute symlinks (as in
# /etc/alternatives) are relative to that root, and none may lead out of it.
base_file() { # path
    local path="$1" target i
    [[ -n "$BASE_ROOT" ]] || { echo "$path"; return; }
    for ((i = 0; i < 16; i++)); do
        [[ -L "$BASE_ROOT$path" ]] || break
        target="$(readlink -- "$BASE_ROOT$path")"
        [[ "$target" == /* ]] && path="$target" || path="${path%/*}/$target"
    done
    path="$(realpath -e -- "$BASE_ROOT$path" 2>/dev/null)" && [[ "$path" == "$BASE_ROOT"/* ]] && echo "$path"
}

# What "ldd" says, or its equivalent with the loader and the libraries of the root filesystem.
# That loader runs here, on the host, as you: give --rootfs-from only a root filesystem you would
# also run as a container, such as an official image pinned by digest.
list_libs() { # elf
    local dirs="$BASE_ROOT/usr/lib/x86_64-linux-gnu:$BASE_ROOT/usr/lib64:$BASE_ROOT/usr/lib"
    if [[ -z "$BASE_ROOT" ]]; then
        ldd "$1" 2>/dev/null
        return
    fi
    LD_LIBRARY_PATH="" "$(base_file "$BASE_LOADER")" --inhibit-cache \
        --library-path "${LD_LIBRARY_PATH:+$LD_LIBRARY_PATH:}$dirs" --list "$1" 2>/dev/null
}

find_tool() { # name; the path it has in the guest's base
    local dir
    if [[ -z "$BASE_ROOT" ]]; then
        # System directory only: the caller's PATH may hold wrappers that cannot run in the guest.
        PATH=/usr/bin type -P "$1"
        return
    fi
    for dir in /usr/bin /usr/sbin /bin /sbin; do
        base_file "$dir/$1" >/dev/null && echo "$dir/$1" && return
    done
    return 1
}

# Copies a file (following symlinks) to the same path inside the image.
copy_host_file() { # root path
    local root="$1" path="$2"
    # The path comes from the output of a loader: one that climbs would be written outside the image.
    if [[ "$path" != /* || "/$path/" == *"/../"* ]]; then
        echo "run_in_vm: refusing the library path $path" >&2
        return 1
    fi
    case "$path" in
        /lib/* | /lib64/* | /bin/* | /sbin/*) path="/usr$path" ;;
    esac
    [[ -e "$root$path" ]] && return 0
    mkdir -p -- "$root${path%/*}"
    cp -L -- "$(base_file "$2")" "$root$path"
}

# Copies every shared library an ELF file needs, except those found under skip_prefix.
copy_libs_of() { # root elf skip_prefix
    local root="$1" elf="$2" skip="$3" report lib
    report="$(list_libs "$elf")" || return 0
    if grep -q 'not found' <<<"$report"; then
        echo "run_in_vm: unresolved libraries for $elf:" >&2
        grep 'not found' <<<"$report" >&2
        return 1
    fi
    while IFS= read -r lib; do
        [[ -n "$skip" && "$lib" == "$skip"/* ]] && continue
        copy_host_file "$root" "${lib#"$BASE_ROOT"}" || return 1
    done < <(awk '{ for (i = 1; i <= NF; i++) if ($i ~ /^\//) { print $i; break } }' <<<"$report")
}

add_guest_tools() { # root
    local root="$1" tool path
    mkdir -p -- "$root"/{usr/bin,usr/lib,usr/lib64,etc,root}
    ln -s usr/bin "$root/bin"
    ln -s usr/bin "$root/sbin"
    ln -s usr/lib "$root/lib"
    ln -s usr/lib64 "$root/lib64"
    ln -s bash "$root/usr/bin/sh"
    for tool in "${GUEST_TOOLS[@]}"; do
        path="$(find_tool "$tool")" || continue
        path="$(base_file "$path")"
        cp -L -- "$path" "$root/usr/bin/$tool"
        copy_libs_of "$root" "$path" ""
    done
    if [[ -z "$BASE_ROOT" ]]; then
        # Arch, then Debian and Ubuntu.
        for path in /usr/lib /usr/lib/x86_64-linux-gnu; do
            [[ ! -e "$path/libgcc_s.so.1" ]] || copy_host_file "$root" "$path/libgcc_s.so.1"
        done
    else
        copy_host_file "$root" "$BASE_LOADER"
    fi
    # Small distributions have mawk only.
    if [[ -e "$root/usr/bin/gawk" ]] || ! path="$(find_tool awk)"; then
        ln -s gawk "$root/usr/bin/awk"
    else
        cp -L -- "$(base_file "$path")" "$root/usr/bin/awk"
        copy_libs_of "$root" "$(base_file "$path")" ""
    fi
    echo 'root:x:0:0:root:/root:/bin/bash' >"$root/etc/passwd"
    echo 'root:x:0:' >"$root/etc/group"
}

# Puts the payload in the image and resolves the libraries of its binaries.
add_payload() { # root payload_dir
    local root="$1" payload="$2" file dir search="" guest_search=""
    mkdir -p -- "$root/payload_image" "$root/vm"
    cp -a -- "$payload/." "$root/payload_image/"
    while IFS= read -r -d '' file; do
        dir="${file%/*}"
        [[ ":$search:" == *":$dir:"* ]] && continue
        search+="${search:+:}$dir"
        guest_search+="${guest_search:+:}/payload${dir#"$payload"}"
    done < <(find "$payload" \( -type f -o -type l \) -name '*.so*' -print0)
    while IFS= read -r -d '' file; do
        [[ "$(head -c 4 -- "$file" | tr -d '\0')" == $'\x7fELF' ]] || continue
        LD_LIBRARY_PATH="$search" copy_libs_of "$root" "$file" "$payload" || return 1
    done < <(find "$payload" -type f -print0)
    printf '%s' "$guest_search" >"$root/vm/ld_library_path"
}

pack_initramfs() { # root output
    (cd -- "$1" && find . -print0 | cpio --null --quiet -o -H newc -R 0:0) >"$2"
}
