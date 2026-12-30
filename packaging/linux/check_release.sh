#!/usr/bin/env bash
# Checks that the release programs run on any x86-64 and keep the project's hardening.
# usage: check_release.sh DIR   (DIR as made by build_release.sh; needs binutils)
# Nothing is executed. Exit code: 0 when every check passes, 1 otherwise, 2 on wrong usage.
# GLIBC_LIMIT (default 2.35, as in Ubuntu 22.04) is the newest glibc the programs may ask for.
# The launcher also uses Qt and the C++ library of the system: of these too, the list and the newest
# versions are fixed here. install.sh and README.md name the version of Qt.
set -euo pipefail
export LC_ALL=C

(($# == 1)) && [[ -d "$1" ]] || { echo "usage: check_release.sh DIR" >&2; exit 2; }
dir="$1" limit="${GLIBC_LIMIT:-2.35}" failures=0
work="$(mktemp -d)"
trap 'rm -rf -- "${work:?}"' EXIT

report() { # name result detail; result: 0 is a pass
    if [[ "$2" == 0 ]]; then
        echo "ok   $1${3:+: $3}"
    else
        echo "FAIL $1${3:+: $3}"
        failures=$((failures + 1))
    fi
}

has() { grep -qE -- "$1" "$2" && echo 0 || echo 1; }     # passes when the pattern is present
hasnt() { grep -qE -- "$1" "$2" && echo 1 || echo 0; }   # passes when it is absent

# Prints "function<TAB>instruction" for what the x86-64 baseline does not have: vector
# registers wider than 128 bits, VEX/EVEX encodings and the scalar and SSE additions of v2 and
# v3. objdump names BMI's tzcnt also when it means bsf with a prefix that old CPUs ignore.
above_baseline() { # disassembly
    awk -F'\t' '
        /^[0-9a-f]+ <.*>:$/ { name = $0; sub(/^[0-9a-f]+ </, "", name); sub(/>:$/, "", name); next }
        NF < 3 { next }
        {
            split($3, word, " ")
            op = word[1]
            if (op ~ /^(rep|repz|repnz|lock|notrack|bnd|data16|cs|ds)$/) op = word[2]
            if ($3 ~ /%[yz]mm|%k[0-7]/ || op ~ /^v[a-z]/ && op !~ /^ver[rw]$/ ||
                op ~ /^(popcnt|lzcnt|andn|bextr|bls(i|r|msk)|bzhi|mulx|pdep|pext|rorx|sarx|shlx|shrx|movbe|crc32|cmpxchg16b)[bwlq]?$/ ||
                op ~ /^(pshufb|palignr|phadd|pmulhrsw|pabs|pinsr[bdq]|pextr[bdq]|pmovzx|pmovsx|pmin(sb|sd|ud|uw)|pmax(sb|sd|ud|uw)|pblend|blend|round[ps][sd]|ptest|pcmpeqq|pcmpgtq|pcmp[ei]str|insertps|extractps|dpp[sd]|movddup|movs[hl]dup|lddqu|hadd|addsub)/)
                print name "\t" $3
        }' "$1"
}

newest_version() { # prefix of the version names: GLIBC, Qt...
    grep -oE "\($1_[0-9.]+\)" "$work/imports" | tr -d '()' | sort -uV | tail -n 1 || true
}

check_newest() { # program prefix limit
    local newest last
    newest="$(newest_version "$2")"
    last="$(printf '%s\n' "$2_$3" "$newest" | sort -V | tail -n 1)"
    report "$1: newest $2 symbol" "$([[ -n "$newest" && "$last" == "$2_$3" ]] && echo 0 || echo 1)" \
        "$newest, limit $2_$3"
}

check_generic() { # program, libraries it may load as a pattern, what they are
    local name="$1" needed found
    needed="$(sed -n 's/.*x86 ISA needed: *//; T; s/, x86 [a-zA-Z].*//; p' "$work/notes")"
    report "$name: ISA needed" "$([[ "$needed" =~ ^(x86-64-baseline)?$ ]] && echo 0 || echo 1)" "${needed:-none}"

    needed="$(sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' "$work/dynamic" | sort | paste -sd' ')"
    found="$(tr ' ' '\n' <<<"$needed" | grep -vxE -- "$2" | paste -sd' ' || true)"
    report "$name: only $3 is dynamic" "$([[ -n "$needed" && -z "$found" ]] && echo 0 || echo 1)" "$needed"
    report "$name: no library search path" "$(hasnt '\((RPATH|RUNPATH)\)' "$work/dynamic")"
    report "$name: standard loader" "$(has 'interpreter: /lib64/ld-linux-x86-64\.so\.2\]' "$work/segments")"

    check_newest "$name" GLIBC "$limit"

    above_baseline "$work/code" >"$work/above"
    report "$name: only baseline instructions" "$([[ -s "$work/above" ]] && echo 1 || echo 0)" \
        "$(grep -cE '^ +[0-9a-f]+:' "$work/code") instructions, $(wc -l <"$work/above") above the baseline"
    # Function names tell our code from the libraries linked statically.
    cut -f1 "$work/above" | sort | uniq -c | sort -rn | awk 'NR <= 20'
}

check_hardening() { # program
    local name="$1" functions marked
    report "$name: PIE" "$([[ "$(has 'FLAGS_1.*PIE' "$work/dynamic")$(has 'Type: +DYN' "$work/header")" == 00 ]] && echo 0 || echo 1)"
    report "$name: full RELRO" "$([[ "$(has GNU_RELRO "$work/segments")$(has 'FLAGS_1.*NOW' "$work/dynamic")" == 00 ]] && echo 0 || echo 1)"
    report "$name: stack not executable" "$(has 'GNU_STACK.* RW +0x' "$work/segments")"
    report "$name: no segment writable and executable" "$(hasnt ' RWE ' "$work/segments")"
    report "$name: no text relocations" "$(hasnt TEXTREL "$work/dynamic")"
    report "$name: stack protector" "$(has __stack_chk_fail "$work/imports")"
    report "$name: fortified libc calls" "$(has '__[a-z]+_chk( |$)' "$work/imports")" \
        "$(grep -oE '__[a-z]+_chk( |$)' "$work/imports" | sort -u | paste -sd' ')"

    # -fcf-protection: main starts with endbr64, like every function reached through a pointer.
    marked="$(grep -A1 -E '^[0-9a-f]+ <main>:$' "$work/code" | grep -c endbr64 || true)"
    functions="$(grep -c endbr64 "$work/code" || true)"
    report "$name: branch protection" "$([[ "$marked" == 1 ]] && echo 0 || echo 1)" "$functions endbr64"
}

# Only code with large stack frames shows this one, and only C++ code the next.
check_cxx_hardening() { # program file
    local name="$1" file="$2"
    # -fstack-clash-protection touches each new page: sub $0x1000,%rsp then or $0x0,(%rsp).
    # The mangled names of the project's functions hold "11stuttometer".
    local probed
    probed="$(awk '/^[0-9a-f]+ <.*>:$/ { own = /11stuttometer/ }
        own && page && /or[blq] +\$0x0,\(%rsp\)/ { count++ }
        { page = /sub +\$0x1000,%rsp/ }
        END { print count + 0 }' "$work/code")"
    report "$name: stack clash protection" "$( ((probed > 0)) && echo 0 || echo 1)" "$probed probes in project code"
    # Each check compiled in by _GLIBCXX_ASSERTIONS keeps the signature it guards.
    strings -a "$file" >"$work/strings"
    report "$name: libstdc++ assertions" "$(has 'operator.*\[with _Tp = (const )?stuttometer::' "$work/strings")"
}

glibc='lib[cm]\.so\.6|ld-linux-x86-64\.so\.2'
for name in stuttometer stuttometer-vkprobe stuttometer-launcher; do
    file="$dir/$name"
    [[ -f "$file" && -x "$file" ]] || { report "$name: present" 1; continue; }
    readelf -nW "$file" >"$work/notes"
    readelf -dW "$file" >"$work/dynamic"
    readelf -lW "$file" >"$work/segments"
    readelf -hW "$file" >"$work/header"
    objdump -T "$file" >"$work/imports"
    objdump -dw "$file" >"$work/code"
    if [[ "$name" == stuttometer-launcher ]]; then
        check_generic "$name" "$glibc|libQt6(Core|Gui|Widgets)\.so\.6|libstdc\+\+\.so\.6|libgcc_s\.so\.1" \
            "Qt with the C and C++ libraries"
        check_newest "$name" Qt 6.8
        check_newest "$name" GLIBCXX 3.4.33 # this and the next: GCC 14
        check_newest "$name" CXXABI 1.3.15
    else
        check_generic "$name" "$glibc" glibc
    fi
    check_hardening "$name"
    [[ "$name" == stuttometer-vkprobe ]] || check_cxx_hardening "$name" "$file"
done
report "stuttometer-launcher.desktop: starts the launcher" "$(has '^Exec=stuttometer-launcher$' "$dir/stuttometer-launcher.desktop")"
report "stuttometer.svg: the icon that the menu entry names" "$(has '^Icon=stuttometer$' "$dir/stuttometer-launcher.desktop")"
report "stuttometer.svg: there" "$(has "<svg " "$dir/stuttometer.svg")"

if (cd -- "$dir" && sha256sum --quiet -c SHA256SUMS) >/dev/null 2>&1; then
    report "SHA256SUMS" 0
else
    report "SHA256SUMS" 1
fi

echo "failures: $failures"
((failures == 0))
