#!/usr/bin/env bash
# Tests of packaging/linux/release.sh, version.sh and release_notes.sh in a throwaway repository
# with its own remote: what is refused, and what a release leaves behind.
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
source_dir="$(cd -- "$here/../../.." && pwd)"
# shellcheck source=shell_checks.sh
source "$here/shell_checks.sh"

# Nothing from the settings of the user: hooks, signing keys, names.
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null
export GIT_AUTHOR_NAME=Test GIT_AUTHOR_EMAIL=test@example.invalid
export GIT_COMMITTER_NAME=Test GIT_COMMITTER_EMAIL=test@example.invalid
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE

repo="$work/repo"
release="$repo/packaging/linux/release.sh"
mkdir -p "$repo/packaging/linux" "$repo/include/stuttometer"
cp -- "$source_dir"/packaging/linux/{release,version,release_notes}.sh "$repo/packaging/linux/"
echo 0 >"$repo/packaging/linux/RELEASE_NUMBER"
echo '#define STUTTOMETER_VERSION_STRING "0.16.2"' >"$repo/include/stuttometer/version.hpp"
printf '%s\n' '# Changes' '' '## 0.16.2-linux.2' '' '- Second.' '' '## 0.16.2-linux.1' '' '- First.' '- `Code`.' \
    >"$repo/CHANGELOG.linux.md"
git init -q --bare "$work/remote.git"
git init -q -b main "$repo"
in_repo() { git -C "$repo" "$@"; }
in_repo add .
in_repo commit -q -m start
in_repo remote add origin "$work/remote.git"
in_repo push -q origin main
start="$(in_repo rev-parse HEAD)"

refused() { # name text arguments...; nothing may change
    local name="$1" text="$2" before
    before="$(in_repo rev-parse HEAD)"
    shift 2
    run "$release" "$@"
    check "$name: refused" "1 yes" "$rc $(says "$text")"
    check "$name: no commit, no tag" "$before " "$(in_repo rev-parse HEAD) $(in_repo tag)"
}

check "version" 0.16.2-linux.0 "$("$repo/packaging/linux/version.sh")"
check "notes of one version" "$(printf '%s\n' '- First.' '- `Code`.')" \
    "$("$repo/packaging/linux/release_notes.sh" 0.16.2-linux.1)"
run "$repo/packaging/linux/release_notes.sh" 0.16.2-linux
check "notes: the version must match whole" 1 "$rc"

for wrong in 0.16.2 v0.16.2-linux.1 0.16.2-linux.0 0.16.2-linux.01 0.16.2-linux.1-test '0.16.2-linux.1;x' 0.16-linux.1; do
    refused "number $wrong" "not a version" "$wrong"
done
refused "another version of the original" "0.16.2" 0.17.0-linux.1
refused "a number is left out" "0.16.2-linux.1" 0.16.2-linux.2
run "$release"
check "no version: usage" 2 "$rc"

touch "$repo/untracked"
refused "file not in git" "not clean" 0.16.2-linux.1
rm "$repo/untracked"
echo >>"$repo/CHANGELOG.linux.md"
refused "changed file" "not clean" 0.16.2-linux.1
in_repo checkout -q -- .

in_repo switch -q -c other
refused "another branch" "main" 0.16.2-linux.1
in_repo switch -q main

in_repo commit -q --allow-empty -m "not pushed"
refused "main ahead of the remote" "origin/main" 0.16.2-linux.1
in_repo reset -q --hard "$start"

# A colleague pushes: seen only by asking the remote.
git clone -q -b main "$work/remote.git" "$work/colleague"
git -C "$work/colleague" commit -q --allow-empty -m theirs
git -C "$work/colleague" push -q origin main
refused "main behind the remote" "origin/main" 0.16.2-linux.1
in_repo pull -q --ff-only origin main

sed -i '/^## 0.16.2-linux.1$/,$d' "$repo/CHANGELOG.linux.md"
in_repo commit -q -am "no notes" && in_repo push -q origin main
refused "no entry in the changelog" "CHANGELOG.linux.md" 0.16.2-linux.1
printf '%s\n' '## 0.16.2-linux.1' '' >>"$repo/CHANGELOG.linux.md"
in_repo commit -q -am "empty notes" && in_repo push -q origin main
refused "empty entry in the changelog" "CHANGELOG.linux.md" 0.16.2-linux.1
echo '- First.' >>"$repo/CHANGELOG.linux.md"
in_repo commit -q -am "notes" && in_repo push -q origin main

before="$(in_repo rev-parse HEAD)"
run "$release" --dry-run 0.16.2-linux.1
check "dry run" "0 yes" "$rc $(says "nothing was changed")"
check "dry run changes nothing" "$before  0" \
    "$(in_repo rev-parse HEAD) $(in_repo tag)$(in_repo status --porcelain) $(cat "$repo/packaging/linux/RELEASE_NUMBER")"

run "$release" 0.16.2-linux.1
check "release" 0 "$rc"
check "commit" "release: 0.16.2-linux.1" "$(in_repo log -1 --format=%s)"
check "only the number changed" packaging/linux/RELEASE_NUMBER "$(in_repo diff --name-only HEAD^ HEAD)"
check "new number" 0.16.2-linux.1 "$("$repo/packaging/linux/version.sh")"
check "annotated tag on the commit" "tag $(in_repo rev-parse HEAD)" \
    "$(in_repo cat-file -t v0.16.2-linux.1) $(in_repo rev-parse 'v0.16.2-linux.1^{commit}')"
check "clean afterwards" "" "$(in_repo status --porcelain)"
check "nothing pushed" "$before " "$(git -C "$work/remote.git" rev-parse main) $(git -C "$work/remote.git" tag)"
check "prints the push of the branch" yes "$(says "git push origin main")"
check "prints the push of the tag" yes "$(says "git push origin v0.16.2-linux.1")"

in_repo push -q origin main v0.16.2-linux.1
run "$release" 0.16.2-linux.1
check "same number again: refused" "1 yes" "$rc $(says "exists")"
in_repo tag -d v0.16.2-linux.1 >/dev/null
run "$release" 0.16.2-linux.1
check "tag only on the remote: refused" "1 yes" "$rc $(says "exists")"

# After a new version of the original the count starts again, with the number already at 1.
sed -i 's/0.16.2/0.17.0/' "$repo/include/stuttometer/version.hpp"
sed -i '1a\\n## 0.17.0-linux.1\n\n- New original.' "$repo/CHANGELOG.linux.md"
in_repo commit -q -am "merge 0.17.0" && in_repo push -q origin main
run "$release" 0.17.0-linux.1
check "first release after a merge" "0 0.17.0-linux.1 commit" \
    "$rc $("$repo/packaging/linux/version.sh") $(in_repo cat-file -t 'v0.17.0-linux.1^{}')"

finish
