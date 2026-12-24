#!/usr/bin/env bash
# Builds the generic x86-64 release of Stuttometer for Linux in rootless podman containers.
# The result is in dist/linux-x86_64: the programs, the licenses, an archive, SHA256SUMS.
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd -- "$here/../.." && pwd)"

usage() {
    echo "usage: build_release.sh [--out DIR] [--jobs N] [--fixtures DIR]" >&2
    echo "  --out DIR       result, replaced if it exists (default: dist/linux-x86_64)" >&2
    echo "  --fixtures DIR  also build the fake game for check_in_vm.sh" >&2
    exit 2
}

fail() {
    echo "build_release: $*" >&2
    exit 1
}

out="$repo/dist/linux-x86_64" jobs="$(nproc)" fixtures=""
while (($#)); do
    (($# >= 2)) || usage
    case "$1" in
        --out) out="$2" ;;
        --jobs) jobs="$2" ;;
        --fixtures) fixtures="$2" ;;
        *) usage ;;
    esac
    shift 2
done
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || usage
out="$(realpath -m -- "$out")"
[[ -z "$fixtures" ]] || fixtures="$(realpath -m -- "$fixtures")"
[[ ! -e "$out" || -f "$out/SHA256SUMS" ]] || fail "$out exists and is not a previous release"
[[ -z "$fixtures" || ! -e "$fixtures" ]] || fail "$fixtures already exists"
[[ -r /sys/kernel/btf/vmlinux ]] || fail "this kernel has no BTF (/sys/kernel/btf/vmlinux)"
[[ "$(podman info --format '{{.Host.Security.Rootless}}')" == true ]] || fail "run podman without root"

mkdir -p -- "$(dirname -- "$out")"
work="$(mktemp -d -- "$(dirname -- "$out")/.build.XXXXXX")"
trap 'rm -rf -- "${work:?}"' EXIT
trap 'exit 130' INT TERM HUP
mkdir -m 755 "$work/src" "$work/out"

# A snapshot: the container sees only these files, and later edits do not reach the build.
cd -- "$repo"
git ls-files -z --cached --others --exclude-standard -- CMakeLists.txt LICENSE cmake include src bpf tests \
    README.md docs/linux-port/THIRD-PARTY-DATA.md packaging/linux \
    | while IFS= read -r -d '' file; do [[ ! -e "$file" ]] || printf '%s\0' "$file"; done >"$work/files"
tar --null -T "$work/files" -cf - | tar -xf - -C "$work/src"
commit="$(git rev-parse HEAD)"
[[ -z "$(git status --porcelain)" ]] || commit+=" with uncommitted changes"
epoch="$(git log -1 --format=%ct)"

# Only this step has network: it downloads the pinned packages and sources.
recipe="$(cat "$here/Containerfile" "$here/static_deps.sh" | sha256sum | cut -c1-16)"
image_for() { # programs or launcher; both are stages of the Containerfile
    local image="localhost/stuttometer-$1-build:$recipe"
    podman image exists "$image" \
        || podman build --format docker --target "$1" --tag "$image" --file "$here/Containerfile" "$here" >&2 || return 1
    echo "$image"
}
programs_image="$(image_for programs)"
launcher_image="$(image_for launcher)"

confined=(podman run --rm --network=none --cap-drop=all --security-opt=no-new-privileges --read-only)
compile_in() { # image script
    "${confined[@]}" --pids-limit=2048 --tmpfs /build:rw,exec,mode=0755 --tmpfs /tmp:rw,mode=1777 \
        --volume "$work/src:/src:ro,Z" --volume "$work/out:/out:rw,Z" \
        --env JOBS="$jobs" --env SOURCE_DATE_EPOCH="$epoch" --env SOURCE_COMMIT="$commit" \
        --env KERNEL_RELEASE="$(uname -r)" --env WITH_FIXTURES="${fixtures:+1}" \
        "$1" "/src/packaging/linux/$2"
}
# The launcher first: the second script makes the archive.
compile_in "$launcher_image" build_launcher_in_container.sh
compile_in "$programs_image" build_in_container.sh
"${confined[@]}" --volume "$work/src:/src:ro,z" --volume "$work/out:/out:ro,z" \
    "$programs_image" /src/packaging/linux/check_release.sh /out/stage
# With the oldest Qt it is meant for, and not as root, which it refuses.
"${confined[@]}" --user 1000:1000 --volume "$work/out:/out:ro,z" \
    "$launcher_image" /out/stage/stuttometer-launcher --version

rm -rf -- "${out:?}"
mv -- "$work/out/stage" "$out"
[[ -z "$fixtures" ]] || mv -- "$work/out/fixtures" "$fixtures"
echo "release: $out"
