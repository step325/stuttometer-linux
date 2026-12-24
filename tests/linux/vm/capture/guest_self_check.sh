# shellcheck shell=bash
# What the program says and does with and without root. Each run leaves NAME.log and NAME.rc.
attempt() { # name command...
    local name="$1" rc=0
    shift
    "$@" >"$VM_OUT/$name.log" 2>&1 || rc=$?
    echo "$rc" >"$VM_OUT/$name.rc"
}

plain() { # command...: as the user, without root
    /payload/bin/setpriv --reuid "$PLAYER" --regid "$PLAYER" --clear-groups "$@"
}

attempt ready "$STT" --run-as player --self-check
attempt invoking_user env SUDO_UID="$PLAYER" "$STT" --self-check
attempt no_user "$STT" --self-check
attempt invoked_by_root env SUDO_UID=0 "$STT" --self-check
attempt unknown_user "$STT" --run-as nobody_here --self-check
attempt plain_check plain "$STT" --self-check
attempt plain_capture plain "$STT" --output-dir /tmp/player/never -t game
attempt version "$STT" --run-as player --version
attempt root_version "$STT" --version
attempt root_help "$STT" --help
cp /etc/passwd /tmp/root_only.json && chmod 600 /tmp/root_only.json
attempt root_config "$STT" --dump-effective-config --config /tmp/root_only.json

# setuid root: the kernel starts it with effective uid 0 and real uid 1000.
cp "$STT" /payload/bin/setuid_copy
chmod 4755 /payload/bin/setuid_copy
attempt setuid plain /payload/bin/setuid_copy --self-check

# A process of another user must be refused, and nothing recorded about it.
sleep 30 &
foreign=$!
"$STT" --run-as player --target-pid "$foreign" --dump-events "$VM_OUT/foreign.ndjson" --output-dir /tmp/player/reports \
    >"$VM_OUT/foreign.log" 2>&1 17</etc/passwd &
capture=$!
wait_for "belongs to another user" "$VM_OUT/foreign.log"
# The program is still closing descriptors: one that is gone before it is read makes ls fail, and is not a finding.
ls -l "/proc/$capture/fd" >"$VM_OUT/descriptors.txt" 2>/dev/null || true
grep -c /etc/passwd "$VM_OUT/descriptors.txt" >"$VM_OUT/inherited.txt" || true
stat -c %a /tmp/player/reports >"$VM_OUT/dir_mode.txt"
kill -TERM "$capture"
attempt terminated wait "$capture"
kill "$foreign"
# Ten seconds without a frame: a program with no graphics library, and a paused game.
(as_player sleep 60) &
quiet=$!
(as_player /payload/game/fake_game --wait-stop --present-via procaddr --out "$VM_OUT/paused_truth.json") &
paused=$!
sleep 1
"$STT" --run-as player --target-pid "$quiet" --output-dir "$VM_OUT" >"$VM_OUT/quiet.log" 2>&1 &
quiet_capture=$!
"$STT" --run-as player --target-pid "$paused" --output-dir "$VM_OUT" >"$VM_OUT/paused.log" 2>&1 &
paused_capture=$!
wait_for "No frames seen" "$VM_OUT/quiet.log"
wait_for "No frames seen" "$VM_OUT/paused.log"
kill -INT "$quiet_capture" "$paused_capture"
attempt quiet_stop wait "$quiet_capture"
attempt paused_stop wait "$paused_capture"
kill -KILL "$quiet" "$paused"

[[ -e /tmp/player/never ]] && touch "$VM_OUT/created_too_early"
stat -c '%u %g %a' "$VM_OUT/foreign.ndjson" >"$VM_OUT/owner.txt"
