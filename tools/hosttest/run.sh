#!/bin/bash
# 主机侧单元测试：直接 gcc 编译，不依赖 ESP-IDF / 板子。
# Vikunja 解析测试需要 IDF 自带的 cJSON 源文件（找不到就跳过该组）。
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

"$CC" "${CFLAGS[@]}" tools/hosttest/usb_proto_test.c main/usb_proto.c \
    -o "$OUT/usb_proto_test"
"$OUT/usb_proto_test"

"$CC" "${CFLAGS[@]}" tools/hosttest/batt_logic_test.c main/batt_logic.c \
    -o "$OUT/batt_logic_test"
"$OUT/batt_logic_test"

IDF_PATH="${IDF_PATH:-$HOME/esp/esp-idf}"
CJSON_DIR="$IDF_PATH/components/json/cJSON"
if [ -f "$CJSON_DIR/cJSON.c" ] && [ -f build/config/sdkconfig.h ]; then
    # cJSON 是第三方源码，单独编译且不套用 -Werror
    "$CC" -std=c11 -O1 -g -w -I "$CJSON_DIR" -c "$CJSON_DIR/cJSON.c" \
        -o "$OUT/cJSON.o"
    "$CC" "${CFLAGS[@]}" -I "$CJSON_DIR" -I "$IDF_PATH/components/esp_common/include" -I build/config \
        tools/hosttest/vikunja_parse_test.c main/vikunja_parse.c "$OUT/cJSON.o" \
        -lm -o "$OUT/vikunja_parse_test"
    "$OUT/vikunja_parse_test"

    "$CC" "${CFLAGS[@]}" -I "$CJSON_DIR" -I "$IDF_PATH/components/esp_common/include" -I build/config \
        tools/hosttest/ntfy_test.c main/ntfy_parse.c "$OUT/cJSON.o" \
        -lm -o "$OUT/ntfy_test"
    "$OUT/ntfy_test"

    "$CC" "${CFLAGS[@]}" -I "$CJSON_DIR" -I "$IDF_PATH/components/esp_common/include" -I build/config \
        tools/hosttest/config_json_test.c main/config_json.c "$OUT/cJSON.o" \
        -lm -o "$OUT/config_json_test"
    "$OUT/config_json_test"

    "$CC" "${CFLAGS[@]}" -I "$CJSON_DIR" -I "$IDF_PATH/components/esp_common/include" -I build/config \
        tools/hosttest/weather_test.c main/weather_parse.c "$OUT/cJSON.o" \
        -lm -o "$OUT/weather_test"
    "$OUT/weather_test"
else
    echo "skip vikunja_parse_test: 需要 cJSON 源文件与 build/config/sdkconfig.h（先跑一次 idf.py build）"
fi
