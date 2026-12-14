#!/bin/bash
# 一键构建/烧录。用法: ./tools/build.sh [build|flash|monitor|all|test|menuconfig|clean]
set -e
cd "$(dirname "$0")/.."

# 主机侧单元测试不需要 ESP-IDF，先处理
if [ "${1:-build}" = "test" ]; then
    tools/hosttest/run.sh
    exit 0
fi

PORT="${PORT:-/dev/ttyACM0}"
IDF_PATH="${IDF_PATH:-$HOME/esp/esp-idf}"

# shellcheck disable=SC1091
. "$IDF_PATH/export.sh" > /dev/null

case "${1:-build}" in
    build)      idf.py build ;;
    flash)      idf.py -p "$PORT" flash ;;
    monitor)    idf.py -p "$PORT" monitor ;;
    all)
        idf.py -p "$PORT" flash
        if [ -t 0 ] && [ -t 1 ]; then
            idf.py -p "$PORT" monitor
        else
            echo "非交互终端，跳过 monitor。要看日志请手动运行:"
            echo "  . $IDF_PATH/export.sh && idf.py -p $PORT monitor"
        fi
        ;;
    menuconfig) idf.py menuconfig ;;
    clean)      idf.py fullclean ;;
    *)          echo "用法: $0 [build|flash|monitor|all|test|menuconfig|clean]"; exit 1 ;;
esac
