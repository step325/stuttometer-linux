#!/usr/bin/env bash
# Prints the entry of one version in CHANGELOG.linux.md, without its title.
# usage: release_notes.sh VERSION    (exit code 1 when there is no entry, or an empty one)
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
(($# == 1)) || { echo "usage: release_notes.sh VERSION" >&2; exit 2; }
notes="$(awk -v title="## $1" '
    /^## / { inside = ($0 == title); next }
    inside' "$here/../../CHANGELOG.linux.md" | sed '/./,$!d')"
[[ -n "$notes" ]] || { echo "CHANGELOG.linux.md has no entry \"## $1\", or an empty one" >&2; exit 1; }
printf '%s\n' "$notes"
