# shellcheck shell=bash
: "${payload:?}" "${here:?}"
cc -O2 -Wall -Wextra -Werror "$here/../../fixtures/pressure/ping_pong.c" -o "$payload/bin/ping_pong"
