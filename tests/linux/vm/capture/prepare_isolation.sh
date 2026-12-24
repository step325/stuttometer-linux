# shellcheck shell=bash
: "${payload:?}" "${here:?}"
cc -O2 -Wall -Wextra -Werror "$here/../../fixtures/pressure/rename_storm.c" -o "$payload/bin/rename_storm"
