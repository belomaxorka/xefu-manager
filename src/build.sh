#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
SDK="$HOME/xsdk"
TC="$HOME/xsdk-gcc/bin/powerpc-xsdk-elf"
NET="${NET_PREFIX:-../xe-net/prefix}"
mkdir -p ../xe-build ../xe-dist
CFLAGS=(-mcpu=cell -std=gnu17 -fno-pic -O2 -g -Wall -Wextra -Werror -I../xe-build -I"$SDK/include" -I"$NET/include" -DCJSON_NESTING_LIMIT=32 -DCURL_STATICLIB '-DMBEDTLS_USER_CONFIG_FILE="config-xsdk.h"')
for unit in core main drive update cJSON screen; do
    "$TC-gcc" "${CFLAGS[@]}" -c "$unit.c" -o "../xe-build/$unit.o"
done
"$TC-gcc" -mcpu=cell -static -nostdlib -T "$SDK/src/xsdk.ld" ../xe-build/{core,main,drive,update,cJSON,screen}.o -L"$NET/lib" -Wl,--start-group -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lstdc++ "$SDK/build/libxsdk.a" -lc -lm -lgcc -Wl,--end-group -o ../xe-build/xfm.elf
"$TC-nm" -u ../xe-build/xfm.elf
"$TC-size" ../xe-build/xfm.elf
python3 -B package.py --title-id 0x58464D47 --stack-size 0x200000 --title-name 'XeFu Manager' --version 1.1.0.0 ../xe-build/xfm.elf ../xe-dist/default.xex
sha256sum ../xe-dist/default.xex
