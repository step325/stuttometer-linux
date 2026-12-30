#!/usr/bin/env bash
# Tests of packaging/linux/install.sh with a made-up archive and a home of its own.
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
source_dir="$(cd -- "$here/../../.." && pwd)"
# shellcheck source=shell_checks.sh
source "$here/shell_checks.sh"

archive="$work/archive"
export HOME="$work/home"
bin="$HOME/.local/bin"
mkdir -p "$archive" "$HOME"
cp -- "$source_dir/packaging/linux/install.sh" "$archive/"

make_archive() { # text
    echo "program $1" >"$archive/stuttometer"
    echo "helper $1" >"$archive/stuttometer-vkprobe"
    chmod 755 "$archive"/stuttometer*
    (cd -- "$archive" && sha256sum install.sh stuttometer* >SHA256SUMS)
}
installed() { (cd -- "$HOME" && find . -type f | sort | paste -sd' '); }

make_archive one
touch "$HOME/.bashrc"
run "$archive/install.sh"
check "install" 0 "$rc"
check "programs" "program one helper one" "$(cat "$bin/stuttometer" "$bin/stuttometer-vkprobe" | paste -sd' ')"
check "executable" "755 755" "$(stat -c %a "$bin/stuttometer" "$bin/stuttometer-vkprobe" | paste -sd' ')"
check "nothing else in the home" \
    "./.bashrc ./.local/bin/stuttometer ./.local/bin/stuttometer-vkprobe ./.local/share/stuttometer/installed" "$(installed)"
check "shell settings untouched" "" "$(cat "$HOME/.bashrc")"
check "says that the folder is not in PATH" yes "$(says "not in your PATH")"

run env PATH="$bin:$PATH" "$archive/install.sh"
check "again: exit code" 0 "$rc"
check "again: says what is replaced" yes "$(says "replaced $bin/stuttometer")"
check "folder in PATH: no remark" no "$([[ "$out" == *"not in your PATH"* ]] && echo yes || echo no)"

make_archive two
mkdir "$work/broken"
printf '#!/bin/sh\nexit 1\n' >"$work/broken/mv"
chmod 755 "$work/broken/mv"
run env PATH="$work/broken:$PATH" "$archive/install.sh"
check "stopped half way: the old program, nothing left over" "1 program one " \
    "$rc $(cat "$bin/stuttometer") $(find "$HOME" -name '*.new')"
run "$archive/install.sh"
check "new version" "0 program two" "$rc $(cat "$bin/stuttometer")"

echo mine >"$bin/stuttometer"
run "$archive/install.sh"
check "changed by the user: refused" "1 yes" "$rc $(says "$bin/stuttometer")"
check "changed by the user: kept" mine "$(cat "$bin/stuttometer")"
run "$archive/install.sh" --uninstall
check "uninstall keeps the changed file" "mine yes" "$(cat "$bin/stuttometer") $(says "kept $bin/stuttometer")"
check "uninstall removes the rest" "./.bashrc ./.local/bin/stuttometer" "$(installed)"

make_archive three
run "$archive/install.sh"
check "file of another origin: refused" "1 mine" "$rc $(cat "$bin/stuttometer")"
check "file of another origin: nothing copied" "./.bashrc ./.local/bin/stuttometer" "$(installed)"
rm "$bin/stuttometer"
ln -s /nowhere "$bin/stuttometer"
run "$archive/install.sh"
check "broken link of another origin: refused" 1 "$rc"
rm "$bin/stuttometer"

echo damaged >>"$archive/stuttometer-vkprobe"
run "$archive/install.sh"
check "damaged archive: refused" "1 ./.bashrc" "$rc $(installed)"
make_archive three
sed -i '/stuttometer$/d' "$archive/SHA256SUMS"
run "$archive/install.sh"
check "program without a checksum: refused" "1 ./.bashrc" "$rc $(installed)"
make_archive three
rm "$archive/SHA256SUMS"
run "$archive/install.sh"
check "no checksums: refused" "1 ./.bashrc" "$rc $(installed)"

# Root is recognized with "id -u": a fake one stands for it.
make_archive three
mkdir "$work/fake"
printf '#!/bin/sh\necho 0\n' >"$work/fake/id"
chmod 755 "$work/fake/id"
run env PATH="$work/fake:$PATH" "$archive/install.sh"
check "root: refused" "1 yes ./.bashrc" "$rc $(says root) $(installed)"

