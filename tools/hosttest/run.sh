#!/bin/bash
# 主机侧单元测试：直接 gcc 编译，不依赖 ESP-IDF / 板子。
# 用法: tools/hosttest/run.sh   （或 tools/build.sh test）
set -euo pipefail

cd "$(dirname "$0")/../.."

CC="${CC:-cc}"
OUT="build/hosttest"
mkdir -p "$OUT"

CFLAGS=(-std=c11 -Wall -Wextra -Werror -O1 -g -I main)

"$CC" "${CFLAGS[@]}" tools/hosttest/ini_test.c main/ini.c \
    -o "$OUT/ini_test"
"$OUT/ini_test"

"$CC" "${CFLAGS[@]}" tools/hosttest/settings_test.c main/ini.c main/settings.c \
    -o "$OUT/settings_test"
"$OUT/settings_test"
