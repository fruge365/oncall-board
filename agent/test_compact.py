# -*- coding: utf-8 -*-
"""四行压缩器单元测试

    python3 -m unittest agent/test_compact.py -v
"""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from agent.compact import compact, text_width, wrap, MAX_WIDTH, FALLBACK_LINE


class TestWidth(unittest.TestCase):
    def test_chinese_counts_one(self):
        self.assertEqual(text_width("磁盘"), 2.0)

    def test_ascii_counts_half(self):
        self.assertEqual(text_width("12%"), 1.5)

    def test_mixed(self):
        # 磁盘 2 + 空格 0.5 + "12%" 1.5
        self.assertEqual(text_width("磁盘 12%"), 4.0)


class TestWrap(unittest.TestCase):
    def test_never_exceeds_width(self):
        for row in wrap("备份成功今天凌晨两点十四分完成体积三百八十七兆"):
            self.assertLessEqual(text_width(row), MAX_WIDTH)

    def test_keeps_short_sentence(self):
        self.assertEqual(wrap("磁盘 12%"), ["磁盘 12%"])


class TestCompact(unittest.TestCase):
    def test_short_answer_untouched(self):
        rows = compact("成功 · 2:14 完成 · 387MB")
        self.assertEqual(len(rows), 1)
        self.assertNotIn(FALLBACK_LINE, rows)

    def test_long_answer_truncated_to_four_lines(self):
        text = ("备份任务在今日凌晨两点十四分完成，体积三百八十七兆，"
                "比昨天大了百分之六，主要增长来自日志归档目录，"
                "建议下个迭代加上日志轮转策略，否则磁盘大约六天后会降到一成就满了。")
        rows = compact(text)
        self.assertLessEqual(len(rows), 4)
        self.assertEqual(rows[-1], FALLBACK_LINE)

    def test_every_line_within_width(self):
        text = "镜像同步最近一次在两小时前完成，状态正常，没有积压任务。"
        for row in compact(text):
            self.assertLessEqual(text_width(row), MAX_WIDTH)

    def test_empty_input(self):
        self.assertEqual(compact(""), [])
        self.assertEqual(compact(None), [])

    def test_markdown_stripped(self):
        rows = compact("**磁盘剩余 12%**")
        self.assertEqual(rows, ["磁盘剩余 12%"])

    def test_multiline_input_joined(self):
        rows = compact("结论：正常\n详情：无异常")
        self.assertLessEqual(len(rows), 2)

    def test_judgement_answer_fits_one_line(self):
        rows = compact("磁盘优先，其余两项可延后")
        self.assertEqual(len(rows), 1)


if __name__ == "__main__":
    unittest.main()
