#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
mkdir -p xe-build
export TMPDIR="$PWD/xe-build"
NET="${XE_NET_DIR:-xe-net}"
cc -std=c17 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Werror -DCJSON_NESTING_LIMIT=32 \
 -I"$NET"/prefix/include -fPIC -shared -o xe-build/test-xe.so tests/http_stub.c src/cJSON.c \
 "$NET"/mbedtls/library/sha1.c "$NET"/mbedtls/library/platform_util.c -lm -l:libcurl.so.4 \
 -Wl,--wrap=curl_easy_perform,--wrap=curl_easy_setopt,--wrap=curl_easy_getinfo
python3 -B tests/test_update.py
