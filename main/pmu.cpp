/* AXP2101 电池读取：挂在 BSP 的 I2C 总线上（GPIO14/15，地址 0x34）
 * 参考 Waveshare 官方例程 01_AXP2101 的寄存器回调接法
 */
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/time.h>

#define XPOWERS_CHIP_AXP2101
#include "XPowersLib.h"

#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "bsp/esp-bsp.h"
#include "ble_hid.h"

#include "pmu.h"
#include "bridge_rx.h"
#include "ui.h"

extern "C" void pmu_start(void);

static const char *TAG = "AXP2101";

static XPowersPMU PMU;
static i2c_master_dev_handle_t pmu_dev_handle = NULL;
static i2c_master_dev_handle_t rtc_dev_handle = NULL;
static volatile bool s_pmu_low_power = false;

extern "C" void pmu_set_low_power(bool low_power)
{
    s_pmu_low_power = low_power;
}

#define PMU_I2C_ADDRESS 0x34
#define PCF85063_ADDR   0x51
#define I2C_MASTER_TIMEOUT_MS 100

static inline uint8_t bcd2bin(uint8_t v) { return (uint8_t)((v & 0x0F) + ((v >> 4) * 10)); }
static inline uint8_t bin2bcd(int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

extern "C" bool rtc_read_time(struct tm *out)
{
    if (!rtc_dev_handle || !out) return false;
    uint8_t reg = 0x04;
    uint8_t buf[7] = {0};
    if (i2c_master_transmit_receive(rtc_dev_handle, &reg, 1, buf, 7, I2C_MASTER_TIMEOUT_MS) != ESP_OK) {
        return false;
    }
    int sec  = bcd2bin(buf[0] & 0x7F);
    int min  = bcd2bin(buf[1] & 0x7F);
    int hour = bcd2bin(buf[2] & 0x3F);
    int mday = bcd2bin(buf[3] & 0x3F);
    int wday = buf[4] & 0x07;
    int mon  = bcd2bin(buf[5] & 0x1F);
    int year = 2000 + bcd2bin(buf[6]);
    if (year < 2024 || year > 2099 || mon < 1 || mon > 12 || mday < 1 || mday > 31 ||
        hour < 0 || hour > 23 || min < 0 || min > 59 || sec < 0 || sec > 59) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->tm_sec  = sec;
    out->tm_min  = min;
    out->tm_hour = hour;
    out->tm_mday = mday;
    out->tm_mon  = mon - 1;
    out->tm_year = year - 1900;
    out->tm_wday = wday;
    return true;
}

extern "C" bool rtc_write_time(const struct tm *in)
{
    if (!rtc_dev_handle || !in) return false;
    int year = in->tm_year + 1900;
    if (year < 2000 || year > 2099) return false;
    uint8_t buf[8] = {
        0x04,
        (uint8_t)(bin2bcd(in->tm_sec) & 0x7F),
        bin2bcd(in->tm_min),
        bin2bcd(in->tm_hour),
        bin2bcd(in->tm_mday),
        (uint8_t)(in->tm_wday & 0x07),
        bin2bcd(in->tm_mon + 1),
        bin2bcd(year - 2000),
    };
    return i2c_master_transmit(rtc_dev_handle, buf, sizeof(buf), I2C_MASTER_TIMEOUT_MS) == ESP_OK;
}

static int pmu_register_read(uint8_t devAddr, uint8_t regAddr, uint8_t *data, uint8_t len)
{
    esp_err_t ret = i2c_master_transmit_receive(pmu_dev_handle, &regAddr, 1,
                                                data, len, I2C_MASTER_TIMEOUT_MS);
    return ret == ESP_OK ? 0 : -1;
}

static int pmu_register_write_byte(uint8_t devAddr, uint8_t regAddr, uint8_t *data, uint8_t len)
{
    uint8_t buffer[16];
    if (len + 1 > sizeof(buffer)) return -1;
    buffer[0] = regAddr;
    memcpy(&buffer[1], data, len);
    esp_err_t ret = i2c_master_transmit(pmu_dev_handle, buffer, len + 1, I2C_MASTER_TIMEOUT_MS);
    return ret == ESP_OK ? 0 : -1;
}

static void pmu_task(void *arg)
{
    (void)arg;
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << GPIO_NUM_18) | (1ULL << GPIO_NUM_0),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_conf);

    int g18_stable = gpio_get_level(GPIO_NUM_18);
    int g18_raw_prev = g18_stable;
    int g18_debounce = 0;
    bool g18_pressed = (g18_stable == 0);
    int64_t g18_press_ms = 0;
    bool g18_long_fired = false;
    int g18_click_cnt = 0;
    int64_t g18_release_ms = 0;

    int g0_prev = gpio_get_level(GPIO_NUM_0);
    bool prev_chg = false;

    int64_t start_ms = esp_timer_get_time() / 1000;
    int64_t last_irq_ms = start_ms;
    int64_t last_bat_chk_ms = start_ms - 2000;
    int64_t last_bat_push_ms = start_ms - 10000;
    int64_t last_hb_chk_ms = start_ms;
    uint32_t last_hb = 0;
    int stall_sec = 0;

    while (1) {
        int64_t now_ms = esp_timer_get_time() / 1000;
        bool lp = s_pmu_low_power;

        /* 1) GPIO 18 (Key3 用户键)：40ms 消抖 + 单击/双击/长按 */
        int raw18 = gpio_get_level(GPIO_NUM_18);
        if (raw18 != g18_raw_prev) {
            g18_raw_prev = raw18;
            g18_debounce = 0;
        } else if (raw18 != g18_stable) {
            g18_debounce++;
            if (g18_debounce >= 2) {
                g18_stable = raw18;
                if (g18_stable == 0 && !g18_pressed) {
                    g18_pressed = true;
                    g18_press_ms = now_ms;
                    g18_long_fired = false;
                } else if (g18_stable == 1 && g18_pressed) {
                    g18_pressed = false;
                    if (!g18_long_fired) {
                        if (g18_click_cnt == 0) {
                            g18_click_cnt = 1;
                            g18_release_ms = now_ms;
                        } else {
                            g18_click_cnt = 0;
                            ESP_LOGI(TAG, "KEY: GPIO18_DOUBLE -> mute");
                            bridge_send_cmd("mute");
                        }
                    }
                }
            }
        }
        if (g18_pressed && !g18_long_fired && (now_ms - g18_press_ms) >= 700) {
            g18_long_fired = true;
            g18_click_cnt = 0;
            ESP_LOGI(TAG, "KEY: GPIO18_LONG -> wifi_switch");
            ui_btn_wifi_switch();
        }
        if (g18_click_cnt == 1 && (now_ms - g18_release_ms) >= 300) {
            g18_click_cnt = 0;
            ESP_LOGI(TAG, "KEY: GPIO18_SINGLE -> next_page");
            ui_btn_next_page();
        }

        /* 2) GPIO 0 (BOOT 键)：仅串口日志标识 */
        int g0 = gpio_get_level(GPIO_NUM_0);
        if (g0 != g0_prev) {
            g0_prev = g0;
            if (g0 == 0) ESP_LOGI(TAG, "KEY: GPIO0_BOOT");
        }

        /* 3) AXP2101 PWR 键（亮屏 100ms / 息屏 150ms 轮询一次中断标志） */
        int64_t irq_interval = lp ? 150 : 100;
        if ((now_ms - last_irq_ms) >= irq_interval) {
            last_irq_ms = now_ms;
            uint64_t irq = PMU.getIrqStatus();
            if (irq != 0) {
                if (PMU.isPekeyShortPressIrq()) {
                    ESP_LOGI(TAG, "KEY: PWR_SHORT");
                    ui_btn_pwr_short();
                }
                if (PMU.isPekeyLongPressIrq()) {
                    ESP_LOGI(TAG, "KEY: PWR_LONG");
                }
                PMU.clearIrqStatus();
            }
        }

        /* 4) 检测充电插拔变化与电量 UI 刷新（亮屏 500ms/5s，息屏 2s/10s） */
        int64_t bat_chk_interval = lp ? 2000 : 500;
        int64_t bat_push_interval = lp ? 10000 : 5000;
        if ((now_ms - last_bat_chk_ms) >= bat_chk_interval) {
            last_bat_chk_ms = now_ms;
            bool vbus = PMU.isVbusIn();
            bool chg_now = PMU.isCharging() || vbus;
            if (chg_now != prev_chg || (now_ms - last_bat_push_ms) >= bat_push_interval) {
                prev_chg = chg_now;
                last_bat_push_ms = now_ms;
                int pct = PMU.getBatteryPercent();
                if (pct < 0 || pct > 100) {
                    /* 没插电池（纯 USB 供电）：显示 USB 状态 */
                    ui_set_battery(vbus ? 100 : -1, vbus);
                    ble_hid_set_battery(100);
                } else {
                    ui_set_battery(pct, chg_now);
                    ble_hid_set_battery(pct);
                }
            }
        }

        /* 5) 每 1 秒巡检 LVGL 心跳（启动 15 秒后生效）：若连续 12 秒停跳自动软重启自愈 */
        if ((now_ms - start_ms) >= 15000 && (now_ms - last_hb_chk_ms) >= 1000) {
            last_hb_chk_ms = now_ms;
            uint32_t hb = ui_get_heartbeat();
            if (hb == last_hb) {
                if (++stall_sec >= 12) {
                    ESP_LOGE(TAG, "LVGL heartbeat stalled for 12s (hb=%lu), restarting...", (unsigned long)hb);
                    vTaskDelay(pdMS_TO_TICKS(100));
                    esp_restart();
                }
            } else {
                last_hb = hb;
                stall_sec = 0;
            }
        }

        uint32_t delay_ms = (lp && !g18_pressed && g18_click_cnt == 0 && raw18 == g18_stable) ? 50 : 20;
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
    }
}

