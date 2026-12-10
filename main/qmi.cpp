/* QMI8658 加速度计读重力 → 屏幕四象限自动旋转（CO5300 0x36 MADCTL 旋转 + 触摸映射同步变换）
 * 内存设计：不用独立任务，挂 LVGL lv_timer
 * 旋转时直接调用 bsp_display_rotation_set 发送 0x36 MADCTL 命令，并同步更新 esp_lcd_touch 参数！
 */
#include "qmi.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch.h"
#include "driver/i2c_master.h"
#include "bridge_rx.h"
#include "ui.h"

extern "C" esp_lcd_touch_handle_t bsp_get_touch_handle(void);

#define QMI_ADDR_A   0x6B   /* SA0 接地，固定 0x6B（无 0x6C） */
#define QMI_ADDR_B   0x6B
#define QMI_WHO_AM_I 0x00
#define QMI_CTRL1    0x02   /* bit6 ADDR_AI=1, bit5 BE=0 小端 */
#define QMI_CTRL2    0x03   /* bit7=aST 禁自检! bit[6:4]=aFS, bit[3:0]=aODR */
#define QMI_CTRL7    0x08   /* bit0 = aEN 使能加速度计 */
#define QMI_AX_L     0x35   /* 0x35..0x3A: AX_L/H, AY_L/H, AZ_L/H */

static const char *TAG = "qmi";

static lv_display_t *s_disp = NULL;
static lv_timer_t *s_qmi_timer = NULL;
static bool s_qmi_low_power = false;
static lv_display_rotation_t s_cur = LV_DISPLAY_ROTATION_0;
static lv_display_rotation_t s_candidate = LV_DISPLAY_ROTATION_0;
static int s_stable = 0;
#define QMI_ROTATE_ENABLE 1   /* 四象限重力转屏 + 触摸映射同步 */

static i2c_master_dev_handle_t s_dev = NULL;

/* 重力向量 → 旋转档位（2026-11-28 实机四方向校准）：
 * 1. 正向 (0°)         : ay >  0.65 -> LV_DISPLAY_ROTATION_0
 * 2. 向右转 90° (90°)  : ax < -0.65 -> LV_DISPLAY_ROTATION_90
 * 3. 180° (180°)  : ay < -0.65 -> LV_DISPLAY_ROTATION_180
 * 4. 向左转 90° (270°) : ax >  0.65 -> LV_DISPLAY_ROTATION_270
 */
static lv_display_rotation_t orient_guess(float ax, float ay, float az)
{
    if (fabsf(az) > 0.75f && fabsf(ax) < 0.35f && fabsf(ay) < 0.35f) {
        return s_cur;   /* 平放：重力在 Z 轴，不转 */
    }
    if (ay > 0.65f)  return LV_DISPLAY_ROTATION_0;     /* 0° 正向：+Y */
    if (ax < -0.65f) return LV_DISPLAY_ROTATION_90;    /* 右转 90°：-X */
    if (ay < -0.65f) return LV_DISPLAY_ROTATION_180;   /* 180°：-Y */
    if (ax > 0.65f)  return LV_DISPLAY_ROTATION_270;   /* 左转 90°：+X */
    return s_cur;
}

/* MADCTL 旋转 + 触摸映射同步（按 2026-11-28 实机四步旋转 1:1 锁定）：
 * - ROTATION_0   (0° 正向,   ay >  0.65) -> MADCTL 0xA0 (BSP_DISPLAY_ROTATE_270), touch(swap=1, mx=0, my=1)
 * - ROTATION_90  (右转 90°,  ax < -0.65) -> MADCTL 0x00 (BSP_DISPLAY_ROTATE_0),   touch(swap=0, mx=0, my=0)
 * - ROTATION_180 (180°,      ay < -0.65) -> MADCTL 0x60 (BSP_DISPLAY_ROTATE_90),  touch(swap=1, mx=1, my=0)
 * - ROTATION_270 (左转 90°,  ax >  0.65) -> MADCTL 0xC0 (BSP_DISPLAY_ROTATE_180), touch(swap=0, mx=1, my=1)
 */
