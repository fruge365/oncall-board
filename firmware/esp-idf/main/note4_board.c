/*
 * note4_board.c — NOTE4 板级实现
 *
 * 分两部分：
 *   1. 按键、电源锁存、RTC —— 只用 ESP-IDF 的公开驱动，函数名稳定，直接写。
 *   2. 屏驱动 —— 依赖 NOTE4 官方参考工程里的 zectrix_epd 组件。
 *      这里不猜它的函数名：组件存在时按已确认的四个生命周期函数接入，
 *      刷新入口按组件头文件接入：整屏 1bpp / 局刷 1bpp，两者同步返回。
 */

#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_log.h"

#include "note4_board.h"

static const char *TAG = "note4";

/* ---------- 引脚 ---------- */
#define PIN_EPD_PWR 6
#define PIN_EPD_BUSY 8
#define PIN_EPD_RST 9
#define PIN_EPD_DC 10
#define PIN_EPD_CS 11
#define PIN_EPD_SCK 12
#define PIN_EPD_MOSI 13
#define PIN_POWER_HOLD 17
#define PIN_KEY_CONFIRM 0
#define PIN_KEY_DOWN 18
#define PIN_KEY_UP 39
#define PIN_I2C_SDA 47
#define PIN_I2C_SCL 48
#define PCF8563_ADDR 0x51

#define I2C_PORT I2C_NUM_0

static bool s_i2c_ready = false;

/* ---------- 电源锁存 ---------- */

void note4_power_hold(bool on)
{
    /* 电池供电时这颗脚是整机的生命线：拉低即断电，所以初始化后立刻拉高 */
    gpio_set_level(PIN_POWER_HOLD, on ? 1 : 0);
}

/* ---------- 按键 ---------- */

static void keys_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << PIN_KEY_CONFIRM) | (1ULL << PIN_KEY_DOWN) |
                        (1ULL << PIN_KEY_UP),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
}

note4_key_t note4_key_poll(void)
{
    /* 三个键都是低有效 */
    if (gpio_get_level(PIN_KEY_CONFIRM) == 0) {
        return KEY_CONFIRM;
    }
    if (gpio_get_level(PIN_KEY_UP) == 0) {
        return KEY_UP;
    }
    if (gpio_get_level(PIN_KEY_DOWN) == 0) {
        return KEY_DOWN;
    }
    return KEY_NONE;
}

/* ---------- RTC（PCF8563） ---------- */

static int i2c_init_once(void)
{
    if (s_i2c_ready) {
        return 0;
    }
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = PIN_I2C_SDA,
        .scl_io_num = PIN_I2C_SCL,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = 100000,
    };
    if (i2c_param_config(I2C_PORT, &conf) != ESP_OK) {
        return -1;
    }
    if (i2c_driver_install(I2C_PORT, I2C_MODE_MASTER, 0, 0, 0) != ESP_OK) {
        return -1;
    }
    s_i2c_ready = true;
    return 0;
}

static uint8_t bcd2bin(uint8_t v)
{
    return (uint8_t)((v >> 4) * 10 + (v & 0x0F));
}

note4_time_t note4_rtc_read(void)
{
    note4_time_t t = {0};
    uint8_t reg = 0x02; /* 秒 */
    uint8_t buf[7] = {0};

    if (i2c_init_once() != 0) {
        return t;
    }

    esp_err_t err = i2c_master_write_read_device(I2C_PORT, PCF8563_ADDR, &reg, 1, buf,
                                                sizeof(buf), pdMS_TO_TICKS(100));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "读 PCF8563 失败: %s", esp_err_to_name(err));
        return t;
    }

    uint8_t sec = buf[0] & 0x7F;
    /* bit7 是 VL（电压低标志），置位说明掉过电，时间不可信 */
    if (buf[0] & 0x80) {
        ESP_LOGW(TAG, "RTC 掉电标志置位，时间需要重新设置");
        return t;
    }

    t.hour = bcd2bin(buf[2] & 0x3F);
    t.minute = bcd2bin(buf[1] & 0x7F);
    t.day = bcd2bin(buf[3] & 0x3F);
    t.weekday = buf[4] & 0x07;
    t.month = bcd2bin(buf[5] & 0x1F);
    t.valid = (t.hour < 24 && t.minute < 60 && t.month >= 1 && t.month <= 12 &&
               t.day >= 1 && t.day <= 31 && sec < 60);
    return t;
}

