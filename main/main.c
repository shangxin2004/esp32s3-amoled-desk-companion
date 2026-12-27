#include "bsp/esp-bsp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_pm.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "ui.h"
#include "screen_shot.h"
#include "bridge_rx.h"
#include "pmu.h"
#include "wifi.h"
#include "qmi.h"
#include "ble_hid.h"
#include "bemfa.h"

void app_main(void)
{
    esp_pm_config_t pm_cfg = {
        .max_freq_mhz = 240,
        .min_freq_mhz = 80,
        .light_sleep_enable = false,
    };
    esp_err_t pm_err = esp_pm_configure(&pm_cfg);
    if (pm_err != ESP_OK) {
        ESP_LOGW("main", "esp_pm_configure failed: %d", (int)pm_err);
    }

    /* 优先初始化显示面板与 LVGL 缓冲，确保内部 DMA RAM 优先分配给 LCD GDMA 双缓冲 */
    bsp_display_cfg_t cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = ESP_LV_ADAPTER_ROTATE_0,
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE,
        .touch_flags = {
            .swap_xy = 1,
            .mirror_x = 0,
            .mirror_y = 1,
        },
    };
    /* 内部 RAM 优化后已有 ~135KB 空余，将 LVGL 任务栈提到 12KB，绑 CPU1、最大延迟 5ms */
    cfg.lv_adapter_cfg.task_stack_size = 12 * 1024;
    cfg.lv_adapter_cfg.task_core_id = 1;
    cfg.lv_adapter_cfg.task_priority = 8;
    cfg.lv_adapter_cfg.task_min_delay_ms = 1;
    cfg.lv_adapter_cfg.task_max_delay_ms = 5;
    lv_display_t *disp = bsp_display_start_with_config(&cfg);

    /* 挂载内置 SPIFFS 分区（/spiffs），供不插 TF 卡时加载默认中文字库 */
    esp_vfs_spiffs_conf_t spiffs_cfg = {
        .base_path = "/spiffs",
        .partition_label = "storage",
        .max_files = 4,
        .format_if_mount_failed = true,
    };
    esp_err_t spiffs_err = esp_vfs_spiffs_register(&spiffs_cfg);
    if (spiffs_err != ESP_OK) {
        ESP_LOGW("main", "SPIFFS mount failed: %s", esp_err_to_name(spiffs_err));
    }

    bsp_display_lock(-1);
    ui_init();
    ui_try_load_sd_font();
    bsp_display_unlock();

    wifi_start();
    screen_shot_init(disp);

    pmu_start();
    udp_rx_start();          /* 先开 UDP：qmi 的遥测走本通道 */
    qmi_start(disp);   // 陀螺仪旋转已开
    ble_hid_start();   /* BLE HID 键盘：用于锁屏后无线解锁电脑 */
    bemfa_start();     /* 巴法云 MQTT：接入米家 App 远程控制 */
    xTaskCreate(bridge_rx_task, "bridge_rx", 6144, NULL, 5, NULL);
}