static void apply_hw_rotation(lv_display_rotation_t rot)
{
    esp_lcd_touch_handle_t tp = bsp_get_touch_handle();
    bsp_display_rotation_t hw_rot = BSP_DISPLAY_ROTATE_270; /* 0xA0 */
    bool swap_xy = true;
    bool mirror_x = false;
    bool mirror_y = true;

    switch (rot) {
    case LV_DISPLAY_ROTATION_0:
        hw_rot   = BSP_DISPLAY_ROTATE_270; /* MADCTL = 0xA0（0° 正立） */
        swap_xy  = true;
        mirror_x = false;
        mirror_y = true;
        break;
    case LV_DISPLAY_ROTATION_90:
        hw_rot   = BSP_DISPLAY_ROTATE_180; /* MADCTL = 0xC0（右转 90°，实测补 180°） */
        swap_xy  = false;
        mirror_x = true;
        mirror_y = true;
        break;
    case LV_DISPLAY_ROTATION_180:
        hw_rot   = BSP_DISPLAY_ROTATE_90;  /* MADCTL = 0x60（180°） */
        swap_xy  = true;
        mirror_x = true;
        mirror_y = false;
        break;
    case LV_DISPLAY_ROTATION_270:
        hw_rot   = BSP_DISPLAY_ROTATE_0;   /* MADCTL = 0x00（左转 90°，实测补 180°） */
        swap_xy  = false;
        mirror_x = false;
        mirror_y = false;
        break;
    default:
        break;
    }

    /* 1. 向 CO5300 发送 0x36 (MADCTL) 旋转命令 */
    bsp_display_rotation_set(hw_rot);

    /* 2. 同步切换 CST9217 触摸映射 */
    if (tp != NULL) {
        esp_lcd_touch_set_swap_xy(tp, swap_xy);
        esp_lcd_touch_set_mirror_x(tp, mirror_x);
        esp_lcd_touch_set_mirror_y(tp, mirror_y);
    }

    /* 3. 全屏重刷，使新 MADCTL 扫描方向立即刷新到整屏 GRAM */
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
}

static void qmi_stage(int stage, int a, int st, int who)
{
    /* 阶段遥测走 UDP：stage 0=等总线 1=add_device 2=who读 3=找到 97=定时器已挂 */
    char msg[96];
    snprintf(msg, sizeof(msg),
             "{\"cmd\":\"qmierr\",\"stage\":%d,\"addr\":%d,\"st\":%d,\"who\":%d}",
             stage, a, st, who);
    udp_send_cmd(msg, strlen(msg));
}

static volatile bool s_pend_fd_dirty = false;
static volatile bool s_pend_fd_val = false;
static volatile bool s_pend_rot_dirty = false;
static volatile lv_display_rotation_t s_pend_rot_val = LV_DISPLAY_ROTATION_0;

