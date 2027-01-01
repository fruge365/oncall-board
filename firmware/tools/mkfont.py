#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把界面用到的字渲染成 1bpp 点阵，生成 C 头文件。

    /tmp/docvenv/bin/python tools/mkfont.py

为什么要有这一步：ESP32 上没有中文字库，整库塞进去要几 MB。
界面文案是固定的，把用到的字挑出来做子集，48px 也只要几十 KB。

输出 firmware/main/font_cn.h：四档字号，每档一张按码点升序的索引表 + 一个点阵池。
改文案后重新跑一次，字表在下面的 CHARS 里。
"""

import os
import sys

from PIL import Image, ImageDraw, ImageFont

# 界面里出现过的字。改文案就往这里加，重复的会自动去重。
CHARS = (
    "按住正面键问一句"
    "按确认键返回静音小时"
    "失联起"
    "夜班报告"
    "代码仓库云主机内网镜像备份磁盘"
    "个天兆详情见手机"
    "正常降级未知发布"
    "周一二三四五六日"
    "年月日点分"
    "在听稍等"
    "没问题请再说一次超时"
    "服务失败连续采集"
    "·—"
)
ASCII = "".join(chr(c) for c in range(0x20, 0x7F))

# 问答是自由文本，字表不能猜。12/24 两档覆盖 GB2312 一级常用字（3755 字），
# 日常中文基本全在里面；72 档只给告警页的「失联」和早报标题。
SIZES = [(12, "level1"), (24, "level1"), (48, "digits"), (72, "title")]
TITLE_ONLY = "失联夜班报告"
# 48px 只放数字与符号：时间、百分比这类大字号内容单独出字模，
# 避免用 24px 双倍放大后斜线和圆弧裂成方块（% 看着像被切掉一半）
DIGITS_ONLY = "0123456789%.:-+/ "

FONT_CANDIDATES = [
    "/System/Library/Fonts/STHeiti Medium.ttc",
    "/System/Library/Fonts/STHeiti Light.ttc",
    "/System/Library/Fonts/PingFang.ttc",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
]


def level1_chars():
    """GB2312 一级汉字（区 16-55，0xB0A1-0xD7F9），3755 个常用字。

    另外补上中文标点。云端 ASR/NLG 返回的是自然句子，逗号、句号、冒号
    出现频率极高；字表里没有它们时，屏上会整片渲染成空方框（豆腐块）。
    """
    chars = []
    for hi in range(0xB0, 0xD8):
        for lo in range(0xA1, 0xFF):
            try:
                chars.append(bytes([hi, lo]).decode("gb2312"))
            except UnicodeDecodeError:
                continue
    chars.extend("，。！？：；、（）《》“”‘’…—·")
    return chars


def pick_font(size):
    for path in FONT_CANDIDATES:
        if os.path.exists(path):
            try:
                return ImageFont.truetype(path, size)
            except OSError:
                continue
    raise SystemExit("找不到可用的中文字体，请在 FONT_CANDIDATES 里补一个路径")


def render(ch, size, font):
    """单个字符 -> (位图, 墨点数)。

    西文按半角宽度排版：目标是 size/2 宽。但字体里不少西文字形（尤其 %、
    @、W）比半角宽得多，直接按 size/2 开画布会把右半边裁掉——之前屏上
    百分号只剩左半就是这个原因。所以先按字形实际宽度画满，再横向压到
    目标宽度，宁可瘦一点也不缺笔画。
    """
    # 百分号在 24px 档压到半格只剩一道细竖线，屏上看着就像右半边被裁了。
    # 它本身是个宽字形的数形符号，单独给整格宽度，宁可占地方也要认得出。
    if ord(ch) == 0x25:
        target_w = size
    else:
        target_w = size // 2 if ord(ch) < 0x80 else size

    bbox = font.getbbox(ch, anchor="ls")
    need_w = max(target_w, bbox[2] + 2, 1)

    ascent, descent = font.getmetrics()
    canvas = Image.new("L", (need_w, size), 255)
    draw = ImageDraw.Draw(canvas)
    # 基线对齐，字形顶部不会因为字符不同而跳动
    baseline = min(ascent, size - 1)
    draw.text((0, baseline), ch, font=font, fill=0, anchor="ls")

    if need_w != target_w:
        canvas = canvas.resize((target_w, size), Image.LANCZOS)

    w = target_w
    stride = (w + 7) // 8
    data = bytearray(stride * size)
    px = canvas.load()
    ink = 0
    for y in range(size):
        for x in range(w):
            if px[x, y] < 128:  # 阈值取中，抗锯齿的灰边算作背景
                data[y * stride + (x >> 3)] |= 0x80 >> (x & 7)
                ink += 1
    return bytes(data), ink


def build():
    out = []
    out.append("/* 由 tools/mkfont.py 生成，不要手改。")
    out.append(" * 1bpp，1 = 墨。每档一张按 Unicode 码点升序的表 + 一个点阵池。 */")
    out.append("")
    out.append("#ifndef FONT_CN_H")
    out.append("#define FONT_CN_H")
    out.append("")
    out.append("#include <stdint.h>")
    out.append("")
    out.append("typedef struct {")
    out.append("    uint16_t cp;   /* Unicode 码点 */")
    out.append("    uint8_t  px;   /* 字号像素，等于位图宽高 */")
    out.append("    uint32_t off;  /* 在点阵池中的偏移；24px 池超过 64KB，必须 32 位 */")
    out.append("} oncall_glyph_t;")
    out.append("")

    for size, scope in SIZES:
        font = pick_font(size)
        base = set(CHARS) | set(ASCII)
        if scope == "level1":
            chars = sorted(base | set(level1_chars()))
        elif scope == "digits":
            chars = sorted(base & set(DIGITS_ONLY))
        else:
            chars = sorted(base & set(TITLE_ONLY))

        pool = bytearray()
        table = []
        for ch in chars:
            data, _ink = render(ch, size, font)
            table.append((ord(ch), len(pool)))
            pool += data

        print(
            "  %2dpx: %3d 字, 池 %d 字节" % (size, len(chars), len(pool))
        )

        out.append("/* %d px */" % size)
        out.append("static const uint8_t font_pool_%d[] = {" % size)
        for i in range(0, len(pool), 16):
            chunk = ", ".join("0x%02X" % b for b in pool[i : i + 16])
            out.append("    " + chunk + ",")
        out.append("};")
        out.append("")
        out.append("static const oncall_glyph_t font_table_%d[] = {" % size)
        for cp, off in table:
            out.append("    {0x%04X, %d, %d}," % (cp, size, off))
        out.append("};")
        out.append("")

    out.append("#endif /* FONT_CN_H */")
    out.append("")
    return "\n".join(out)


def main():
    text = build()
    here = os.path.dirname(os.path.abspath(__file__))
    target = os.path.join(here, "..", "oncall_board", "src", "font_cn.h")
    target = os.path.abspath(target)
    os.makedirs(os.path.dirname(target), exist_ok=True)
    with open(target, "w") as fh:
        fh.write(text)
    print("写出 %s（%.1f KB）" % (target, os.path.getsize(target) / 1024.0))
    return 0


if __name__ == "__main__":
    sys.exit(main())
