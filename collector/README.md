# collector — 采集端

一台能连外网的小机器（堡垒机、家里的树莓派、公司跳板机都行）定时跑一次，
把服务器状态算成一块屏能显示的四个灯位，POST 给云端。

## 它做什么

1. 按 `config.json` 里的 `targets` 逐个采集，一个挂了不影响其他；
2. 每个 target 归一成 `ok / degraded / down / unknown` 四态 + 一个数字 + 单位；
3. 四个灯位的整体状态取最差的那个；
4. 带上 token POST 到上报地址，失败重试两次（1s、3s 退避）；
5. 把 `fail_count` 落到状态文件，连续失败才有意义。

## 四类采集器

| type | 采什么 | 判定 |
| --- | --- | --- |
| `disk` | 指定挂载点使用率 | ≥95% down，≥85% degraded |
| `http` | GET 一个健康检查地址 | 连续 3 次失败转 down，1 次失败先 degraded |
| `file_age` | 备份产物的 mtime | 超过 20h degraded，超过 24h down |
| `gitlab` | 待合并 MR 数 + 最近流水线状态 | 流水线 failed 且 MR 积压 → degraded |

## 跑起来

```bash
cp config.example.json config.json     # 改里面的 targets、endpoint、token
python3 collector.py --once --dry-run  # 只看结果，不发送
python3 collector.py --once            # 跑一次并上报
```

`--dry-run` 会把要上报的 JSON 打到 stdout，调阈值时用这个最快。

## 定时

cron 每 5 分钟：

```cron
*/5 * * * * cd /opt/oncall-board/collector && /usr/bin/python3 collector.py --once >> collector.log 2>&1
```

墨水屏本身不需要频繁刷新，5 分钟一次已经足够；告警页翻出来之后靠设备本地状态机维持。

## 上报格式

```json
{
  "ts": "2026-12-19T16:07:00+08:00",
  "overall": "degraded",
  "alarm_lamp": 2,
  "lamps": [
    {"name": "代码仓库", "state": "ok", "metric": 3, "unit": "个"},
    {"name": "内网镜像", "state": "degraded", "metric": 2, "unit": "h"},
    {"name": "云主机", "state": "down", "metric": 12, "unit": "%"},
    {"name": "备份", "state": "unknown", "metric": 0, "unit": "d"}
  ]
}
```

`alarm_lamp` 为 `null` 表示无告警，设备端收到后回常驻页。

## 依赖

只要 Python 3.8+ 标准库，不需要额外装包。`gitlab` 采集器只用到 `urllib.request`。

## 测试

```bash
python3 -m unittest test_collector.py
```

覆盖：四态判定、阈值边界、连续失败计数、单 target 异常隔离、overall 取最差、
状态文件读写、上报重试。
