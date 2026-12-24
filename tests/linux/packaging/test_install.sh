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

# The launcher is not in the archive yet: with it, its menu entry is installed too.
echo launcher >"$archive/stuttometer-launcher"
echo entry >"$archive/stuttometer-launcher.desktop"
make_archive four
run "$archive/install.sh"
check "launcher" "0 launcher entry" \
    "$rc $(cat "$bin/stuttometer-launcher" "$HOME/.local/share/applications/stuttometer-launcher.desktop" | paste -sd' ')"
check "launcher: modes" "755 644" \
    "$(stat -c %a "$bin/stuttometer-launcher" "$HOME/.local/share/applications/stuttometer-launcher.desktop" | paste -sd' ')"
run "$archive/install.sh" --uninstall
check "uninstall" "0 ./.bashrc" "$rc $(installed)"
run "$archive/install.sh" --uninstall
check "uninstall twice" "1 yes" "$rc $(says "not installed")"
run "$archive/install.sh" --what
check "unknown option" 2 "$rc"

finish