static void qmi_task(void *arg)
{
    (void)arg;
    int init_done = 0;
    int probe_n = 0;
    int s_fd_cnt = 0;
    int s_fu_cnt = 0;
    bool s_is_facedown = false;

    while (1) {
        if (!init_done) {
            i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
            if (bus == NULL) {
                if ((++probe_n % 8) == 1) qmi_stage(0, 0, 0, probe_n);
                vTaskDelay(pdMS_TO_TICKS(400));
                continue;
            }

            probe_n++;
            uint8_t addr = ((probe_n % 2) == 0) ? QMI_ADDR_A : QMI_ADDR_B;

            if (s_dev == NULL) {
                i2c_device_config_t dev_cfg = {
                    .dev_addr_length = I2C_ADDR_BIT_LEN_7,
                    .device_address = addr,
                    .scl_speed_hz = 400000,
                };
                esp_err_t add_err = i2c_master_bus_add_device(bus, &dev_cfg, &s_dev);
                if (add_err != ESP_OK) {
                    s_dev = NULL;
                    qmi_stage(1, (int)addr, (int)add_err, 0);
                    vTaskDelay(pdMS_TO_TICKS(400));
                    continue;
                }
            }

            uint8_t reg = QMI_WHO_AM_I, who = 0;
            esp_err_t err = i2c_master_transmit_receive(s_dev, &reg, 1, &who, 1, 100);
            qmi_stage(2, (int)addr, (int)err, (int)who);
            if (err != ESP_OK || who == 0x00 || who == 0xFF) {
                i2c_master_bus_rm_device(s_dev);
                s_dev = NULL;
                vTaskDelay(pdMS_TO_TICKS(400));
                continue;
            }

            uint8_t c1[2] = { QMI_CTRL1, 0x40 };
            i2c_master_transmit(s_dev, c1, 2, 100);
            uint8_t c2[2] = { QMI_CTRL2, 0x25 };
            i2c_master_transmit(s_dev, c2, 2, 100);
            uint8_t c7[2] = { QMI_CTRL7, 0x01 };
            i2c_master_transmit(s_dev, c7, 2, 100);
            vTaskDelay(pdMS_TO_TICKS(30));
            qmi_stage(3, (int)addr, 0, (int)who);
            ESP_LOGI(TAG, "QMI8658 found at 0x%02x", addr);
            init_done = 1;
            continue;
        }

        uint8_t r = QMI_AX_L;
        uint8_t d[6];
        if (i2c_master_transmit_receive(s_dev, &r, 1, d, 6, 100) == ESP_OK) {
            float ax = (int16_t)(d[0] | (d[1] << 8)) / 4096.0f;
            float ay = (int16_t)(d[2] | (d[3] << 8)) / 4096.0f;
            float az = (int16_t)(d[4] | (d[5] << 8)) / 4096.0f;

            if (az < -0.80f && fabsf(ax) < 0.35f && fabsf(ay) < 0.35f) {
                s_fu_cnt = 0;
                if (++s_fd_cnt >= 2 && !s_is_facedown) {
                    s_is_facedown = true;
                    ESP_LOGI(TAG, "face-down sleep (az=%.2f)", az);
                    s_pend_fd_val = true;
                    s_pend_fd_dirty = true;
                }
            } else if (az > -0.45f) {
                s_fd_cnt = 0;
                if (++s_fu_cnt >= 2 && s_is_facedown) {
                    s_is_facedown = false;
                    ESP_LOGI(TAG, "face-up wake (az=%.2f)", az);
                    s_pend_fd_val = false;
                    s_pend_fd_dirty = true;
                }
            } else {
                s_fd_cnt = 0;
                s_fu_cnt = 0;
            }

#if QMI_ROTATE_ENABLE
            if (!s_qmi_low_power) {
                lv_display_rotation_t want = orient_guess(ax, ay, az);
                if (want == s_candidate) {
                    if (++s_stable >= 2 && want != s_cur) {
                        s_cur = want;
                        s_stable = 0;
                        s_pend_rot_val = want;
                        s_pend_rot_dirty = true;
                    }
                } else {
                    s_candidate = want;
                    s_stable = 0;
                }
            }
#endif
        }

        vTaskDelay(pdMS_TO_TICKS(s_qmi_low_power ? 1000 : 400));
    }
}

static void qmi_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (s_pend_fd_dirty) {
        s_pend_fd_dirty = false;
        ui_set_facedown(s_pend_fd_val);
    }
#if QMI_ROTATE_ENABLE
    if (s_pend_rot_dirty) {
        s_pend_rot_dirty = false;
        lv_display_rotation_t rot = s_pend_rot_val;
        apply_hw_rotation(rot);
        char rmsg[64];
        snprintf(rmsg, sizeof(rmsg), "{\"cmd\":\"qmirot\",\"rot\":%d}\n", (int)rot);
        udp_send_cmd(rmsg, strlen(rmsg));
    }
#endif
}

extern "C" void qmi_set_low_power(bool low_power)
{
    s_qmi_low_power = low_power;
}

void qmi_start(lv_display_t *disp)
{
    s_disp = disp;
    xTaskCreate(qmi_task, "qmi", 3072, NULL, 3, NULL);
    bsp_display_lock(-1);
    s_qmi_timer = lv_timer_create(qmi_timer_cb, 150, NULL);
    bsp_display_unlock();
    qmi_stage(97, 0, 0, 0);
}
