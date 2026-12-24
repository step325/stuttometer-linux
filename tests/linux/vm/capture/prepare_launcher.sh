# shellcheck shell=bash
# The real launcher window with Qt, a stand-in for pkexec, and a library with the name of an anti-cheat.
: "${payload:?}" "${build:?}" "${here:?}"
VM_MEM="${VM_MEM:-2560}"
VM_LIMIT="${VM_LIMIT:-240}"
cp -L -- /usr/bin/od "$payload/bin/"
cp -- "$build/e2e_launcher" "$build/stuttometer-launcher" "$payload/bin/"
cc -O2 -Wall -Wextra -Werror "$here/../launcher/pkexec.c" -o "$payload/pkexec"
mkdir -p "$payload/runtime/v2" "$payload/qt/platforms" "$payload/qt/lib" "$payload/fonts"
echo 'int nothing;' | cc -shared -fPIC -x c - -o "$payload/runtime/v2/easyanticheat_x64.so"
plugins="$(sed -n 's/^STT_QT_PLUGINS:PATH=//p' "$build/CMakeCache.txt")"
cp -L -- "$plugins/platforms/libqoffscreen.so" "$payload/qt/platforms/"
# Qt needs the real library where the fake game has one of the same name.
while read -r library _ path _; do
    [[ -e "$payload/game/$library" ]] && cp -L -- "$path" "$payload/qt/lib/$library"
done < <(ldd "$build/e2e_launcher")
font="$(fc-match -f '%{file}' sans-serif 2>/dev/null)" && [[ -f "$font" ]] && cp -L -- "$font" "$payload/fonts/"
echo '<fontconfig><dir>/payload/fonts</dir><cachedir>/tmp/fonts</cachedir></fontconfig>' >"$payload/fonts/fonts.conf"
