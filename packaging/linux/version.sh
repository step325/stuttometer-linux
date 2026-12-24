#!/usr/bin/env bash
# Prints the version of the Linux fork, as "stuttometer --version" shows it: the version of the
# original (version.hpp), then the number of the release of this fork (RELEASE_NUMBER, set by
# release.sh). The build reads the same two files: cmake/StuttometerLinuxVersion.cmake.
set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
base="$(sed -n 's/^#define STUTTOMETER_VERSION_STRING "\([0-9.]*\)"$/\1/p' "$here/../../include/stuttometer/version.hpp")"
number="$(<"$here/RELEASE_NUMBER")"
[[ "$base" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && "$number" =~ ^(0|[1-9][0-9]*)$ ]] \
    || { echo "version.sh: cannot read the version ('$base', '$number')" >&2; exit 1; }
echo "$base-linux.$number"
