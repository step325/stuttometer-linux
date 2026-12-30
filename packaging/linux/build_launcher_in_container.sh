#!/usr/bin/env bash
# Runs inside the launcher's build container, without network: compiles the launcher from /src (read
# only), leaves it with its menu entry in /out/stage, and what it was built with in /out/launcher-info.txt.
# build_in_container.sh runs afterwards and makes the archive. Environment: JOBS.
set -euo pipefail

src=/src out=/out build=/build/cmake

# --as-needed: Qt also names libraries that only programs with their own OpenGL code need.
cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DSTUTTO_LAUNCHER_ONLY=ON \
    -DCMAKE_EXE_LINKER_FLAGS="-Wl,--as-needed" \
    -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
    -DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=/opt/sources/json \
    -DFETCHCONTENT_SOURCE_DIR_CLI11=/opt/sources/cli11
ninja -C "$build" -j "$JOBS" stuttometer-launcher

mkdir -p "$out/stage"
install -m 755 "$build/stuttometer-launcher" "$out/stage/"
install -m 644 "$src/packaging/linux/stuttometer-launcher.desktop" "$src/packaging/linux/stuttometer.svg" "$out/stage/"
{
    echo "launcher compiler: $(g++ --version | head -n 1)"
    echo "Debian packages the launcher was built with, all linked dynamically and not in this archive:"
    dpkg-query -W -f '  ${source:Package} ${source:Version}\n' qt6-base-dev libstdc++-14-dev libc6-dev
} >"$out/launcher-info.txt"
