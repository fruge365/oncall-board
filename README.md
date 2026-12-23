# 值班牌 · OnCall Board

一块挂在工位隔板上的 4.2 英寸电子墨水屏，替有服务器的人盯着系统。

它不出声、不弹窗、不亮灯，只改屏幕上的内容。一天里大部分时间是静止的，屏幕每动一次，都意味着有事发生。

参赛：工位外挂局 · AI 桌面伙伴开发挑战赛 ｜ 工作效率搭子赛道 ｜ 澎湃科技 · 张武

---

## 它做三件事

**一、常驻显示**

左上角时间，右上角日期，下方一行今日节点。四个灯位对应四类要盯的目标：代码仓库、内网镜像、云主机、备份任务。每个灯位是「名称 + 符号 + 一个数字」。

| 符号 | 含义 | 触发条件 |
|---|---|---|
| 实心圆 | 正常 | 指标在阈值以内 |
| 空心圆 | 降级 | 磁盘过 85%，或证书 7 天内到期 |
| 叉 | 失联 | 连续三次采集失败 |
| 问号 | 未知 | 采集端超过 15 分钟没有上报 |

**二、出事才翻页**

灯位从正常或降级变成失联，或备份超过一天没有成功，整屏翻成反白页：哪一台、什么问题、从几点开始、按确认键静音两小时。这一页停在那里不消失。

不做分级、不做抑制、不做收敛。只保留「状态变了就翻页」这一条最硬的规则，剩下的交给人判断。

**三、按键说话查询**

按住正面按键说话，松开后送云端，答案压进一屏，最多四行。

```
问：磁盘还剩多少
答：12% · 按当前增速约 6 天

问：昨晚备份跑了吗
答：成功 · 2:14 完成 · 387MB

问：我该先处理哪个
答：磁盘优先 · 其余两项可延后
```

设备不发声。语音只用来提问，答案一律上屏，这样它在开放办公室里不会成为第二个噪音源。

---

## 仓库结构

```
collector/     服务器侧采集脚本（Python 标准库，可直接跑）
agent/         云端 Agent 提示词、工具定义、四行压缩器
firmware/
  src/         应用层：版式计算、绘制指令队列、状态机、1bpp 帧、字模渲染
               纯 C99，只依赖标准库，电脑上就能编译和测试
  src/font_cn.h  生成的子集字模（GB2312 一级字 + ASCII），别手改
  esp-idf/     可直接编译烧录的 ESP-IDF 工程（NOTE4 板级 + 主循环）
  tools/       渲染工具：半调版式预览、真字模渲染、字模生成、PBM 转 BMP
  tests/       状态机 / 帧缓冲 / 字模三套断言
docs/          架构、版式规范、烧录指南、渲染图
```

### 分层原则

设备端分成两层，刻意不把业务逻辑绑在某个 SDK 上：

- **应用层**（`firmware/src`）：状态机、版式计算、绘制指令生成。纯 C99，只依赖标准库，能直接在电脑上编译和测试。
- **适配层**（`firmware/include/hal.h` 定义的接口）：屏幕刷新、属性订阅、录音上传、低功耗。这一层按 TuyaOpen 官方 API 实现，等硬件到位后补齐。

这样做的原因很实际：应用层能被单元测试覆盖，换平台只改适配层。比赛要求用 TuyaOpen，但架构上留了余地，云端语音与 AI 也能换其他厂商。

---

## 跑起来

### 采集脚本

```bash
cp collector/config.example.json collector/config.json
# 改 targets、阈值、上报地址
python3 collector/collector.py --dry-run     # 只看结果，不发送
python3 collector/collector.py --once        # 单次采集并上报
python3 -m unittest collector/test_collector.py -v
```

### 四行压缩器

```bash
python3 -m unittest agent/test_compact.py -v
python3 agent/compact.py "备份成功，今天凌晨两点十四分完成，体积三百八十七兆"
```

### 设备端版式预览

不需要任何第三方库，用系统自带的 C 编译器：

```bash
cd firmware && make preview
open build/ambient.bmp
```

会生成常驻页、告警页、问答页三张 400×300 的版式图，用来核对间距与信息密度。预览里的文字是色块占位，真实字模在设备端。

| 常驻页 | 告警页 | 问答页 |
|---|---|---|
| ![常驻页](docs/preview/ambient.png) | ![告警页](docs/preview/alert.png) | ![问答页](docs/preview/answer.png) |

### 真字模渲染

`make preview` 里的文字是色块占位，只看版式。要看**上屏后真实的像素**：

```bash
cd firmware && make real
open build/real_ambient.png      # macOS 先 sips -s format png build/real_ambient.bmp --out build/real_ambient.png
```

它走的是设备上完全相同的路径：版式 → 1bpp 帧 → 子集字模 → 15000 字节帧缓冲。

| 常驻页 | 告警页 | 问答页 |
|---|---|---|
| ![常驻页](docs/preview/real_ambient.png) | ![告警页](docs/preview/real_alert.png) | ![问答页](docs/preview/real_answer.png) |

### 状态机 / 帧缓冲 / 字模测试

```bash
cd firmware && make test
```

### 烧录到设备

见 [docs/flashing.md](docs/flashing.md)。要点三句话：
先 `firmware/tools/backup_flash.sh` 备份完整 16MB；
装 IDF 5.4 走 `dl.espressif.cn` 的 CDN（GitHub 直连实测 28 KB/s，等不起）；
`idf.py -p /dev/cu.usbserial-* flash monitor`。屏驱动组件已随仓库提供。

---

## 进度

| 模块 | 状态 |
|---|---|
| 采集脚本（磁盘、探活、备份产物、GitLab CI） | 已实现，可在本机运行 |
| 采集状态判定与连续失败计数 | 已实现 |
| 四行压缩器 | 已实现，带单元测试 |
| 版式计算与绘制指令 | 已实现，三屏预览已出图 |
| 状态机与静音逻辑 | 已实现，带测试 |
| Agent 提示词与工具定义 | 已实现 |
| 1bpp 帧缓冲与局刷差异计算 | 已实现，带像素级测试 |
| 子集字模（GB2312 一级 + ASCII） | 已生成，12/24px 全量、48px 由 24px 放大 |
| 字模渲染 | 已实现，真字模四屏渲染已出图 |
| ESP-IDF 工程与 NOTE4 板级 | 已写，含按键 / 电源锁存 / RTC |
| 屏驱动对接 | 待放入官方组件后补 5 行 TODO |
| 涂鸦云接入（DP） | 未开始 |
| 语音链路 | 未开始 |
| 小程序配置面板 | 未开始 |

---

## 许可

MIT，见 [LICENSE](LICENSE)。
