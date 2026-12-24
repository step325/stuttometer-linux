# shellcheck shell=bash
: "${payload:?}"
cp -L -- /usr/bin/od "$payload/bin/"
