# 烧录指南 · NOTE4 黑白 DevKit

这块板子是 **ESP32-S3 N16R8**，4.2 英寸 400×300 黑白墨水屏，驱动芯片 **SSD2683**。
它出厂装的是厂商演示固件（你看到的待办功能就是它），可以刷成自己的——官方提供了 MIT 许可的屏驱动参考工程。

**刷之前先做一件事：完整备份 16MB Flash。** 这是唯一能变回原样的退路。

---

## 0. 先确认是哪个型号

| | NOTE4 黑白 | NOTE4C 四色 |
|---|---|---|
| 屏幕 | 黑白，刷新快，支持局部刷新 | 黑/白/红/黄，整屏刷一次 10 秒以上 |
| 固件 | **本项目只支持这个** | 与本项目完全不通用 |

看屏幕就能分辨。如果屏上能显示红色、黄色，那就是 NOTE4C，**本指南不适用**。

## 1. 备份原厂固件（五步，别跳）

macOS 下端口名形如 `/dev/cu.usbmodem1101`：

```bash
# 装 esptool（任意一个 python 环境都行）
python3 -m pip install --upgrade esptool

# 看一眼端口
ls /dev/cu.usb*

# 完整读回 16MB（0x1000000 字节），大约 1-2 分钟
esptool.py --chip esp32s3 -p /dev/cu.usbmodem1101 -b 460800 \
    read_flash 0x0 0x1000000 note4-factory-backup.bin

# 算个校验值存着，以后确认这份文件没被改过
shasum -a 256 note4-factory-backup.bin
```

文件约 16MB，请存到网盘或另一台机器。**这份文件丢了，就没有原厂固件了。**

装不上 esptool 就在临时虚拟环境里装，别动系统 python：

```bash
python3 -m venv ~/.venvs/esptool && ~/.venvs/esptool/bin/pip install esptool
~/.venvs/esptool/bin/esptool.py --chip esp32s3 -p /dev/cu.usbmodem1101 \
    read_flash 0x0 0x1000000 note4-factory-backup.bin
```

## 2. 装 ESP-IDF

参考工程要求 **ESP-IDF 5.4 或更高**。装完在终端里激活：

```bash
. ~/esp/esp-idf/export.sh
idf.py --version
```

## 3. 把屏驱动组件放进来

官方参考工程（MIT）：<https://github.com/itopinion/zectrix-note4-epd-demo>

```bash
git clone https://github.com/itopinion/zectrix-note4-epd-demo.git /tmp/note4-epd

# 只拷组件，不拷它的 demo 应用
cp -R /tmp/note4-epd/components/zectrix_epd \
      firmware/esp-idf/components/zectrix_epd
```

拷完打开 `firmware/esp-idf/main/note4_board.c`，把 `note4_epd_refresh()` 里那段 `TODO` 补掉：
组件的头文件里能查到整屏 1bpp、局刷 1bpp 两个刷新入口，把 15000 字节的帧（0 = 黑）
和 `(x, y, w, h)` 传给它们就行。这一步大约 5 分钟。

> 不拷组件也能编译通过：固件会正常跑、串口打日志，只是屏不亮。
> 这样设计是为了让你先验证工具链和主循环，再处理屏。

## 4. 编译

```bash
cd firmware/esp-idf
idf.py set-target esp32s3
idf.py build
```

第一次编译会下载 ESP-IDF 的组件和工具链，几分钟到十几分钟。

## 5. 让板子进入下载模式

大多数情况插上 USB 就能直接烧。如果工具提示找不到串口或连不上：

1. 按住正面圆形按键（GPIO0，就是那个语音/确认键）不松
2. 用针按一下左侧的 RESET 小孔
3. 松开圆键
4. 重新执行烧录命令

USB 线必须支持数据传输——只充电的线能亮灯但不会出现串口。

## 6. 烧录

```bash
idf.py -p /dev/cu.usbmodem1101 flash monitor
```

烧录会依次写 bootloader（0x0）、分区表（0x8000）、应用（0x20000）。
默认 460800 波特率；线长或不稳时降到 115200：

```bash
idf.py -p /dev/cu.usbmodem1101 -b 115200 flash
```

退出串口监视：`Ctrl + ]`。

**屏上应该看到**：左上角时间（24 小时制）、右上日期、一行今日节点、四个灯位（实心圆 / 空心圆 / 叉 / 问号 + 名称 + 数字），底下一行「按住正面键 · 问一句」。

第一次开机注意两件事：

- 墨水屏**断电后会一直保留最后一幅画面**，这不是死机。想确认程序在跑，看串口日志里的 `局刷` 或 `全刷`。
- 时间来自板载 PCF8563。如果串口打「RTC 掉过电」，屏上会显示 00:00，需要接云端校时（下一步）。

## 7. 恢复原厂固件

```bash
esptool.py --chip esp32s3 -p /dev/cu.usbmodem1101 -b 460800 \
    write_flash 0x0 note4-factory-backup.bin
```

写回后按一下 RESET，就回到你买来时的样子。

---

## 常见问题

| 现象 | 原因 | 处理 |
|---|---|---|
| 找不到 `/dev/cu.usb*` | 线只充电，或没进下载模式 | 换数据线；按第 5 步手动进下载 |
| 烧录卡在 `Connecting...` | 串口被占用 / 没进下载模式 | 关掉串口监视器；手动进下载模式 |
| 烧完白屏或花屏 | 屏驱动组件没接上，或型号是 NOTE4C | 看串口是否有 `EPD 就绪`；核对型号 |
| 屏不动 | 局刷基准没建立 | 断电重启，让程序先做一次全刷 |
| 开机几秒就断电 | 电源锁存 GPIO17 没保持 | 本工程已在初始化时拉高；自写固件别忘了这一步 |
| 时间不走 | RTC 没电或没校时 | 换电池，或接云端校时 |

## 接到涂鸦云（下一步）

比赛硬性要求「基于 TuyaOpen 且成功连接并调用平台服务」。这一版只做到设备端本地闭环，
云侧还要三件事：

1. 在涂鸦 IoT 平台建产品，定义 DP：四个灯位的状态/数值/单位、`alarm_lamp`、`note`
2. 拿到 PID、UUID、AuthKey（TuyaOpen 与 TuyaOS 的授权码不通用）
3. 在工程里引入涂鸦的云端组件，把 `collector` 上报的数据写进 DP，设备订阅后填进 `board_model_t`

`collector/` 已经把数据算好了，格式见 `collector/README.md`。
