#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 电脑侧数据桥（USB-Serial-JTAG + UDP 双向通道，JSON 行协议） */
void bridge_rx_task(void *arg);

void udp_rx_start(void);
void udp_send_cmd(const char *payload, int len); /* 通过 Wi-Fi UDP 向电脑发送命令 */
void bridge_handle_line(const char *line);       /* 解析一行 JSON 并刷 UI */
void bridge_send_cmd(const char *cmd);           /* 板 → 电脑 控制命令（USB+UDP双发） */
void bridge_send_raw(const char *json_line);     /* 板 → 电脑 原始JSON行（USB+UDP双发） */
uint32_t bridge_last_rx_age_ms(void);            /* 最近一次收到桥数据距今毫秒数 */
void bridge_sd_init(void);                       /* 挂载并探测 TF 卡 */
const char *bridge_sd_summary(void);             /* 返回 TF 卡状态摘要 */
bool bridge_sd_is_mounted(void);                 /* TF 卡是否已挂载 */
bool bridge_sd_refresh(void);                    /* 重新探测/刷新 TF 卡状态 */

#ifdef __cplusplus
}
#endif
