#!/bin/bash
set -euo pipefail
# Run from WSL Debian with the SDK already installed. No files are installed in the SDK.
OUT=${OUT:-$(cd -- "$(dirname -- "$0")" && pwd)}
ROOT=${ROOT:-$(mktemp -d /tmp/xe-net-XXXXXXXX)}
XSDK=${XSDK:-$HOME/xsdk}
XSDK_TOOLCHAIN=${XSDK_TOOLCHAIN:-$HOME/xsdk-gcc}
cd "$ROOT"
export HOME="$ROOT/mockhome" PATH="$XSDK_TOOLCHAIN/bin:$PATH"
mkdir -p "$HOME"
test "${OUT##*/}" = xe-net
test -r "$XSDK/build/libxsdk.a"
test -x "$XSDK_TOOLCHAIN/bin/powerpc-xsdk-elf-gcc"
checkout() {
    local name="$1" commit="$2"
    if test ! -d "$OUT/$name/.git"; then
        git init -q "$OUT/$name"
        git -C "$OUT/$name" remote add origin "https://github.com/xenosworks/$name-xenon.git"
        git -C "$OUT/$name" fetch --depth 1 origin "$commit"
        git -C "$OUT/$name" checkout --detach "$commit"
    fi
}
checkout mbedtls 591b04adbec4bc5582649601f4407506a610162b
checkout curl a6b70bd06820e1c625f47fe0e592e08c5daaa6b4
test "$(git -C "$OUT/mbedtls" rev-parse HEAD)" = 591b04adbec4bc5582649601f4407506a610162b
test "$(git -C "$OUT/curl" rev-parse HEAD)" = a6b70bd06820e1c625f47fe0e592e08c5daaa6b4
if test ! -f "$OUT/mbedtls/framework/CMakeLists.txt"; then
    git -C "$OUT/mbedtls" submodule update --init --depth 1 framework
fi
test "$(git -C "$OUT/mbedtls/framework" rev-parse HEAD)" = dde0c4a0e448a0552f18817dcea633bb851fd288
for dir in mbedtls mbedtls/framework curl; do
   mkdir -p "$dir"
   git -C "$OUT/$dir" archive HEAD | tar -xf - -C "$dir"
done
args=(-GNinja -DCMAKE_TOOLCHAIN_FILE="$XSDK/cmake/xsdk.cmake" -DXSDK_TOOLCHAIN="$XSDK_TOOLCHAIN" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$ROOT/prefix")
stage() {
    local step="$1"; shift
    echo "Starting $step"
    "$@" >"$OUT/$step.log" 2>&1 || { tail -50 "$OUT/$step.log"; return 1; }
    tail -4 "$OUT/$step.log"
}
stage mb-configure cmake -S mbedtls -B build-mbedtls "${args[@]}" -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF
stage mb-compile cmake --build build-mbedtls -j 10
stage mb-install cmake --install build-mbedtls
stage curl-configure cmake -S curl -B build-curl "${args[@]}" -DMbedTLS_DIR="$ROOT/prefix/lib/cmake/MbedTLS"
stage curl-compile cmake --build build-curl -j 10
stage curl-install cmake --install build-curl
test -s prefix/lib/libcurl.a
test -s prefix/include/curl/curl.h
mkdir -p "$OUT/prefix"
cp -r prefix/include prefix/lib "$OUT/prefix/"
cp mbedtls/configs/config-xsdk.h "$OUT/prefix/include/"
sed -i "s|$ROOT/mbedtls/configs/config-xsdk.h|config-xsdk.h|g" "$OUT/prefix/lib/cmake/MbedTLS/MbedTLSTargets.cmake"
sed -i "s|$ROOT/prefix|$OUT/prefix|g" "$OUT/prefix/lib/cmake/CURL/CURLConfig.cmake"
sed -i -e "s|$ROOT/prefix|$OUT/prefix|g" -e "s|$ROOT/mbedtls/configs/config-xsdk.h|config-xsdk.h|g" "$OUT"/prefix/lib/pkgconfig/*.pc
du -sh prefix/lib/*.a
grep -i 'protocols\|features\|ssl backend' "$OUT/curl-configure.log" || true
