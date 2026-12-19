# -*- coding: utf-8 -*-
"""采集端单元测试

只测纯逻辑与本地文件系统相关的部分，不发起任何真实网络请求。
跑法：
    python3 -m unittest collector/test_collector.py -v
"""

import json
import os
import tempfile
import time
import unittest
from datetime import datetime, timezone

import sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from collector import collector as C


class TestDisk(unittest.TestCase):
    def test_ok_when_plenty_free(self):
        row = C.collect_disk({"path": "/", "degraded_at": 99, "down_at": 100}, {}, C.now_utc())
        self.assertIn(row["state"], (C.STATE_OK, C.STATE_DEGRADED))
        self.assertTrue(0 <= row["metric"] <= 100)

    def test_unknown_on_bad_path(self):
        row = C.collect_disk({"path": "/definitely/not/here"}, {}, C.now_utc())
        self.assertEqual(row["state"], C.STATE_UNKNOWN)


class TestFileAge(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.path = os.path.join(self.dir, "backup.tar.gz")
        with open(self.path, "w") as fh:
            fh.write("x")

    def _touch_age_hours(self, hours):
        ts = time.time() - hours * 3600
        os.utime(self.path, (ts, ts))

    def test_fresh_backup_ok(self):
        self._touch_age_hours(2)
        row = C.collect_file_age(
            {"path": self.path, "degraded_age_hours": 20, "max_age_hours": 24}, {}, C.now_utc())
        self.assertEqual(row["state"], C.STATE_OK)

    def test_old_backup_degraded(self):
        self._touch_age_hours(22)
        row = C.collect_file_age(
            {"path": self.path, "degraded_age_hours": 20, "max_age_hours": 24}, {}, C.now_utc())
        self.assertEqual(row["state"], C.STATE_DEGRADED)

    def test_stale_backup_down(self):
        self._touch_age_hours(30)
        row = C.collect_file_age(
            {"path": self.path, "degraded_age_hours": 20, "max_age_hours": 24}, {}, C.now_utc())
        self.assertEqual(row["state"], C.STATE_DOWN)

    def test_missing_backup_down(self):
        row = C.collect_file_age({"path": self.path + ".gone"}, {}, C.now_utc())
        self.assertEqual(row["state"], C.STATE_DOWN)


class TestReport(unittest.TestCase):
    def test_single_target_failure_does_not_break_report(self):
        config = {
            "targets": [
                {"id": "a", "name": "坏类型", "type": "nope"},
                {"id": "b", "name": "备份", "type": "file_age", "path": "/definitely/not/here"},
            ]
        }
        report = C.build_report(config, {"targets": {}})
        self.assertEqual(len(report["targets"]), 2)
        self.assertEqual(report["targets"][0]["state"], C.STATE_UNKNOWN)
        self.assertEqual(report["overall"], C.STATE_DOWN)

    def test_overall_picks_worst(self):
        config = {
            "targets": [
                {"id": "a", "name": "x", "type": "file_age", "path": "/definitely/not/here"},
                {"id": "b", "name": "y", "type": "nope"},
            ]
        }
        report = C.build_report(config, {"targets": {}})
        self.assertEqual(report["overall"], C.STATE_DOWN)

    def test_report_is_json_serialisable_and_small(self):
        config = {"targets": [{"id": "a", "name": "x", "type": "nope"}]}
        payload = json.dumps(C.build_report(config, {"targets": {}}), ensure_ascii=False)
        self.assertLess(len(payload.encode("utf-8")), 1024)


class TestStateFile(unittest.TestCase):
    def test_roundtrip(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "state.json")
            C.save_state(path, {"targets": {"a": {"fail_count": 2}}})
            loaded = C.load_state(path)
            self.assertEqual(loaded["targets"]["a"]["fail_count"], 2)

    def test_missing_file_returns_empty(self):
        self.assertEqual(C.load_state("/definitely/not/here.json"), {"targets": {}})


if __name__ == "__main__":
    unittest.main()
