#!/usr/bin/env bash
# Linux CI, with a clean HOME or an exact cache hit for ~/xsdk-gcc and ~/xsdk/build.
# Key the cache by runner image, architecture and the hash of this script.
# Debian 13 / Ubuntu 24.04 packages for this step:
# build-essential bison flex texinfo libgmp-dev libmpfr-dev libmpc-dev
# curl ca-certificates xz-utils patch git python3
set -euo pipefail
export LC_ALL=C GIT_TERMINAL_PROMPT=0

repo=https://github.com/xenosworks/xsdk.git
rev=9e6de98f6b5d737bce0fecd2864edae94bdd2637
sdk="$HOME/xsdk"
prefix="$HOME/xsdk-gcc"
tc="$prefix/bin/powerpc-xsdk-elf"
jobs=${JOBS:-$(nproc)}
cache_id=$(sha256sum < "${BASH_SOURCE[0]}" | cut -d' ' -f1)

fail() { echo "bootstrap-sdk: $*" >&2; exit 1; }
[[ $jobs =~ ^[1-9][0-9]*$ ]] || fail 'JOBS must be a positive integer'
python3 -c 'import sys; sys.exit(sys.version_info < (3, 11))' || fail 'Python 3.11+ required'

# The source tree is deliberately outside the cache. An exact build cache can
# already have populated its ignored build/ directory before checkout.
if [[ ! -d "$sdk/.git" ]]; then
    git init -q "$sdk"
    git -C "$sdk" -c fetch.fsckObjects=true fetch --no-tags --depth=1 "$repo" "$rev"
    git -C "$sdk" checkout -q --detach FETCH_HEAD
fi
[[ $(git -C "$sdk" rev-parse HEAD) == "$rev" ]] || fail 'Unexpected xsdk revision. Use a clean HOME.'
git -C "$sdk" diff --quiet HEAD -- || fail 'The xsdk checkout contains local edits.'
export SOURCE_DATE_EPOCH=$(git -C "$sdk" show -s --format=%ct HEAD)

build_compiler() (
    # Keep several GB of temporary sources and logs out of the installation cache.
    work=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/xefu-sdk.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    mkdir -p "$work/src"
    # Retry transient download failures. The pinned upstream build.sh checks all
    # three SHA-256 digests before unpacking or building any of the archives.
    for url in \
        https://ftp.gnu.org/gnu/binutils/binutils-2.47.tar.xz \
        https://ftp.gnu.org/gnu/gcc/gcc-15.3.0/gcc-15.3.0.tar.xz \
        https://sourceware.org/pub/newlib/newlib-4.6.0.20260123.tar.gz
    do
        echo "Fetching ${url##*/}"
        curl --proto '=https' --proto-redir '=https' --fail --silent --show-error \
            --location --retry 4 --connect-timeout 30 -o "$work/src/${url##*/}" "$url"
    done
    # The upstream script is stored without the executable bit.
    if ! PREFIX="$prefix" WORK="$work" JOBS="$jobs" bash "$sdk/tools/toolchain/build.sh"; then
        for log in "$work"/logs/*.log; do
            if [[ -f $log ]]; then echo "=== ${log##*/}" >&2; tail -n 25 "$log" >&2; fi
        done
        fail 'Compiler build failed'
    fi
    printf '%s\n' "$cache_id" > "$prefix/.xefu-sdk-id"
)

if [[ -e "$prefix" ]]; then
    [[ -f "$prefix/.xefu-sdk-id" && $(<"$prefix/.xefu-sdk-id") == "$cache_id" ]] ||
        fail 'Unrecognized compiler cache. Use a clean HOME or an exact cache key.'
    echo "Using cached compiler at $prefix"
else
    build_compiler
fi
[[ $("$tc-gcc" -dumpmachine) == powerpc-xsdk-elf ]] || fail 'Incorrect compiler target'
[[ $("$tc-gcc" -dumpfullversion) == 15.3.0 ]] || fail 'Incorrect GCC version'
for lib in libc.a libstdc++.a libgcc.a; do
    [[ -s $("$tc-gcc" -print-file-name="$lib") ]] || fail "Missing target library $lib"
done

# Only the runtime archive is needed. Skip sample titles and host shader tooling.
stamp="$sdk/build/.xefu-sdk-id"
archive="$sdk/build/libxsdk.a"
if [[ -s "$archive" && -f "$stamp" && $(<"$stamp") == "$cache_id" ]]; then
    echo "Using cached $archive"
else
    make -C "$sdk" -j"$jobs" TOOLCHAIN="$tc-" build/libxsdk.a
    printf '%s\n' "$cache_id" > "$stamp"
fi
"$tc-ar" t "$archive" | grep -Fx socket.o >/dev/null || fail 'Incomplete SDK archive'
echo "xsdk $rev ready"
