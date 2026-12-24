#!/usr/bin/env bash
# Checks the files of the Linux version: shell scripts with shellcheck, and no em dash (AGENTS.md).
set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../.."
failures=0

# Kinds of finding that the scripts already had when this check was added, all read and harmless.
# They are listed without failing; every other kind fails.
known=SC1007,SC2015,SC2016,SC2034,SC2094,SC2097,SC2098,SC2154,SC2155,SC2329,SC2336
mapfile -d '' scripts < <(git ls-files -z -- '*.sh')
echo "shellcheck: ${#scripts[@]} scripts"
shellcheck -x -P SCRIPTDIR --exclude="$known" "${scripts[@]}" || failures=$((failures + 1))
echo "::group::Known findings, not failures"
shellcheck -x -P SCRIPTDIR --include="$known" -f gcc "${scripts[@]}" || true
echo "::endgroup::"

# The files of the original are checked by its own workflow.
linux_files=('.github/workflows/linux*' bpf 'cmake/StuttometerLinux*' docs/linux-port include/stuttometer/linux
    packaging/linux src/linux tests/linux README.md 'CHANGELOG.linux.md')
em_dash=$'\xe2\x80\x94'
if git grep -nIF -e "$em_dash" -e '\u''2014' -- "${linux_files[@]}"; then
    echo "::error::em dash found: use a hyphen, colon, semicolon, comma or parentheses"
    failures=$((failures + 1))
else
    echo "em dashes: none"
fi
((failures == 0))