extern "C" void pmu_start(void)
{
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (bus == NULL) {
        ESP_LOGE(TAG, "BSP I2C bus not ready");
        return;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = PMU_I2C_ADDRESS,
        .scl_speed_hz = 400000,
    };
    if (i2c_master_bus_add_device(bus, &dev_cfg, &pmu_dev_handle) != ESP_OK) {
        ESP_LOGE(TAG, "add PMU device failed");
        return;
    }

    if (!PMU.begin(PMU_I2C_ADDRESS, pmu_register_read, pmu_register_write_byte)) {
        ESP_LOGE(TAG, "PMU begin failed");
        return;
    }

    PMU.enableBattVoltageMeasure();
    PMU.enableVbusVoltageMeasure();
    PMU.enableSystemVoltageMeasure();
    PMU.disableTSPinMeasure();
    PMU.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    PMU.enableIRQ(XPOWERS_AXP2101_PKEY_SHORT_IRQ | XPOWERS_AXP2101_PKEY_LONG_IRQ);
    PMU.clearIrqStatus();

    ESP_LOGI(TAG, "PMU ready, battery %d%%", PMU.getBatteryPercent());

    i2c_device_config_t rtc_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = PCF85063_ADDR,
        .scl_speed_hz = 400000,
    };
    if (i2c_master_bus_add_device(bus, &rtc_cfg, &rtc_dev_handle) == ESP_OK) {
        setenv("TZ", "CST-8", 1);
        tzset();
        struct tm rt;
        if (rtc_read_time(&rt)) {
            time_t epoch = mktime(&rt);
            if (epoch > 1700000000L) {
                struct timeval tv = { .tv_sec = epoch, .tv_usec = 0 };
                settimeofday(&tv, NULL);
                char hhmm[8];
                snprintf(hhmm, sizeof(hhmm), "%02d:%02d", rt.tm_hour, rt.tm_min);
                ui_set_time(hhmm, false);
                ESP_LOGI(TAG, "PCF85063 RTC restored: %04d-%02d-%02d %02d:%02d:%02d",
                         rt.tm_year + 1900, rt.tm_mon + 1, rt.tm_mday,
                         rt.tm_hour, rt.tm_min, rt.tm_sec);
            }
        } else {
            ESP_LOGI(TAG, "PCF85063 ready (waiting for time sync)");
        }
    }

    xTaskCreate(pmu_task, "pmu", 4096, NULL, 4, NULL);
}
