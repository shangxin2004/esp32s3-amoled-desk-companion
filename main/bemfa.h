#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 启动巴法云 (Bemfa) MQTT 客户端后台任务（等待 Wi-Fi 就绪后自动连接）
 */
void bemfa_start(void);

/**
 * @brief 设置或清除巴法云 PrivateID（持久化到 NVS），并立即触发重连/断开
 */
esp_err_t bemfa_set_uid(const char *uid);

/**
 * @brief 是否已配置有效的巴法云 PrivateID
 */
bool bemfa_has_uid(void);

/**
 * @brief 当前是否已连接到巴法云 MQTT 服务器
 */
bool bemfa_is_connected(void);

/**
 * @brief 通知巴法云同步屏幕开关与亮度状态（由 UI 在状态变化时调用）
 */
void bemfa_notify_screen_changed(bool on, int brightness_pct);

/**
 * @brief 通知巴法云当前电池电量百分比 (0..100)
 */
void bemfa_notify_battery(int pct);

/**
 * @brief 通知巴法云电脑锁屏状态变化 (同步 pclock006 开关状态)
 */
void bemfa_notify_pc_locked(bool locked);

#ifdef __cplusplus
}
#endif
