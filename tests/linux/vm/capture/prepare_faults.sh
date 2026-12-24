# shellcheck shell=bash
# Two damaged copies of the program: a kernel function that does not exist (one subsystem fails),
# and BPF objects without a GPL licence, whose helpers the kernel refuses (all of them fail).
: "${payload:?}"
damaged() { # name expression
    LC_ALL=C sed "$2" "$payload/bin/stuttometer" >"$payload/bin/$1"
    chmod 755 "$payload/bin/$1"
    ! cmp -s "$payload/bin/stuttometer" "$payload/bin/$1" || { echo "prepare: $1 is not damaged" >&2; exit 1; }
}
damaged stt_no_memory 's/try_to_compact_pages/try_to_compact_pageX/g'
damaged stt_refused 's/GPL\x00/MIT\x00/g'
cp -L -- /usr/bin/mount "$payload/bin/"
