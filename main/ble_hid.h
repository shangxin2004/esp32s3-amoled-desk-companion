#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化 NimBLE + esp_hid 蓝牙 HID 键盘并开始广播（在 Wi-Fi 与显示之后调用）
 */
void ble_hid_start(void);

/**
 * @brief BLE HID 是否已建立加密连接（可发送按键报告）
 */
bool ble_hid_is_connected(void);

/**
 * @brief 是否正在执行解锁按键序列
 */
bool ble_hid_is_busy(void);

/**
 * @brief NVS 中是否已配置解锁 PIN
 */
bool ble_hid_has_pin(void);

/**
 * @brief 设置或清除解锁 PIN（保存到 NVS）；传入 NULL 或空串表示清除；长度需 4~16 位可见 ASCII
 */
esp_err_t ble_hid_set_pin(const char *pin);

/**
 * @brief 异步触发解锁序列（Space 唤醒锁屏 -> 900ms -> 逐位输入 PIN）
 */
bool ble_hid_trigger_unlock(void);

/**
 * @brief 异步发送 Win+L 锁定电脑（数据桥断线时兜底）
 */
bool ble_hid_send_win_l(void);

/**
 * @brief 异步发送 Win+Shift+S 触发系统截图
 */
void ble_hid_send_screenshot(void);

/**
 * @brief 清除所有已配对的 BLE 绑定信息并重新广播
 */
void ble_hid_clear_bonds(void);

/**
 * @brief 同步 AXP2101 电池电量百分比到 BLE 电池服务 (0~100)
 */
void ble_hid_set_battery(int pct);

#ifdef __cplusplus
}
#endif
