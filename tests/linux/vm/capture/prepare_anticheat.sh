# shellcheck shell=bash
# A library with the name of an anti-cheat, outside the folder of the game, and a second game beside one.
: "${payload:?}"
cp -L -- /usr/bin/od "$payload/bin/"
mkdir -p "$payload/runtime/v2" "$payload/protected/BattlEye"
echo 'int nothing;' | cc -shared -fPIC -x c - -o "$payload/runtime/v2/easyanticheat_x64.so"
cp -a -- "$payload/game/." "$payload/protected/"
touch "$payload/protected/BattlEye/BEClient_x64.so"
