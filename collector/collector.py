#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""值班牌采集端

在目标服务器上由 cron 定时执行，采集四类指标，压成一份小 JSON，
上报到涂鸦云设备属性（或任何兼容的 HTTP 接口）。

设计约束：
1. 只读。不重启服务、不重跑流水线、不改任何配置。
2. 只发数值与状态位，不发日志正文、不发业务数据。
3. 只用 Python 标准库，方便在别人的机器上直接跑。

用法：
    python3 collector.py --dry-run     # 采集并打印，不发送
    python3 collector.py --once        # 采集并上报一次
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import socket
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime, timezone

VERSION = "0.1.0"

STATE_OK = "ok"
STATE_DEGRADED = "degraded"
STATE_DOWN = "down"
STATE_UNKNOWN = "unknown"

RETRY_TIMES = 2
RETRY_BACKOFF = 1.5
HTTP_TIMEOUT = 5.0


# ---------------------------------------------------------------- 基础工具

def now_utc() -> datetime:
    return datetime.now(timezone.utc)


def iso(dt: datetime) -> str:
    return dt.astimezone().isoformat(timespec="seconds")


def clamp_int(value: float, lo: int = 0, hi: int = 999) -> int:
    try:
        return max(lo, min(hi, int(round(value))))
    except (TypeError, ValueError):
        return lo


def log(msg: str) -> None:
    stamp = datetime.now().strftime("%H:%M:%S")
    print("[%s] %s" % (stamp, msg), file=sys.stderr)


# ---------------------------------------------------------------- 状态文件

def load_state(path: str) -> dict:
    try:
        with open(path, "r", encoding="utf-8") as fh:
            data = json.load(fh)
        if isinstance(data, dict) and isinstance(data.get("targets"), dict):
            return data
    except (OSError, ValueError):
        pass
    return {"targets": {}}


def save_state(path: str, state: dict) -> None:
    tmp = path + ".tmp"
    try:
        os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
        with open(tmp, "w", encoding="utf-8") as fh:
            json.dump(state, fh, ensure_ascii=False, indent=2)
        os.replace(tmp, path)
    except OSError as exc:
        log("状态文件写入失败：%s" % exc)


def target_state(state: dict, tid: str) -> dict:
    return state["targets"].setdefault(tid, {"fail_count": 0})


# ---------------------------------------------------------------- 采集器

def collect_disk(cfg: dict, tstate: dict, now: datetime) -> dict:
    path = cfg.get("path", "/")
    try:
        usage = shutil.disk_usage(path)
    except OSError as exc:
        return {"state": STATE_UNKNOWN, "metric": 0, "unit": "%", "detail": "路径不可读：%s" % exc}

    used_pct = usage.used / usage.total * 100 if usage.total else 0.0
    degraded_at = float(cfg.get("degraded_at", 85))
    down_at = float(cfg.get("down_at", 95))

    if used_pct >= down_at:
        st = STATE_DOWN
    elif used_pct >= degraded_at:
        st = STATE_DEGRADED
    else:
        st = STATE_OK

    free_gb = usage.free / (1024 ** 3)
    return {
        "state": st,
        "metric": clamp_int(100 - used_pct),
        "unit": "%",
        "detail": "剩余 %.1f GB，已用 %.0f%%" % (free_gb, used_pct),
    }


def http_get(url: str, headers: dict | None, timeout: float = HTTP_TIMEOUT):
    req = urllib.request.Request(url, headers=headers or {}, method="GET")
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        body = resp.read(64 * 1024)
        return resp.status, body


def collect_http(cfg: dict, tstate: dict, now: datetime) -> dict:
    url = cfg["url"]
    expect = int(cfg.get("expect_status", 200))
    try:
        status, _ = http_get(url, cfg.get("headers"))
    except (urllib.error.URLError, socket.timeout, OSError, ValueError) as exc:
        tstate["fail_count"] = int(tstate.get("fail_count", 0)) + 1
        fails = tstate["fail_count"]
        st = STATE_DOWN if fails >= int(cfg.get("fail_to_down", 3)) else STATE_DEGRADED
        return {
            "state": st,
            "metric": fails,
            "unit": "次",
            "detail": "连续失败 %d 次：%s" % (fails, str(exc)[:60]),
        }

    tstate["fail_count"] = 0
    if status != expect:
        return {
            "state": STATE_DEGRADED,
            "metric": status,
            "unit": "",
            "detail": "返回 %d，期望 %d" % (status, expect),
        }
    latency_ms = 0
    return {"state": STATE_OK, "metric": latency_ms, "unit": "ms", "detail": "探测正常"}


def collect_file_age(cfg: dict, tstate: dict, now: datetime) -> dict:
    path = cfg["path"]
    try:
        mtime = os.path.getmtime(path)
    except OSError as exc:
        return {
            "state": STATE_DOWN,
            "metric": 999,
            "unit": "d",
            "detail": "备份产物不存在：%s" % str(exc)[:60],
        }

    age_hours = (now.timestamp() - mtime) / 3600.0
    degraded_h = float(cfg.get("degraded_age_hours", 20))
    down_h = float(cfg.get("max_age_hours", 24))

    if age_hours >= down_h:
        st = STATE_DOWN
    elif age_hours >= degraded_h:
        st = STATE_DEGRADED
    else:
        st = STATE_OK

    if age_hours < 1:
        human = "%.0f 分钟前" % (age_hours * 60)
    elif age_hours < 48:
        human = "%.0f 小时前" % age_hours
    else:
        human = "%.0f 天前" % (age_hours / 24.0)

    return {
        "state": st,
        "metric": clamp_int(age_hours / 24.0),
        "unit": "d",
        "detail": "最近一次成功 %s" % human,
    }


