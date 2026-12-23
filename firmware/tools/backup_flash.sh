#!/usr/bin/env bash
#
# backup_flash.sh — 备份 NOTE4 原厂 16MB Flash
#
# 这是唯一能把设备变回出厂待办固件的退路。刷任何自写固件之前先跑一次。
#
# 用法：
#   ./backup_flash.sh                 # 自动找串口
#   ./backup_flash.sh /dev/cu.usbserial-110
#
# 需要设备处于下载模式：按住正面圆键（BOOT/GPIO0），点一下侧面 RESET 针孔，松开针后继续按住圆键约 1 秒。
# 脚本会自己等，最多等 120 秒，等不到就退出。

set -uo pipefail

PORT="${1:-}"
OUT_DIR="$(cd "$(dirname "$0")/.." && pwd)/backup"
OUT="${OUT_DIR}/note4-factory-backup.bin"
ESPTOOL="${ESPTOOL:-$HOME/.venvs/esptool/bin/esptool}"
FLASH_SIZE=0x1000000   # 16 MiB

if [ -z "$PORT" ]; then
    PORT=$(ls /dev/cu.usbserial-* /dev/cu.usbmodem* 2>/dev/null | head -1)
fi
if [ -z "$PORT" ]; then
    echo "没找到串口。检查 USB 线是否支持数据传输。"
    exit 1
fi
if [ ! -x "$ESPTOOL" ]; then
    ESPTOOL=$(command -v esptool || true)
fi
if [ -z "$ESPTOOL" ] || [ ! -x "$ESPTOOL" ]; then
    echo "找不到 esptool。装一个：python3 -m venv ~/.venvs/esptool && ~/.venvs/esptool/bin/pip install esptool"
    exit 1
fi

mkdir -p "$OUT_DIR"

echo "串口: $PORT"
echo "等待设备进入下载模式（最多 120 秒）……"
echo "  操作：按住正面圆键 → 点一下侧面 RESET 针孔 → 松开针 → 1 秒后松开圆键"

CONNECTED=0
for _ in $(seq 1 40); do
    if "$ESPTOOL" --port "$PORT" --baud 115200 --connect-attempts 1 flash-id 2>&1 \
        | grep -q "Detected flash size"; then
        CONNECTED=1
        break
    fi
    sleep 3
done

if [ "$CONNECTED" -ne 1 ]; then
    echo "连不上。确认按键时序，或换一根数据线再试。"
    exit 1
fi

echo
echo "已连接。芯片信息："
"$ESPTOOL" --port "$PORT" --baud 115200 flash-id 2>&1 | grep -E "Chip type|Crystal|MAC|Detected flash size|Manufacturer" | sed 's/^/  /'

echo
echo "开始读取 ${FLASH_SIZE} 字节（约 1-3 分钟，别拔线）……"
"$ESPTOOL" --port "$PORT" --baud 460800 read-flash 0x0 "$FLASH_SIZE" "$OUT"
RC=$?
if [ $RC -ne 0 ]; then
    echo "读取失败（退出码 $RC）。重试时把波特率降到 115200。"
    exit $RC
fi

SIZE=$(stat -f%z "$OUT" 2>/dev/null || stat -c%s "$OUT")
echo
echo "完成：$OUT（${SIZE} 字节）"
if [ "$SIZE" != "16777216" ]; then
    echo "警告：长度不是 16777216，这份备份不完整，不要用它还原。"
    exit 1
fi

echo "SHA256："
shasum -a 256 "$OUT" 2>/dev/null || sha256sum "$OUT"
echo
echo "把这份文件再复制一份到网盘或另一台机器。丢了就没有出厂固件了。"