/* ---------- 屏 ---------- */

#include "epd_frame.h"

#if __has_include("zectrix_epd.h")
#include "zectrix_epd.h"
#define NOTE4_HAVE_EPD 1
static zectrix_epd_handle_t s_epd = NULL;
static bool s_epd_on = false;
#else
#define NOTE4_HAVE_EPD 0
#endif

bool note4_epd_ready(void)
{
    return NOTE4_HAVE_EPD != 0;
}

int note4_epd_refresh(const uint8_t *frame_1bpp, int full,
                      int x, int y, int w, int h)
{
#if NOTE4_HAVE_EPD
    /* 局刷要的是紧密位图，最大也就是整帧大小，静态放着别占栈 */
    static uint8_t s_crop[ZECTRIX_EPD_1BPP_FRAME_BYTES];
    static bool s_full_done = false;

    if (s_epd == NULL || frame_1bpp == NULL) {
        return -1;
    }

    if (full) {
        if (zectrix_epd_power_on(s_epd) != ESP_OK) {
            ESP_LOGE(TAG, "屏上电失败");
            return -1;
        }
        esp_err_t err = zectrix_epd_refresh_full_1bpp(
            s_epd, frame_1bpp, ZECTRIX_EPD_1BPP_FRAME_BYTES);
        zectrix_epd_power_off(s_epd);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "全刷失败: %s", esp_err_to_name(err));
            return -1;
        }
        s_full_done = true;
        return 0;
    }

    /*
     * 局刷必须建立在一次成功的全刷之上：SSD2683 内部要有一份基准，
     * 否则局刷出来的是残影或整块花屏。没刷过就先补一次全刷。
     */
    if (!s_full_done) {
        return note4_epd_refresh(frame_1bpp, 1, 0, 0, 0, 0);
    }

    int n = epd_frame_crop(frame_1bpp, x, y, w, h, s_crop, (int)sizeof s_crop);
    if (n < 0) {
        ESP_LOGW(TAG, "局刷区域非法: %d,%d %dx%d", x, y, w, h);
        return -1;
    }

    zectrix_epd_rect_t rect = {
        .x = x, .y = y, .width = w, .height = h,
    };
    if (zectrix_epd_power_on(s_epd) != ESP_OK) {
        ESP_LOGE(TAG, "屏上电失败");
        return -1;
    }
    esp_err_t err = zectrix_epd_refresh_partial_1bpp(
        s_epd, &rect, s_crop, (size_t)n);
    zectrix_epd_power_off(s_epd);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "局刷失败: %s", esp_err_to_name(err));
        /* 局刷坏了就把基准作废，下一轮退回全刷 */
        s_full_done = false;
        return -1;
    }
    return 0;
#else
    (void)frame_1bpp;
    (void)full;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    return -1;
#endif
}

int note4_board_init(void)
{
    /* 电源锁存最先拉高：晚一步就可能因为按键导致整机掉电 */
    gpio_config_t hold = {
        .pin_bit_mask = (1ULL << PIN_POWER_HOLD),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&hold);
    note4_power_hold(true);

    keys_init();

#if NOTE4_HAVE_EPD
    zectrix_epd_config_t cfg;
    zectrix_epd_get_default_config(&cfg);
    if (zectrix_epd_new(&cfg, &s_epd) != ESP_OK) {
        ESP_LOGE(TAG, "EPD 初始化失败");
        s_epd = NULL;
        return -1;
    }
    ESP_LOGI(TAG, "EPD 就绪：400x300 SSD2683");
#else
    ESP_LOGW(TAG, "未找到 zectrix_epd 组件：只出日志不刷屏。"
                  "把官方参考工程的 components/zectrix_epd 拷到本项目再编译。");
#endif
    return 0;
}