def collect_gitlab(cfg: dict, tstate: dict, now: datetime) -> dict:
    base = cfg["base_url"].rstrip("/")
    project = urllib.parse.quote(cfg["project"], safe="")
    token = os.environ.get(cfg.get("token_env", "GITLAB_TOKEN"), "")
    if not token:
        return {"state": STATE_UNKNOWN, "metric": 0, "unit": "个", "detail": "缺少访问令牌"}

    headers = {"PRIVATE-TOKEN": token}
    api = "%s/api/v4/projects/%s" % (base, project)

    try:
        _, mr_body = http_get(api + "/merge_requests?state=opened&per_page=100", headers)
        open_mrs = len(json.loads(mr_body.decode("utf-8")))
    except (urllib.error.URLError, socket.timeout, OSError, ValueError) as exc:
        tstate["fail_count"] = int(tstate.get("fail_count", 0)) + 1
        fails = tstate["fail_count"]
        st = STATE_DOWN if fails >= int(cfg.get("fail_to_down", 3)) else STATE_DEGRADED
        return {
            "state": st,
            "metric": fails,
            "unit": "次",
            "detail": "接口不可达，连续 %d 次" % fails,
        }

    tstate["fail_count"] = 0
    detail = "待合并 %d 个" % open_mrs
    st = STATE_OK

    try:
        _, pipe_body = http_get(api + "/pipelines?per_page=1", headers)
        pipes = json.loads(pipe_body.decode("utf-8"))
        if pipes:
            status = pipes[0].get("status", "")
            if status == "failed":
                st = STATE_DEGRADED
                detail += "，最近流水线失败"
            elif status in ("running", "pending"):
                detail += "，流水线运行中"
    except (urllib.error.URLError, socket.timeout, OSError, ValueError):
        detail += "，流水线状态未知"

    return {"state": st, "metric": clamp_int(open_mrs), "unit": "个", "detail": detail}


COLLECTORS = {
    "disk": collect_disk,
    "http": collect_http,
    "file_age": collect_file_age,
    "gitlab": collect_gitlab,
}


# ---------------------------------------------------------------- 主流程

def build_report(config: dict, state: dict, now: datetime | None = None) -> dict:
    now = now or now_utc()
    rows = []
    for cfg in config.get("targets", []):
        tid = cfg.get("id")
        if not tid:
            continue
        tstate = target_state(state, tid)
        collector = COLLECTORS.get(cfg.get("type", ""))
        if collector is None:
            row = {
                "state": STATE_UNKNOWN,
                "metric": 0,
                "unit": "",
                "detail": "未知采集类型：%s" % cfg.get("type"),
            }
        else:
            try:
                row = collector(cfg, tstate, now)
            except Exception as exc:  # 单个目标失败不能拖垮整份报告
                row = {
                    "state": STATE_UNKNOWN,
                    "metric": 0,
                    "unit": "",
                    "detail": "采集异常：%s" % str(exc)[:60],
                }
        rows.append(
            {
                "id": tid,
                "name": cfg.get("name", tid),
                "state": row["state"],
                "metric": row["metric"],
                "unit": row.get("unit", ""),
                "detail": row.get("detail", ""),
            }
        )

    worst = STATE_OK
    rank = {STATE_OK: 0, STATE_UNKNOWN: 1, STATE_DEGRADED: 2, STATE_DOWN: 3}
    for row in rows:
        if rank.get(row["state"], 0) > rank.get(worst, 0):
            worst = row["state"]

    return {
        "version": VERSION,
        "generated_at": iso(now),
        "overall": worst,
        "targets": rows,
    }


def post_report(url: str, token: str, payload: dict) -> bool:
    body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
    headers = {"Content-Type": "application/json; charset=utf-8"}
    if token:
        headers["Authorization"] = "Bearer " + token

    for attempt in range(RETRY_TIMES + 1):
        try:
            req = urllib.request.Request(url, data=body, headers=headers, method="POST")
            with urllib.request.urlopen(req, timeout=HTTP_TIMEOUT) as resp:
                if 200 <= resp.status < 300:
                    return True
                log("上报返回 %d" % resp.status)
        except (urllib.error.URLError, socket.timeout, OSError) as exc:
            log("上报失败（第 %d 次）：%s" % (attempt + 1, exc))
        if attempt < RETRY_TIMES:
            time.sleep(RETRY_BACKOFF ** attempt)
    return False


def load_config(path: str) -> dict:
    with open(path, "r", encoding="utf-8") as fh:
        config = json.load(fh)
    if "targets" not in config:
        raise ValueError("配置缺少 targets")
    return config


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="值班牌采集端")
    parser.add_argument("--config", default="config.json", help="配置文件路径")
    parser.add_argument("--once", action="store_true", help="采集并上报一次")
    parser.add_argument("--dry-run", action="store_true", help="只打印，不发送")
    parser.add_argument("--quiet", action="store_true", help="不输出日志")
    args = parser.parse_args(argv)

    try:
        config = load_config(args.config)
    except (OSError, ValueError) as exc:
        log("配置读取失败：%s" % exc)
        return 2

    state_path = config.get("state_file", ".state.json")
    state = load_state(state_path)

    report = build_report(config, state)
    save_state(state_path, state)

    print(json.dumps(report, ensure_ascii=False, indent=2))

    if args.dry_run:
        return 0

    url = config.get("report_url")
    if not url:
        log("未配置 report_url，仅输出")
        return 0

    ok = post_report(url, config.get("report_token", ""), report)
    if not args.quiet:
        log("上报%s" % ("成功" if ok else "失败"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
