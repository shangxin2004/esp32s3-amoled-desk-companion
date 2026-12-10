#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <stdbool.h>
#include <stdint.h>

/* Wi-Fi 连接 + SNTP 时间同步 */
void wifi_start(void);
EventGroupHandle_t wifi_get_events(void);   /* bit0=已连接 bit1=已获取IP */
bool wifi_get_info(char *ssid, char *ip, int8_t *rssi);  /* 快捷面板网络信息 */
void wifi_reconnect(void);                  /* 断开并重连 */
void wifi_load_sd_list(void);               /* 从 /sdcard/wifi.txt 读取多热点配置 */
const char *wifi_switch_next(void);         /* 手动切换到下一个 Wi-Fi */
int wifi_ap_count(void);                    /* 当前已配置的 Wi-Fi 数量 */
void wifi_set_power_save(bool enable);      /* 拔线息屏省电：MIN_MODEM / NONE */
