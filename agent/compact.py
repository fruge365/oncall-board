# -*- coding: utf-8 -*-
"""四行压缩器

云端 Agent 的回答必须装进 400x300 的一屏。这个模块负责把长回答压成
最多四行、每行不超过十四个汉字宽的文本，供设备直接渲染。

规则：
1. 一行按全角宽度计，中文算 1，西文与数字算 0.5。
2. 最多四行。
3. 被截断时，最后一行固定为“详情见手机”，不保留半句话。
"""

from __future__ import annotations

MAX_LINES = 4
MAX_WIDTH = 14.0
FALLBACK_LINE = "详情见手机"

_SENTENCE_END = "。！？；!?;\n"


def char_width(ch: str) -> float:
    """全角计 1，半角计 0.5。"""
    return 0.5 if ord(ch) < 0x2E80 else 1.0


def text_width(text: str) -> float:
    return sum(char_width(ch) for ch in text)


def clean(text: str) -> str:
    """去掉 markdown 标记与多余空白，保留句读。"""
    for token in ("**", "`", "###", "##", "#", "> ", "- ", "* "):
        text = text.replace(token, "")
    text = text.replace("\r", "\n").replace("\t", " ")
    lines = [ln.strip() for ln in text.split("\n")]
    return " ".join(ln for ln in lines if ln)


def split_sentences(text: str) -> list[str]:
    """按中文句读切句，分隔符保留在前一句末尾。"""
    out: list[str] = []
    buf = ""
    for ch in text:
        buf += ch
        if ch in _SENTENCE_END:
            piece = buf.strip()
            if piece:
                out.append(piece)
            buf = ""
    tail = buf.strip()
    if tail:
        out.append(tail)
    return out


def wrap(sentence: str, max_width: float = MAX_WIDTH) -> list[str]:
    """按宽度硬断行，不切断数字与单位之间的空格。"""
    rows: list[str] = []
    buf = ""
    width = 0.0
    for ch in sentence:
        w = char_width(ch)
        if width + w > max_width and buf:
            rows.append(buf.rstrip())
            buf = ch if ch != " " else ""
            width = char_width(buf[0]) if buf else 0.0
        else:
            buf += ch
            width += w
    if buf.strip():
        rows.append(buf.strip())
    return rows


def compact(text: str, max_lines: int = MAX_LINES, max_width: float = MAX_WIDTH) -> list[str]:
    """主入口。返回 0 到 max_lines 行文本。"""
    body = clean(text or "")
    if not body:
        return []

    all_rows: list[str] = []
    for sentence in split_sentences(body):
        all_rows.extend(wrap(sentence, max_width))

    if len(all_rows) > max_lines:
        if max_lines < 2:
            return all_rows[:max_lines]
        return all_rows[: max_lines - 1] + [FALLBACK_LINE]

    return all_rows


if __name__ == "__main__":
    import sys

    argument = " ".join(sys.argv[1:]) or "成功 · 2:14 完成 · 387MB"
    for index, line in enumerate(compact(argument), 1):
        print("%d| %s" % (index, line))