# The launcher uses the Qt of the system: it is installed only where it starts. A script stands for it.
menu="$HOME/.local/share/applications/stuttometer-launcher.desktop"
make_launcher() { # text command
    printf '#!/bin/sh\n# %s\n%s\n' "$1" "$2" >"$archive/stuttometer-launcher"
}
cp -- "$source_dir/packaging/linux/stuttometer-launcher.desktop" "$source_dir/packaging/linux/stuttometer.svg" "$archive/"
missing="$archive/stuttometer-launcher: error while loading shared libraries: libQt6Widgets.so.6: cannot open"
make_launcher old "echo '$missing' >&2; exit 127"
make_archive four
run "$archive/install.sh"
check "launcher that does not start: the rest is installed" \
    "0 ./.bashrc ./.local/bin/stuttometer ./.local/bin/stuttometer-vkprobe ./.local/share/stuttometer/installed" "$rc $(installed)"
check "launcher that does not start: one line says why" "1 yes" \
    "$(grep -c launcher <<<"$out") $(says "(error while loading shared libraries: libQt6Widgets.so.6: cannot open)")"

# It must start with the libraries that the menu will find, not with those of this terminal.
make_launcher new '[ "$*" = --version ] && [ -z "$LD_LIBRARY_PATH$LD_PRELOAD" ]'
make_archive four
run env LD_LIBRARY_PATH=/nowhere "$archive/install.sh"
check "launcher" "0 755 644" "$rc $(stat -c %a "$bin/stuttometer-launcher" "$menu" | paste -sd' ')"
check "launcher: the menu entry does not need PATH" "Exec=\"$bin/stuttometer-launcher\"" "$(grep ^Exec= "$menu")"
check "launcher: the rest of the entry is unchanged" "$(grep -v ^Exec= "$archive/stuttometer-launcher.desktop")" "$(grep -v ^Exec= "$menu")"
run "$archive/install.sh"
check "launcher: its icon" "$(cat "$archive/stuttometer.svg")" \
    "$(cat "$HOME/.local/share/icons/hicolor/scalable/apps/$(sed -n 's/^Icon=//p' "$menu").svg")"
check "launcher: again" "0 yes" "$rc $(says "replaced $menu")"
make_launcher old "exit 1"
make_archive four
run "$archive/install.sh"
check "launcher that no longer starts: the old one stays" "0 yes 1" \
    "$rc $(says "The one installed before is still there") $(grep -c '# new' "$bin/stuttometer-launcher")"

# The launcher refuses to start a program that others can replace, so new folders are closed to them.
run "$archive/install.sh" --uninstall
check "uninstall" "0 ./.bashrc" "$rc $(installed)"
make_launcher new "exit 0"
make_archive four
rm -r "$HOME/.local"
(umask 002 && "$archive/install.sh" >/dev/null)
check "umask 002: folders" "755 755" "$(stat -c %a "$HOME/.local" "$bin" | paste -sd' ')"
chmod g+w "$bin"
run "$archive/install.sh"
check "folder that others can change: said, not changed" "0 yes 775" "$rc $(says "chmod go-w $bin") $(stat -c %a "$bin")"

# A home with every character that has a meaning in a menu entry, read back by the parser of the desktop.
odd="$work/a b\"c\`d\$e\\f%g"
mkdir "$odd"
run env HOME="$odd" "$archive/install.sh"
check "odd home: escaped" "0 Exec=\"$work/a b\\\\\"c\\\\\`d\\\\\$e\\\\\\\\f%%g/.local/bin/stuttometer-launcher\"" \
    "$rc $(grep ^Exec= "$odd/.local/share/applications/stuttometer-launcher.desktop")"
run env HOME="$odd" "$archive/install.sh" --uninstall
check "odd home: uninstall" "0 " "$rc $(find "$odd" -type f)"

run "$archive/install.sh" --uninstall
check "uninstall" "0 ./.bashrc" "$rc $(installed)"
run "$archive/install.sh" --uninstall
check "uninstall twice" "1 yes" "$rc $(says "not installed")"
run "$archive/install.sh" --what
check "unknown option" 2 "$rc"

finish
