# shellcheck shell=bash
# A user with three Steam games opens the launcher. Everything after that is done by the window.
install_games() {
    local steam=/tmp/player/.local/share/Steam/steamapps id name
    while read -r id name; do
        mkdir -p "$steam/common/$name"
        cp -- /payload/game/* "$steam/common/$name/"
        # The driver is one file for all of them, as on a real system: probes belong to a file.
        ln -sf /payload/game/libfake_icd.so "$steam/common/$name/libfake_icd.so"
        printf '"AppState"\n{\n\t"appid"\t"%s"\n\t"name"\t"%s"\n\t"StateFlags"\t"4"\n\t"installdir"\t"%s"\n}\n' \
            "$id" "$name" "$name" >"$steam/appmanifest_$id.acf"
    done <<<$'999001 Open Game\n999002 Guarded Game\n999003 Late Game'
    mkdir "$steam/common/Guarded Game/BattlEye"
    touch "$steam/common/Guarded Game/BattlEye/BEClient_x64.so"
}
(as_player /usr/bin/bash -euc "$(declare -f install_games); install_games")
chmod 755 /payload /payload/bin

cp /payload/pkexec /usr/bin/pkexec
chmod 4755 /usr/bin/pkexec

user_env=(HOME=/tmp/player USER=player QT_QPA_PLATFORM=offscreen QT_PLUGIN_PATH=/payload/qt LD_LIBRARY_PATH=/payload/qt/lib
    FONTCONFIG_FILE=/payload/fonts/fonts.conf XDG_RUNTIME_DIR=/tmp/player LC_ALL=C.UTF-8 VM_OUT="$VM_OUT")

rc=0
as_player_env() { as_player env "${user_env[@]}" "$@"; }
(as_player_env /payload/bin/e2e_launcher -maxwarnings 0 -v1 -o "$VM_OUT/results.txt,txt" -o -,txt) || rc=$?
echo "$rc" >"$VM_OUT/results_rc.txt"

# The program itself opens its window and leaves at a request, and refuses root.
(as_player_env /payload/bin/stuttometer-launcher) >"$VM_OUT/program.log" 2>&1 &
program=$!
sleep 2
kill -0 "$program" && echo yes >"$VM_OUT/program_alive.txt"
kill -TERM "$program"
rc=0
wait "$program" || rc=$?
echo "$rc" >"$VM_OUT/program_rc.txt"
rc=0
env "${user_env[@]}" /payload/bin/stuttometer-launcher >"$VM_OUT/root.log" 2>&1 || rc=$?
echo "$rc" >"$VM_OUT/root_rc.txt"
cp -r /tmp/player/stuttometer-reports "$VM_OUT/reports" 2>/dev/null || true
