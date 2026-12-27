#pragma once

#include "lvgl.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t  acc;            /* 1=主项, 2=次项 */
    int32_t  rem;            /* 剩余积分 */
    int32_t  days;           /* 距离到期天数 */
} wb_exp_t;

typedef struct {
    bool     valid;
    char     title[24];      /* 卡片标题 */
    int32_t  v;              /* 主进度/主数值，-1=未提供 */
    int32_t  v2;             /* 副进度/副数值，-1=未提供 */
    char     sub[32];        /* 副文本 */
    char     tag[24];        /* 状态标签 */
} ui_slot_t;

/* 电脑侧数据桥推来的数据包，bridge_rx 填充后调 ui_update_data */
typedef struct {
    char     time_str[8];    /* "17:41"，来自电脑 */
    char     date_str[20];   /* "11-29 周日"，来自电脑 */
    ui_slot_t slot1;         /* 通用指标槽 1（s1） */
    ui_slot_t slot2;         /* 通用指标槽 2（s2） */
    int32_t  wb1_points;     /* 旧版兼容：槽位 2 主数值，-1 = 未知 */
    int32_t  wb2_points;     /* 旧版兼容：槽位 2 副数值，-1 = 未知 */
    wb_exp_t wb_exp[3];      /* 旧版兼容：临期提醒（最多3条） */
    uint8_t  wb_exp_cnt;
    int32_t  agy_5h;         /* 旧版兼容：槽位 1 主进度%，-1 = 未知 */
    int32_t  agy_wk;         /* 旧版兼容：槽位 1 副进度%，-1 = 未知 */
    int64_t  agy_5h_reset;   /* 旧版兼容：主进度重置时间戳(秒)，-1 = 未知 */
    int64_t  agy_wk_reset;   /* 旧版兼容：副进度重置时间戳(秒)，-1 = 未知 */
    int8_t   vpn_on;         /* VPN 状态：-1=未知，0=未连接，1=已连接 */
    int32_t  vpn_ms;         /* Google 延迟 ms，-1 = 未知 */
    bool     task_xianyu;    /* 扩展布尔标志 1 */
    bool     task_oa;        /* 扩展布尔标志 2 */
    char     pc_mode[24];    /* 电脑电源模式，如"安静模式" */
    float    pc_power_w;     /* 整机功率 W */
    bool     pc_mon_off;     /* 电脑显示器熄屏状态 */
    int8_t   pc_muted;       /* 电脑静音状态：-1=未知 0=未静音 1=已静音 */
    int8_t   pc_locked;      /* 电脑锁屏状态：-1=未知 0=未锁 1=已锁 */
    int8_t   pc_vol;         /* 电脑系统音量：-1=未知 0..100 */
} ui_data_t;

typedef struct {
    uint8_t level;           /* 0=info, 1=ok, 2=err */
    char    title[40];
    char    text[96];
    int64_t ts;
} ui_note_t;

typedef struct {
    uint8_t state;           /* 0=无会话, 1=播放, 2=暂停 */
    char    title[80];
    char    artist[64];
    int32_t pos;             /* 当前进度(秒) */
    int32_t dur;             /* 总时长(秒) */
} ui_media_t;

#define UI_DEV_MAX 4
typedef enum {
    UI_DEV_BT = 0,
    UI_DEV_USB = 1,
    UI_DEV_MON = 2,
    UI_DEV_AUDIO = 3,
} ui_dev_type_t;

typedef struct {
    char    name[36];        /* 设备名（UTF-8） */
    uint8_t type;            /* ui_dev_type_t */
    int8_t  battery;         /* 0..100，-1=无电量 */
} ui_dev_item_t;

typedef struct {
    uint8_t       cnt;
    ui_dev_item_t items[UI_DEV_MAX];
} ui_devs_t;

void ui_init(void);
void ui_update_data(const ui_data_t *d);
void ui_push_note(const ui_note_t *n);
void ui_update_media(const ui_media_t *m);
void ui_update_devices(const ui_devs_t *devs);
void ui_set_battery(int pct, bool charging);   /* 板载 AXP2101 */
void ui_set_wifi(bool connected);              /* Wi-Fi 状态 */
void ui_set_ble_hid(bool connected);           /* BLE HID 键盘连接状态 */
void ui_refresh_lock_btn(void);                /* 刷新锁定/解锁按钮外观 */
void ui_set_time(const char *hhmm, bool from_ntp); /* 时间；NTP 优先于桥 */
void ui_show_ip(const char *text);                 /* DEBUG：调试文本写模式卡片 */
void ui_photo_refresh(void);
void ui_try_load_sd_font(void);                    /* 挂载 TF 卡后尝试加载外置兜底字库 */
void ui_btn_pwr_short(void);                       /* PWR 短按：息屏 / 亮屏 */
void ui_btn_next_page(void);                       /* 自定义键单击：切换下一页（循环） */
void ui_btn_wifi_switch(void);                     /* 自定义键长按：切换 Wi-Fi */
void ui_set_facedown(bool down);                   /* QMI8658 扣放息屏 / 翻起亮屏 */
void ui_remote_set_screen(bool on, int brightness_pct); /* 远程(如巴法云/米家)控制亮息屏与亮度 */
void ui_remote_get_screen_state(bool *on, int *brightness_pct);
void ui_remote_push_note(const ui_note_t *n);          /* 跨线程无锁投递灵动岛提醒 */
uint32_t ui_get_heartbeat(void);                   /* LVGL 主线程 50ms 心跳计数（供独立看门狗监测死锁） */
void ui_shot_select_view(const char *view);        /* 截图辅助：切换目标页面/面板并唤醒屏幕 */

#ifdef __cplusplus
}
#endif
