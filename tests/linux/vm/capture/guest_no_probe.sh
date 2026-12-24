# shellcheck shell=bash
# Frames from a MangoHud log, causes from the kernel, and a game whose code is never changed.
capture_ready="No probe is placed"
code_after_s=2.4 # the capture has found the log by then
mv /payload/bin/stuttometer-vkprobe /payload/bin/unused
cat >/payload/bin/stuttometer-vkprobe <<'EOF'
#!/usr/bin/bash
echo "started" >>/tmp/player/helper_ran
EOF
chmod 755 /payload/bin/stuttometer-vkprobe

scenario() { # name [stall value]
    local name="$1" injected=()
    (($# == 3)) && injected=(--stall "$2@3000:$3" --stall "$2@5400:$3")
    mkdir -p "/tmp/player/$name" && chmod 777 "/tmp/player/$name"
    capture_game "$VM_OUT/$name" --tier full --frame-source mangohud -- --threads --fps 60 --present-us 2000 \
        --present-via procaddr --duration-s 7.5 --mangohud-log "/tmp/player/$name" "${injected[@]}"
}

scenario clean
scenario sleep stall-sleep 100
scenario cpu stall-cpu 100:threads=4:cpu=1
scenario disk_quick stall-disk 160
scenario major_fault stall-pagefault 16:major=1
scenario alloc stall-alloc 384
scenario graphics_pipeline stall-pipeline 60
[[ ! -e /tmp/player/helper_ran ]] || touch "$VM_OUT/helper_ran"

# A game that writes no log: the message says what to do. The limit is 30 s.
capture_ready="writes no MangoHud log"
capture_game "$VM_OUT/no_log" --frame-source mangohud -- --threads --fps 60 --duration-s 1
