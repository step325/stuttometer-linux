#!/usr/bin/env bash
# Tests for run_in_vm.sh: exit codes, output channels, failure paths, parallel VMs.
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
run="$here/run_in_vm.sh"
work="$(mktemp -d)"
trap 'rm -rf -- "${work:?}"' EXIT
mkdir "$work/payload" "$work/out" "$work/a" "$work/b"
echo hello >"$work/payload/data.txt"
failures=0

check() { # name expected actual
    if [[ "$2" == "$3" ]]; then
        echo "ok   $1"
    else
        echo "FAIL $1: expected '$2', got '$3'"
        failures=$((failures + 1))
    fi
}

rc=0
out="$("$run" --payload "$work/payload" -- /bin/sh -c 'id -u; uname -r; exit 7')" || rc=$?
check "exit code" 7 "$rc"
check "stdout" "$(printf '0\n%s' "$(uname -r)")" "$out"

rc=0
"$run" --payload "$work/payload" --out "$work/out" -- /bin/sh -c '
    set -e
    cat data.txt >"$VM_OUT/copy.txt"
    echo to-stderr >&2
    for m in /proc /sys /dev /tmp /sys/kernel/tracing /sys/kernel/debug /sys/fs/bpf /payload /scratch; do
        grep -q " $m " /proc/mounts || { echo "missing $m"; exit 1; }
    done
    touch /tmp/w /scratch/w' >"$work/stdout" 2>"$work/stderr" || rc=$?
check "mounts" 0 "$rc"
check "stderr separated" "to-stderr" "$(cat "$work/stderr")"
check "stdout empty" "" "$(cat "$work/stdout")"
check "out directory" hello "$(cat "$work/out/copy.txt" 2>/dev/null || true)"

rc=0
"$run" --payload "$work/payload" --timeout 8 -- /bin/sh -c 'sleep 100' >/dev/null 2>&1 || rc=$?
check "timeout exit code" 124 "$rc"

rc=0
"$run" --payload "$work/payload" -- /bin/sh -c 'echo c >/proc/sysrq-trigger; sleep 5' \
    >/dev/null 2>"$work/panic" || rc=$?
check "panic exit code" 125 "$rc"
check "panic console shown" yes "$(grep -q 'Kernel panic' "$work/panic" && echo yes || echo no)"

"$run" --payload "$work/payload" --out "$work/a" -- \
    /bin/sh -c 'sleep 2; echo A | tee "$VM_OUT/id"' >"$work/a.log" &
pa=$!
"$run" --payload "$work/payload" --out "$work/b" -- \
    /bin/sh -c 'sleep 2; echo B | tee "$VM_OUT/id"' >"$work/b.log" &
pb=$!
rc_a=0 rc_b=0
wait "$pa" || rc_a=$?
wait "$pb" || rc_b=$?
check "parallel exit codes" "0 0" "$rc_a $rc_b"
check "parallel outputs" "A A B B" \
    "$(cat "$work/a.log" "$work/a/id" "$work/b.log" "$work/b/id" | paste -sd' ')"

rc=0
"$run" --payload "$work/payload" -- /bin/true || rc=$?
check "plain coreutils" 0 "$rc"

# --mem, --cpus and --cpu as seen from inside (MemTotal is below --mem: kernel reservations).
rc=0
seen="$("$run" --payload "$work/payload" --mem 768 --cpus 2 --cpu host,model-id=test-cpu -- \
    /bin/sh -c 'nproc; grep MemTotal /proc/meminfo; grep -m1 "model name" /proc/cpuinfo')" || rc=$?
check "--cpus" 2 "$(head -n 1 <<<"$seen")"
kb="$(awk '/MemTotal/ { print $2 }' <<<"$seen")"
check "--mem" yes "$( ((rc == 0 && kb > 600000 && kb <= 786432)) && echo yes || echo "no: $kb kB")"
check "--cpu" test-cpu "$(sed -n 's/^model name.*: //p' <<<"$seen")"
rc=0
"$run" --payload "$work/payload" --cpu "host -s" -- /bin/true 2>/dev/null || rc=$?
check "--cpu refuses a second argument" 2 "$rc"

# --rootfs-from: a copy of the guest's own files, with a marked tool behind an absolute symlink
# (resolved inside that root) and one that leads out of it (left out).
(
    # shellcheck source=lib/build_initramfs.sh
    source "$here/lib/build_initramfs.sh"
    add_guest_tools "$work/base"
)
mkdir "$work/base/etc/alternatives"
printf '#!/bin/sh\necho "from the other root"\n' >"$work/base/etc/alternatives/jq"
chmod 755 "$work/base/etc/alternatives/jq"
ln -sf /etc/alternatives/jq "$work/base/usr/bin/jq"
ln -sf "../../../payload/data.txt" "$work/base/usr/bin/seq"
rc=0
seen="$("$run" --payload "$work/payload" --rootfs-from "$work/base" -- /bin/sh -c \
    'jq; [ -e /usr/bin/seq ] && echo escaped; ls data.txt')" || rc=$?
check "--rootfs-from" "$(printf '0\nfrom the other root\ndata.txt')" "$(printf '%s\n%s' "$rc" "$seen")"

# SIGINT must not leave qemu running: sent to the script alone, then, as Ctrl-C does,
# to its whole process group. Job control gives the job default SIGINT handling.
set -m
for target in script group; do
    "$run" --payload "$work/payload" -- /bin/sh -c 'sleep 40' >/dev/null 2>&1 &
    script=$!
    qemu=""
    for ((i = 0; i < 200 && ${#qemu} == 0; i++)); do
        sleep 0.1
        qemu="$(pgrep -P "$script" qemu || true)"
    done
    sleep 1
    [[ "$target" == script ]] && kill -INT "$script" || kill -INT -- "-$script"
    rc=0
    wait "$script" || rc=$?
    sleep 0.5
    check "SIGINT to $target: exit code" 130 "$rc"
    check "SIGINT to $target: qemu gone" "started gone" \
        "${qemu:+started} $([[ -n "$qemu" ]] && kill -0 "$qemu" 2>/dev/null && echo alive || echo gone)"
done
set +m

# A library path that climbs out of the image is refused: it would be written on the host.
escape="$( (
    # shellcheck source=lib/build_initramfs.sh
    source "$here/lib/build_initramfs.sh"
    mkdir -p "$work/image/usr/lib"
    copy_host_file "$work/image" /usr/lib/../../../etc/passwd 2>/dev/null && echo copied || echo refused
) )"
check "path out of the image" "refused not-written" \
    "$escape $([[ -e "$work/etc/passwd" ]] && echo written || echo not-written)"

echo "failures: $failures"
((failures == 0))
