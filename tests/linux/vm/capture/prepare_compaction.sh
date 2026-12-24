# shellcheck shell=bash
: "${payload:?}" "${here:?}"
cc -O2 -Wall -Wextra -Werror "$here/../../fixtures/pressure/fragment.c" -o "$payload/bin/fragment"
export VM_MEM=1400
