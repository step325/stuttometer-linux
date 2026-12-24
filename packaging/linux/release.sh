#!/usr/bin/env bash
# Makes a release of the Linux fork: sets the number, commits it and creates the annotated tag.
# It pushes nothing. The push of the tag starts .github/workflows/linux-release.yml, which runs
# the tests, builds the archive and prepares a draft release.
# usage: release.sh [--dry-run] VERSION    for example: release.sh 0.16.2-linux.1
#   VERSION    version of the original, then the count of this fork, which starts again at 1
#              with every new version of the original
#   --dry-run  all the checks, no change
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
remote=origin branch=main dry_run=0

usage() {
    echo "usage: release.sh [--dry-run] VERSION    for example: release.sh 0.16.2-linux.1" >&2
    exit 2
}

fail() {
    echo "release: $*" >&2
    exit 1
}

if [[ "${1:-}" == --dry-run ]]; then
    dry_run=1
    shift
fi
(($# == 1)) && [[ "$1" != -* ]] || usage
version="$1" tag="v$1"

[[ "$version" =~ ^([0-9]+\.[0-9]+\.[0-9]+)-linux\.([1-9][0-9]*)$ ]] \
    || fail "'$version' is not a version of this fork, such as 0.16.2-linux.1"
base="${BASH_REMATCH[1]}" number="${BASH_REMATCH[2]}"
current="$("$here/version.sh")"
[[ "$base" == "${current%-linux.*}" ]] || fail "the original is at version ${current%-linux.*}, not $base"

cd -- "$here/../.."
[[ -z "$(git status --porcelain)" ]] || fail "the working tree is not clean"
[[ "$(git symbolic-ref --quiet --short HEAD)" == "$branch" ]] || fail "releases are made on $branch"
git fetch --quiet "$remote" "$branch" || fail "cannot reach $remote"
[[ "$(git rev-parse HEAD)" == "$(git rev-parse FETCH_HEAD)" ]] || fail "$branch differs from $remote/$branch: pull or push first"

# The tags of the remote count too: a local list may be old.
remote_tags="$(git ls-remote --tags "$remote" "v$base-linux.*")" || fail "cannot reach $remote"
tags="$({ git tag --list "v$base-linux.*" && echo "$remote_tags"; } | grep -oE '(^|/)v[0-9.]+-linux\.[0-9]+$' \
    | tr -d / | sort -uV || true)"
! grep -qxF -- "$tag" <<<"$tags" || fail "$tag already exists"
last="$(tail -n 1 <<<"$tags")"
next=$((${last##*.} + 1))
((number == next)) || fail "the next version is $base-linux.$next"
"$here/release_notes.sh" "$version" >/dev/null || fail "write the entry of $version first"

if ((dry_run)); then
    echo "dry run: $version can be released from $(git rev-parse --short HEAD); nothing was changed"
    exit 0
fi

echo "$number" >"$here/RELEASE_NUMBER"
# Nothing to commit when the count starts again and the last number was 1 too.
git diff --quiet || git commit --quiet -m "release: $version" -- "$here/RELEASE_NUMBER"
git tag --annotate -m "Stuttometer for Linux $version" "$tag"

echo "$version is committed and tagged, not published. To publish the commit, then to build the release:"
echo "    git push $remote $branch"
echo "    git push $remote $tag"
