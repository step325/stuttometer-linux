#!/usr/bin/env bash
# Installs the programs of this archive for the current user, in ~/.local, without root.
# usage: ./install.sh [--uninstall]
# It changes neither PATH nor any settings, and never replaces or removes a file that it did not
# install itself. What it installed is recorded in ~/.local/share/stuttometer/installed.
# The graphical launcher uses the Qt of the system: where it does not start, it is left out.
set -euo pipefail
umask 022 # the launcher refuses a program in a folder that others can change

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"

fail() {
    echo "install: $*" >&2
    exit 1
}

uninstall=0
case "$#:${1:-}" in
    0:) ;;
    1:--uninstall) uninstall=1 ;;
    *) echo "usage: install.sh [--uninstall]" >&2 && exit 2 ;;
esac
[[ "$(id -u)" != 0 ]] || fail "do not run this as root: it installs for one user, in the home folder"
[[ "${HOME:-}" == /* && -d "$HOME" ]] || fail "HOME is not a folder"

prefix="$HOME/.local"
record="$prefix/share/stuttometer/installed"

# Name in the archive, folder under ~/.local, mode. Files marked optional may be missing from the
# archive, and are left out where the launcher does not start.
files=(
    "stuttometer bin 755 required"
    "stuttometer-vkprobe bin 755 required"
    "stuttometer-launcher bin 755 optional"
    "stuttometer-launcher.desktop share/applications 644 optional"
    "stuttometer.svg share/icons/hicolor/scalable/apps 644 optional"
)

hash_of() { sha256sum <"$1" | cut -d' ' -f1; }

# A file is ours when it is still as we installed it.
is_ours() { # path under the prefix
    [[ -f "$prefix/$1" && ! -L "$prefix/$1" && -f "$record" ]] \
        && grep -qxF -- "$(hash_of "$prefix/$1")  $1" "$record"
}

# Prints why the launcher does not start on this system: a library that is missing or too old, in the
# words of the dynamic loader. Asked for its version it opens no window. The menu will start it without
# the library settings of this terminal, and so does this.
launcher_problem() {
    local said rc=0
    said="$(env -u LD_LIBRARY_PATH -u LD_PRELOAD timeout 20 "$here/stuttometer-launcher" --version 2>&1)" || rc=$?
    ((rc != 0)) || return 0
    said="${said%%$'\n'*}"
    echo "${said:-exit code $rc}" | sed "s,^.*/stuttometer-launcher: ,,; s, (required by .*,,"
}

# The session that starts the menu entry may not have ~/.local/bin in its PATH: the installed entry
# names the whole path, with the escapes that the Desktop Entry Specification asks for.
write_menu_entry() { # program
    local path="${1//\\/\\\\\\\\}" line sign
    for sign in '"' '`' '$'; do path="${path//"$sign"/\\\\"$sign"}"; done
    while IFS= read -r line; do
        [[ "$line" != Exec=* ]] || line="Exec=\"${path//%/%%}\""
        printf '%s\n' "$line"
    done <"$here/stuttometer-launcher.desktop"
}

if ((uninstall)); then
    [[ -f "$record" ]] || fail "not installed: there is no $record"
    while read -r _ path; do
        if is_ours "$path"; then
            rm -f -- "$prefix/$path"
            echo "removed $prefix/$path"
        elif [[ -e "$prefix/$path" || -L "$prefix/$path" ]]; then
            echo "kept $prefix/$path: it is not the file that was installed"
        fi
    done <"$record"
    rm -f -- "$record"
    rmdir -- "${record%/*}" 2>/dev/null || true
    exit 0
fi

# Everything is checked before the first file is written.
[[ -f "$here/SHA256SUMS" ]] || fail "SHA256SUMS is missing: unpack the whole archive"
(cd -- "$here" && sha256sum --quiet --strict -c SHA256SUMS) >&2 || fail "the archive is damaged, nothing was installed"
staged="$(mktemp -d)" new="" half=""
trap 'rm -rf -- "${staged:?}"; [[ -z "$new" ]] || rm -f -- "$new"; [[ -z "$half" ]] || rm -f -- "$half"' EXIT
problem="" # of the launcher, which comes before its menu entry in the list
selected=()
for entry in "${files[@]}"; do
    read -r name folder _ need <<<"$entry"
    if ! grep -qE "^[0-9a-f]{64} [ *]${name//./\\.}\$" "$here/SHA256SUMS"; then
        [[ "$need" == optional && ! -e "$here/$name" ]] && continue
        fail "SHA256SUMS does not list $name, nothing was installed"
    fi
    [[ "$name" != stuttometer-launcher ]] || problem="$(launcher_problem)"
    [[ "$need" == required || -z "$problem" ]] || continue
    if [[ "$name" == *.desktop ]]; then
        write_menu_entry "$prefix/bin/stuttometer-launcher" >"$staged/$name"
    else
        cp -- "$here/$name" "$staged/$name"
    fi
    if [[ -e "$prefix/$folder/$name" || -L "$prefix/$folder/$name" ]] && ! is_ours "$folder/$name"; then
        fail "$prefix/$folder/$name exists and was not installed by this script, or was changed since:" \
            "move it away first. Nothing was installed"
    fi
    selected+=("$entry")
done

mkdir -p -- "${record%/*}"
new="$(mktemp -- "$record.XXXXXX")"
for entry in "${selected[@]}"; do
    read -r name folder _ <<<"$entry"
    echo "$(hash_of "$staged/$name")  $folder/$name"
done >"$new"
# Old and new files count as ours until the end: an interrupted run can be repeated.
[[ ! -f "$record" ]] || cat -- "$record" >>"$new"
cp -- "$new" "$record"

for entry in "${selected[@]}"; do
    read -r name folder mode _ <<<"$entry"
    target="$prefix/$folder/$name"
    verb=installed
    [[ ! -e "$target" ]] || verb=replaced
    mkdir -p -- "$prefix/$folder"
    # A new file moved into place: a program that is running keeps the old one.
    half="$target.new"
    install -m "$mode" -- "$staged/$name" "$half"
    mv -f -- "$half" "$target"
    half=""
    echo "$verb $target"
done
# The first line of each file is the new one.
awk '!seen[$2]++' "$new" >"$record"

if [[ -n "$problem" ]]; then
    kept=""
    [[ ! -e "$prefix/bin/stuttometer-launcher" ]] || kept=" The one installed before is still there."
    echo "skipped the launcher, which needs Qt 6.8 or newer and does not start here ($problem).$kept"
elif [[ -e "$here/stuttometer-launcher" ]]; then
    for folder in "$prefix/bin" "$prefix" "$HOME"; do
        [[ -z "$(find -L "$folder" -maxdepth 0 -perm /022)" ]] \
            || echo "other users can change $folder, so the launcher will refuse to start a capture: chmod go-w $folder"
    done
fi
echo "The capture needs root at the start: sudo $prefix/bin/stuttometer --self-check"
[[ ":$PATH:" == *":$prefix/bin:"* ]] || echo "$prefix/bin is not in your PATH: use the full path, or add it yourself."
