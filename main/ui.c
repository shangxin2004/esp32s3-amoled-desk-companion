/* phone-ui: Bento × Watch Ultra 精修优化版（LVGL 9，零阴影/零半透明/垂直渐变 60FPS）
 * 适配 Waveshare ESP32-S3-Touch-AMOLED-2.16（可视区 472×466 + 四角物理圆角避让）
 */
#include "ui.h"
#include "wallpaper_homeview.h"
#include "bsp/esp-bsp.h"
#include "bridge_rx.h"
#include "wifi.h"
#include "ble_hid.h"
#include "qmi.h"
#include "pmu.h"
#include "bemfa.h"
#include "esp_pm.h"
#include "esp_heap_caps.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include <ctype.h>

extern const lv_font_t cn_16;
extern const lv_font_t cn_24;
extern const lv_font_t gb2312_16;

#define SCREEN_W      480
#define SCREEN_H      480
#define VIS_W         472
#define VIS_H         466

/* HomeView Pro8 烟熏毛玻璃暗底色板（搭配 PSRAM 沙丘蓝壁纸 + 零渐变实色描边优化） */
#define COL_BG         0x07101E
#define COL_CARD_TOP   0x101C2E
#define COL_CARD_BOT   0x101C2E
#define COL_BORDER     0x3D5A80
#define COL_SURFACE_2  0x18253A
#define COL_BTN_TOP    0x1B2A40
#define COL_BTN_BOT    0x121D30
#define COL_TEXT       0xF8FAFC
#define COL_MUTED      0x9BB0CA
#define COL_DIM        0x627794
#define COL_ACCENT     0x38BDF8
#define COL_AMBER      0xF59E0B
#define COL_GREEN      0x34D399
#define COL_RED        0xFB7185
#define COL_TRACK      0x263854

/* 情境暗底渐变色对 */
#define TINT_BLUE_T    0x122A48
#define TINT_BLUE_B    0x101E33
#define TINT_BLUE_BD   0x4B88CC
#define TINT_RED_T     0x361622
#define TINT_RED_B     0x21111A
#define TINT_RED_BD    0xB84E68
#define TINT_GREEN_T   0x102D24
#define TINT_GREEN_B   0x0E1F1C
#define TINT_GREEN_BD  0x3AA882
#define TINT_AMBER_T   0x362612
#define TINT_AMBER_B   0x211910
#define TINT_AMBER_BD  0xC99038

static lv_font_t s_font_16;
static lv_font_t s_font_24;
static lv_font_t *s_sd_font = NULL;

#define F_CN     (&s_font_16)
#define F_CN_24  (&s_font_24)
#define F_NUM_12 (&lv_font_montserrat_12)
#define F_NUM_16 (&lv_font_montserrat_16)
#define F_NUM_20 (&lv_font_montserrat_20)
#define F_NUM_22 (&lv_font_montserrat_22)
#define F_NUM_24 (&lv_font_montserrat_24)
#define F_NUM_28 (&lv_font_montserrat_28)
#define F_NUM_32 (&lv_font_montserrat_32)

/* ---- 动态更新的控件 ---- */
static lv_obj_t *lbl_time;
static lv_obj_t *lbl_offline;
static lv_obj_t *lbl_wb_total;
static lv_obj_t *lbl_wb1;
static lv_obj_t *lbl_wb2;
static lv_obj_t *bar_wb1;
static lv_obj_t *bar_wb2;
static lv_obj_t *exp_footer;
static lv_obj_t *lbl_home_exp;
static lv_obj_t *lbl_home_exp_arr;
static lv_obj_t *lbl_agy_5h;
static lv_obj_t *lbl_agy_wk;
static lv_obj_t *pill_agy_5h;
static lv_obj_t *pill_agy_wk;
static lv_obj_t *lbl_s1_title;
static lv_obj_t *lbl_s1_title2;
static lv_obj_t *lbl_s2_title;
static lv_obj_t *lbl_s2_sub1;
static lv_obj_t *lbl_s2_sub2;
static lv_obj_t *lbl_agy_5h_sub;
static lv_obj_t *lbl_agy_wk_sub;
static lv_obj_t *lbl_agy_5h_st;
static lv_obj_t *lbl_agy_wk_st;
static lv_obj_t *arc_agy_5h;
static lv_obj_t *arc_agy_wk;
static int32_t s_agy_5h_pct = -1;
static int32_t s_agy_wk_pct = -1;
static int64_t s_agy_5h_reset = -1;
static int64_t s_agy_wk_reset = -1;
static bool    s_slot1_custom = false;
static char    s_slot1_title[24] = "指标 1";
static char    s_slot2_title[24] = "指标 2";
static char    s_last_mode_str[24] = "--";

static lv_obj_t *card_pc;
static lv_obj_t *pill_pc_mode;
static lv_obj_t *lbl_mode;
static lv_obj_t *lbl_power;
static lv_obj_t *bar_pwr[4];

static lv_obj_t *card_vpn;
static lv_obj_t *pill_vpn_st;
static lv_obj_t *lbl_vpn_state;
static lv_obj_t *lbl_vpn_ms;
static lv_obj_t *bar_vpn[4];

static lv_obj_t *dot_bridge;
static lv_obj_t *lbl_bat_icon;
static lv_obj_t *lbl_bat_pct;
static lv_obj_t *lbl_wifi;
static lv_obj_t *btn_q_wifi;
static lv_obj_t *lbl_q_wifi_sub;
static lv_obj_t *btn_q_mode;
static lv_obj_t *lbl_q_mode_ic;
static lv_obj_t *lbl_q_mode_sub;
static lv_obj_t *btn_q_mute;
static lv_obj_t *lbl_q_mute_sub;
static lv_obj_t *lbl_bri_pct;
static lv_obj_t *s_bri_slider;
static lv_obj_t *dot_notice;
static lv_obj_t *lbl_notice;
static lv_obj_t *lbl_netinfo;
static lv_obj_t *btn_q_tf;

static bool s_ntp_synced = false;
static bool s_has_bridge_date = false;
static bool s_aod = false;
static bool s_aod_pwr_lock = false;
static bool s_facedown_aod = false;
static bool s_charging = false;
static uint8_t s_idle_stage = 0;        /* 0=正常, 1=半暗15%, 2=纯黑漂移AOD */
static bool s_pc_mon_off = false;
static bool s_pc_muted = false;
static bool s_pc_locked = false;
static int  s_pc_vol = 50;
static bool s_ble_hid_connected = false;
static bool s_unlock_confirm = false;
static bool s_lock_long_handled = false;
static uint32_t s_unlock_confirm_deadline = 0;
static uint32_t s_unlocking_until = 0;
static bool s_bridge_online = false;
static bool s_bridge_auto_slept = false;
static int s_brightness = 100;
static lv_obj_t *aod_cover;
static lv_obj_t *s_burn_aod_cover;
static lv_obj_t *lbl_burn_aod_time;
static lv_obj_t *s_vol_slider;
static lv_obj_t *lbl_vol_pct;
static lv_obj_t *btn_shot;
static lv_obj_t *ic_box_shot, *ic_shot, *lbl_shot_title, *lbl_shot_sub;
static uint32_t s_last_vol_send_ms = 0;
static int s_last_vol_send_val = -1;
static uint32_t s_last_shift_ms = 0;
static uint8_t s_shift_idx = 0;
static uint32_t s_last_aod_move_ms = 0;
static esp_pm_lock_handle_t s_cpu_max_lock = NULL;
static bool s_cpu_max_held = false;
static uint32_t s_last_bri_hw_ms = 0;
static int s_last_bri_hw_val = -1;
static uint32_t s_last_cmd_ms = 0;
static char s_last_sync_hhmm[8] = "";
static bool s_has_synced_once = false;
static uint32_t s_dev_st_cols[UI_DEV_MAX] = { COL_MUTED, COL_MUTED, COL_MUTED, COL_MUTED };

/* 4 页布局：0 我的设备 / 1 TF相框 / 2 主仪表盘 / 3 电脑控制台 */
static lv_obj_t *pgs[4];
static lv_obj_t *pg_dots[4];
static lv_obj_t *s_pages = NULL;
static int s_cur_page = 2;
static bool s_recentering = false;

/* 第 0 页：我的设备（电脑已连接外设） */
static lv_obj_t *pill_dev_cnt;
static lv_obj_t *lbl_dev_cnt;
static lv_obj_t *card_dev[UI_DEV_MAX];
static lv_obj_t *box_dev_ic[UI_DEV_MAX];
static lv_obj_t *lbl_dev_ic[UI_DEV_MAX];
static lv_obj_t *lbl_dev_name[UI_DEV_MAX];
static lv_obj_t *lbl_dev_sub[UI_DEV_MAX];
static lv_obj_t *pill_dev_st[UI_DEV_MAX];
static lv_obj_t *lbl_dev_st[UI_DEV_MAX];
static lv_obj_t *bar_dev_bat[UI_DEV_MAX];
static lv_obj_t *card_dev_empty;

/* 第 3 页：电脑控制台 */
static lv_obj_t *lbl_bigclock, *lbl_date;
static lv_obj_t *pill_ble, *lbl_ble;
static lv_obj_t *btn_mode, *ic_box_mode, *ic_mode, *lbl_mode_title, *lbl_mode_sub;
static lv_obj_t *btn_mute, *ic_box_mute, *ic_mute, *lbl_mute_title, *lbl_mute_sub;
static lv_obj_t *btn_mon,  *ic_box_mon,  *ic_mon,  *lbl_mon_btn,    *lbl_mon_sub;
static lv_obj_t *btn_lock, *ic_box_lock, *ic_lock, *lbl_lock_title, *lbl_lock_sub;

/* ---- 正在播放卡片 + 状态栏小音符 ---- */
static uint8_t s_media_state = 0;
static int32_t s_media_pos = 0;
static int32_t s_media_dur = 0;
static uint32_t s_media_rx_tick = 0;
static char s_media_title[80] = "";
static char s_media_artist[64] = "";
static lv_obj_t *media_card = NULL;
static lv_obj_t *media_art = NULL;
static lv_obj_t *lbl_media_ti = NULL;
static lv_obj_t *lbl_media_ar = NULL;
static lv_obj_t *bar_media = NULL;
static lv_obj_t *lbl_media_tm = NULL;
static lv_obj_t *lbl_media_dur = NULL;
static lv_obj_t *lbl_media_play_ic = NULL;
static lv_obj_t *btn_bar_media = NULL;
static lv_obj_t *lbl_bar_media_txt = NULL;

/* 后台页实时摘要 */
static lv_obj_t *rec_cards[4];
static lv_obj_t *lbl_rec_badge[4];
static lv_obj_t *lbl_rec_sub[4];

/* ---- TF 卡相框（416×336 等比完整缩放，零裁切，PSRAM 缓冲） ---- */
#define PHOTO_W 416
#define PHOTO_H 336
#define PHOTO_BYTES (PHOTO_W * PHOTO_H * 2)
#define PHOTO_MAX 32
static uint8_t *s_photo_buf = NULL;
static lv_image_dsc_t s_photo_dsc = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565,
        .w = PHOTO_W,
        .h = PHOTO_H,
        .stride = PHOTO_W * 2,
    },
    .data_size = PHOTO_BYTES,
    .data = NULL,
};
static char (*s_photo_names)[64] = NULL;
static int s_photo_cnt = 0;
static int s_photo_idx = 0;
static uint8_t *s_bmp_row_buf = NULL;
static lv_obj_t *photo_img;
static lv_obj_t *photo_empty_card;
static lv_obj_t *lbl_photo_name;
static lv_obj_t *lbl_photo_badge;

/* ---- 面板 ---- */
static lv_obj_t *quick_backdrop;
static lv_obj_t *quick_panel;
static lv_obj_t *recents_backdrop;
static lv_obj_t *recents_panel;

/* ---- 灵动岛提醒 + 最近 5 条历史 ---- */
#define NOTE_Q_CAP   8
#define NOTE_HIST_CAP 5
static ui_note_t s_note_q[NOTE_Q_CAP];
static int s_note_q_head = 0, s_note_q_tail = 0, s_note_q_cnt = 0;
static ui_note_t s_note_hist[NOTE_HIST_CAP];
static int s_note_hist_cnt = 0;
static int s_unread_notes = 0;
static bool s_island_active = false;
static bool s_island_woke_aod = false;
static lv_obj_t *dot_unread = NULL;
static lv_obj_t *island_box = NULL;
static lv_obj_t *island_dot = NULL;
static lv_obj_t *island_title = NULL;
static lv_obj_t *island_age = NULL;
static lv_obj_t *island_body = NULL;
static lv_obj_t *island_prog = NULL;
static lv_timer_t *s_island_timer = NULL;
static lv_obj_t *note_hist_overlay = NULL;
static lv_obj_t *note_hist_lbls[NOTE_HIST_CAP];
static lv_obj_t *note_hist_dots[NOTE_HIST_CAP];
static void note_hist_open(void);

/* ---- 离线 TF 卡浏览器 ---- */
#define SD_MAX_ITEMS 32
static lv_obj_t *sd_overlay;
static lv_obj_t *sd_lbl_path;
static lv_obj_t *sd_lbl_info;
static lv_obj_t *sd_list;
static lv_obj_t *sd_viewer;
static lv_obj_t *sd_lbl_viewer;
static char s_sd_path[256] = "/sdcard";
static bool s_sd_in_viewer = false;
typedef struct {
    char name[96];
    bool is_dir;
    uint32_t size;
} sd_item_t;
static sd_item_t *s_sd_items = NULL;
static int s_sd_item_cnt = 0;
static char *s_sd_preview = NULL;
static char *s_full_path = NULL;

static void *psram_alloc_once(void **ptr, size_t sz)
{
    if (!*ptr) *ptr = heap_caps_malloc(sz, MALLOC_CAP_SPIRAM);
    return *ptr;
}

/* ---- 前置声明 ---- */
static void quick_panel_open(void);
static void recents_open(void);
static void quick_panel_close_anim(void);
static void recents_close_anim(void);
static void sd_browser_open(void);
static void quick_tf_cb(lv_event_t *e);
static void recents_tf_cb(lv_event_t *e);
static void bar_touch_cb(lv_event_t *e);
static void jump_card_cb(lv_event_t *e);
static void recents_aod_cb(lv_event_t *e);
static void panel_swipe_close_cb(lv_event_t *e);
static void vol_slider_cb(lv_event_t *e);
static void aod_set(bool on, bool pwr_lock);
static void carousel_recenter(int center_idx);

/* ================= 基础构建原语（垂直微渐变 + 零阴影 + 全不透明） ================= */

static void card_set_tint(lv_obj_t *obj, uint32_t top_c, uint32_t bot_c, uint32_t bd_c)
{
    (void)bot_c;
    if (!obj) return;
    lv_color_t new_bg = lv_color_hex(top_c);
    lv_color_t new_bd = lv_color_hex(bd_c);
    lv_color_t cur_bg = lv_obj_get_style_bg_color(obj, 0);
    lv_color_t cur_bd = lv_obj_get_style_border_color(obj, 0);
    if (lv_color_eq(cur_bg, new_bg) && lv_color_eq(cur_bd, new_bd)) {
        return;
    }
    lv_obj_set_style_bg_color(obj, new_bg, 0);
    lv_obj_set_style_bg_grad_dir(obj, LV_GRAD_DIR_NONE, 0);
    lv_obj_set_style_border_color(obj, new_bd, 0);
    lv_obj_set_style_border_opa(obj, LV_OPA_COVER, 0);
    /* 半透明卡片局部刷新在 CO5300 2px 对齐下可能出现左边缘 1px 黑线，变色时整屏重绘 1 帧消除残影 */
    lv_obj_t *scr = lv_screen_active();
    if (scr) lv_obj_invalidate(scr);
}

static lv_obj_t *make_card(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                           lv_coord_t w, lv_coord_t h)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, w, h);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD_TOP), 0);
    lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_NONE, 0);
    lv_obj_set_style_bg_opa(card, 178, 0);
    lv_obj_set_style_radius(card, 24, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_border_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    return card;
}

static lv_obj_t *make_press_btn(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                                lv_coord_t w, lv_coord_t h, uint32_t bg)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(b, 195, 0);
    lv_obj_set_style_radius(b, 18, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_border_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(0x7FB3F0), LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x243A59), LV_STATE_PRESSED);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_ext_click_area(b, 4);
    return b;
}

static lv_obj_t *make_label(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                            const char *text, const lv_font_t *font,
                            uint32_t color)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_obj_set_pos(lbl, x, y);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, font, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(color), 0);
    return lbl;
}

static lv_obj_t *make_dot(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, uint32_t color)
{
    lv_obj_t *dot = lv_obj_create(parent);
    lv_obj_remove_style_all(dot);
    lv_obj_set_pos(dot, x, y);
    lv_obj_set_size(dot, 8, 8);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    return dot;
}

static lv_obj_t *make_pill(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                           lv_coord_t w, lv_coord_t h, uint32_t bg, lv_coord_t r)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_remove_style_all(p);
    lv_obj_set_pos(p, x, y);
    lv_obj_set_size(p, w, h);
    lv_obj_set_style_bg_color(p, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(p, r, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return p;
}

static lv_obj_t *make_arc_gauge(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                                lv_coord_t size, uint32_t color)
{
    lv_obj_t *arc = lv_arc_create(parent);
    lv_obj_set_pos(arc, x, y);
    lv_obj_set_size(arc, size, size);
    lv_arc_set_rotation(arc, 0);
    lv_arc_set_bg_angles(arc, 135, 45);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_value(arc, 0);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(arc, 9, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 9, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(COL_TRACK), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(color), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    return arc;
}

static void make_signal_bars(lv_obj_t *parent, lv_coord_t x, lv_coord_t bottom_y, lv_obj_t *out[4])
{
    static const lv_coord_t hs[4] = { 6, 10, 14, 18 };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *b = lv_obj_create(parent);
        lv_obj_remove_style_all(b);
        lv_obj_set_pos(b, x + i * 7, bottom_y - hs[i]);
        lv_obj_set_size(b, 4, hs[i]);
        lv_obj_set_style_radius(b, 2, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x262632), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE);
        out[i] = b;
    }
}

static void set_signal_bars(lv_obj_t *bars[4], int lit_cnt, uint32_t col)
{
    for (int i = 0; i < 4; i++) {
        if (!bars[i]) continue;
        lv_obj_set_style_bg_color(bars[i], lv_color_hex(i < lit_cnt ? col : 0x262632), 0);
    }
}

static void label_set_if_changed(lv_obj_t *lbl, const char *text)
{
    if (lbl == NULL || text == NULL) return;
    if (strcmp(lv_label_get_text(lbl), text) != 0) {
        lv_label_set_text(lbl, text);
    }
}

static void quota_set(lv_obj_t *lbl, lv_obj_t *arc, lv_obj_t *st_lbl,
                      int32_t pct, uint32_t base_col, const char *ok_txt)
{
    if (pct < 0) {
        label_set_if_changed(lbl, "--");
        if (arc) {
            lv_arc_set_value(arc, 0);
            lv_obj_set_style_arc_color(arc, lv_color_hex(base_col), LV_PART_INDICATOR);
        }
        if (st_lbl) {
            label_set_if_changed(st_lbl, "--");
            lv_obj_set_style_text_color(st_lbl, lv_color_hex(COL_MUTED), 0);
        }
        return;
    }
    if (pct > 100) pct = 100;
    char buf[16];
    snprintf(buf, sizeof(buf), "%ld%%", (long)pct);
    label_set_if_changed(lbl, buf);
    uint32_t c = (pct > 85) ? COL_RED : (pct >= 60 ? COL_AMBER : base_col);
    if (arc) {
        lv_arc_set_value(arc, pct);
        lv_obj_set_style_arc_color(arc, lv_color_hex(c), LV_PART_INDICATOR);
    }
    if (st_lbl) {
        const char *st = (pct > 85) ? "即将耗尽" : (pct >= 60 ? "消耗偏高" : ok_txt);
        uint32_t st_col = (pct > 85) ? 0xFF6B63 : (pct >= 60 ? COL_AMBER : COL_MUTED);
        label_set_if_changed(st_lbl, st);
        lv_obj_set_style_text_color(st_lbl, lv_color_hex(st_col), 0);
    }
}

static void update_page_dots(int active_idx)
{
    for (int i = 0; i < 4; i++) {
        if (!pg_dots[i]) continue;
        bool on = (i == active_idx);
        lv_obj_set_size(pg_dots[i], on ? 18 : 5, 4);
        lv_obj_set_style_bg_color(pg_dots[i], lv_color_hex(on ? COL_AMBER : 0x6F88A8), 0);
        lv_obj_set_style_bg_opa(pg_dots[i], LV_OPA_COVER, 0);
    }
    for (int i = 0; i < 4; i++) {
        if (!rec_cards[i]) continue;
        lv_obj_set_style_border_color(rec_cards[i],
            lv_color_hex(i == active_idx ? COL_AMBER : COL_BORDER), 0);
        lv_obj_set_style_border_opa(rec_cards[i], LV_OPA_COVER, 0);
    }
}

/* 拯救者电源模式配色：情境暗底渐变 + 预混实色胶囊/图标块 */
static void apply_mode_colors(const char *mode_str)
{
    if (!mode_str || !mode_str[0]) return;
    uint32_t top_c = TINT_BLUE_T, bot_c = TINT_BLUE_B, bd_c = TINT_BLUE_BD;
    uint32_t pill_bg = 0x153152, ic_bg = 0x173459, fg = 0x60A5FA, q_bg = COL_ACCENT;
    const char *short_name = "安静";

    if (strstr(mode_str, "野兽") != NULL) {
        top_c = TINT_RED_T; bot_c = TINT_RED_B; bd_c = TINT_RED_BD;
        pill_bg = 0x451A21; ic_bg = 0x3D1920; fg = 0xFF6B63; q_bg = COL_RED;
        short_name = "野兽";
    } else if (strstr(mode_str, "均衡") != NULL) {
        top_c = COL_CARD_TOP; bot_c = COL_CARD_BOT; bd_c = 0x3A3A48;
        pill_bg = 0x2A2A36; ic_bg = 0x2C2C38; fg = COL_TEXT; q_bg = 0x3A3A48;
        short_name = "均衡";
    }

    card_set_tint(card_pc, top_c, bot_c, bd_c);
    if (pill_pc_mode) lv_obj_set_style_bg_color(pill_pc_mode, lv_color_hex(pill_bg), 0);
    if (lbl_mode) {
        label_set_if_changed(lbl_mode, short_name);
        lv_obj_set_style_text_color(lbl_mode, lv_color_hex(fg), 0);
    }

    card_set_tint(btn_mode, top_c, bot_c, bd_c);
    if (ic_box_mode) lv_obj_set_style_bg_color(ic_box_mode, lv_color_hex(ic_bg), 0);
    if (ic_mode) lv_obj_set_style_text_color(ic_mode, lv_color_hex(fg), 0);
    if (lbl_mode_sub) {
        label_set_if_changed(lbl_mode_sub, mode_str);
        lv_obj_set_style_text_color(lbl_mode_sub, lv_color_hex(fg), 0);
    }

    if (btn_q_mode) lv_obj_set_style_bg_color(btn_q_mode, lv_color_hex(q_bg), 0);
    if (lbl_q_mode_ic) lv_obj_set_style_text_color(lbl_q_mode_ic, lv_color_hex(0xFFFFFF), 0);
    if (lbl_q_mode_sub) {
        label_set_if_changed(lbl_q_mode_sub, short_name);
        lv_obj_set_style_text_color(lbl_q_mode_sub, lv_color_hex(fg), 0);
    }
}

static void apply_mute_ui(bool muted)
{
    s_pc_muted = muted;
    if (btn_mute) {
        card_set_tint(btn_mute,
            muted ? TINT_AMBER_T : COL_BTN_TOP,
            muted ? TINT_AMBER_B : COL_BTN_BOT,
            muted ? TINT_AMBER_BD : 0x2A2A36);
    }
    if (ic_box_mute) lv_obj_set_style_bg_color(ic_box_mute, lv_color_hex(muted ? 0x382913 : 0x242430), 0);
    if (ic_mute) {
        label_set_if_changed(ic_mute, muted ? LV_SYMBOL_MUTE : LV_SYMBOL_VOLUME_MAX);
        lv_obj_set_style_text_color(ic_mute, lv_color_hex(muted ? COL_AMBER : COL_TEXT), 0);
    }
    if (lbl_mute_title) {
        label_set_if_changed(lbl_mute_title, "电脑音频");
        lv_obj_set_style_text_color(lbl_mute_title, lv_color_hex(muted ? COL_AMBER : COL_TEXT), 0);
    }
    if (lbl_mute_sub) {
        label_set_if_changed(lbl_mute_sub, muted ? "已静音" : "正常出声");
        lv_obj_set_style_text_color(lbl_mute_sub, lv_color_hex(muted ? 0xFFC266 : COL_MUTED), 0);
    }
    if (btn_q_mute) {
        lv_obj_set_style_bg_color(btn_q_mute, lv_color_hex(muted ? COL_AMBER : 0x21212B), 0);
    }
    if (lbl_q_mute_sub) {
        label_set_if_changed(lbl_q_mute_sub, muted ? "已静音" : "正常");
        lv_obj_set_style_text_color(lbl_q_mute_sub, lv_color_hex(muted ? COL_AMBER : COL_MUTED), 0);
    }
}

static void apply_ble_pill_ui(void)
{
    if (pill_ble) {
        lv_obj_set_style_bg_color(pill_ble,
            lv_color_hex(s_ble_hid_connected ? 0x132E1E : 0x22222C), 0);
    }
    if (lbl_ble) {
        label_set_if_changed(lbl_ble, s_ble_hid_connected ? "BLE 已连" : "BLE 未连");
        lv_obj_set_style_text_color(lbl_ble,
            lv_color_hex(s_ble_hid_connected ? COL_GREEN : COL_MUTED), 0);
    }
}

static void apply_lock_btn_ui(void)
{
    apply_ble_pill_ui();
    if (!btn_lock || !lbl_lock_title || !lbl_lock_sub) return;
    uint32_t now = lv_tick_get();
    bool unlocking = (s_unlocking_until != 0 && (int32_t)(s_unlocking_until - now) > 0);
    if (unlocking) {
        card_set_tint(btn_lock, TINT_GREEN_T, TINT_GREEN_B, COL_GREEN);
        if (ic_box_lock) lv_obj_set_style_bg_color(ic_box_lock, lv_color_hex(0x143624), 0);
        if (ic_lock) {
            label_set_if_changed(ic_lock, LV_SYMBOL_BLUETOOTH);
            lv_obj_set_style_text_color(ic_lock, lv_color_hex(COL_GREEN), 0);
        }
        label_set_if_changed(lbl_lock_title, "解锁中...");
        lv_obj_set_style_text_color(lbl_lock_title, lv_color_hex(COL_GREEN), 0);
        label_set_if_changed(lbl_lock_sub, "蓝牙输入");
        lv_obj_set_style_text_color(lbl_lock_sub, lv_color_hex(COL_GREEN), 0);
        return;
    }
    if (s_unlock_confirm) {
        card_set_tint(btn_lock, TINT_AMBER_T, TINT_AMBER_B, COL_AMBER);
        if (ic_box_lock) lv_obj_set_style_bg_color(ic_box_lock, lv_color_hex(0x382913), 0);
        if (ic_lock) {
            label_set_if_changed(ic_lock, LV_SYMBOL_BLUETOOTH);
            lv_obj_set_style_text_color(ic_lock, lv_color_hex(COL_AMBER), 0);
        }
        label_set_if_changed(lbl_lock_title, "再按解锁");
        lv_obj_set_style_text_color(lbl_lock_title, lv_color_hex(COL_AMBER), 0);
        label_set_if_changed(lbl_lock_sub, "5s 取消");
        lv_obj_set_style_text_color(lbl_lock_sub, lv_color_hex(COL_AMBER), 0);
        return;
    }
    if (s_pc_locked) {
        card_set_tint(btn_lock, TINT_GREEN_T, TINT_GREEN_B, TINT_GREEN_BD);
        if (ic_box_lock) lv_obj_set_style_bg_color(ic_box_lock, lv_color_hex(0x143624), 0);
        if (ic_lock) {
            label_set_if_changed(ic_lock, LV_SYMBOL_BLUETOOTH);
            lv_obj_set_style_text_color(ic_lock, lv_color_hex(COL_GREEN), 0);
        }
        label_set_if_changed(lbl_lock_title, "解锁电脑");
        lv_obj_set_style_text_color(lbl_lock_title, lv_color_hex(COL_GREEN), 0);
        const char *sub = !s_ble_hid_connected ? "蓝牙未连"
                        : (!ble_hid_has_pin() ? "未设PIN" : "点击解锁");
        uint32_t sub_col = (!s_ble_hid_connected || !ble_hid_has_pin()) ? COL_AMBER : COL_MUTED;
        label_set_if_changed(lbl_lock_sub, sub);
        lv_obj_set_style_text_color(lbl_lock_sub, lv_color_hex(sub_col), 0);
    } else {
        card_set_tint(btn_lock, TINT_RED_T, TINT_RED_B, TINT_RED_BD);
        if (ic_box_lock) lv_obj_set_style_bg_color(ic_box_lock, lv_color_hex(0x3D1920), 0);
        if (ic_lock) {
            label_set_if_changed(ic_lock, LV_SYMBOL_POWER);
            lv_obj_set_style_text_color(ic_lock, lv_color_hex(0xFF6B63), 0);
        }
        label_set_if_changed(lbl_lock_title, "锁定电脑");
        lv_obj_set_style_text_color(lbl_lock_title, lv_color_hex(0xFF6B63), 0);
        label_set_if_changed(lbl_lock_sub, s_ble_hid_connected ? "Win+L" : "蓝牙未连");
        lv_obj_set_style_text_color(lbl_lock_sub, lv_color_hex(COL_MUTED), 0);
    }
}

/* ================= 页面构建 ================= */

static lv_obj_t *build_page(lv_obj_t *pages)
{
    lv_obj_t *pg = lv_obj_create(pages);
    lv_obj_set_size(pg, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_opa(pg, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(pg, 0, 0);
    lv_obj_set_style_pad_all(pg, 0, 0);
    lv_obj_clear_flag(pg, LV_OBJ_FLAG_SCROLLABLE);
    return pg;
}

static void build_home_page(lv_obj_t *pg)
{
    /* --- 顶部 Hero 卡：双 270° Watch Ultra 9px 粗环 + 倒计时胶囊（20, 48, 432×134） --- */
    lv_obj_t *hero = make_card(pg, 20, 48, 432, 134);
    lv_obj_set_style_radius(hero, 26, 0);

    arc_agy_5h = make_arc_gauge(hero, 16, 21, 92, COL_ACCENT);
    lbl_agy_5h = make_label(arc_agy_5h, 0, 0, "--", F_NUM_22, COL_TEXT);
    lv_obj_align(lbl_agy_5h, LV_ALIGN_CENTER, 0, -4);
    lv_obj_t *t5h = make_label(arc_agy_5h, 0, 0, "P1", F_NUM_12, COL_MUTED);
    lv_obj_align(t5h, LV_ALIGN_BOTTOM_MID, 0, -6);

    lbl_s1_title = make_label(hero, 118, 26, "指标 1", F_CN, COL_TEXT);
    pill_agy_5h = make_pill(hero, 118, 54, 88, 24, 0x142842, 8);
    lbl_agy_5h_sub = make_label(pill_agy_5h, 6, 4, "主进度", F_CN, 0x8EC5FF);
    lv_obj_set_width(lbl_agy_5h_sub, 76);
    lv_label_set_long_mode(lbl_agy_5h_sub, LV_LABEL_LONG_DOT);
    lbl_agy_5h_st = make_label(hero, 118, 86, "等待数据", F_CN, COL_MUTED);

    lv_obj_t *sep = lv_obj_create(hero);
    lv_obj_remove_style_all(sep);
    lv_obj_set_pos(sep, 216, 26);
    lv_obj_set_size(sep, 1, 82);
    lv_obj_set_style_bg_color(sep, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_bg_opa(sep, LV_OPA_COVER, 0);

    arc_agy_wk = make_arc_gauge(hero, 230, 21, 92, COL_GREEN);
    lbl_agy_wk = make_label(arc_agy_wk, 0, 0, "--", F_NUM_22, COL_TEXT);
    lv_obj_align(lbl_agy_wk, LV_ALIGN_CENTER, 0, -4);
    lv_obj_t *twk = make_label(arc_agy_wk, 0, 0, "P2", F_NUM_12, COL_MUTED);
    lv_obj_align(twk, LV_ALIGN_BOTTOM_MID, 0, -6);

    lbl_s1_title2 = make_label(hero, 332, 26, "次进度", F_CN, COL_TEXT);
    pill_agy_wk = make_pill(hero, 332, 54, 88, 24, 0x132E1E, 8);
    lbl_agy_wk_sub = make_label(pill_agy_wk, 6, 4, "--", F_CN, 0x7CE69B);
    lv_obj_set_width(lbl_agy_wk_sub, 76);
    lv_label_set_long_mode(lbl_agy_wk_sub, LV_LABEL_LONG_DOT);
    lbl_agy_wk_st = make_label(hero, 332, 86, "等待数据", F_CN, COL_MUTED);

    /* --- 左下主卡：通用指标槽 2（兼容旧版双账号积分）（20, 194, 228×224） --- */
    lv_obj_t *c_wb = make_card(pg, 20, 194, 228, 224);
    lbl_s2_title = make_label(c_wb, 18, 14, "指标 2", F_CN, COL_AMBER);
    lbl_wb_total = make_label(c_wb, 130, 14, "--", F_CN, COL_MUTED);
    lv_obj_set_width(lbl_wb_total, 80);
    lv_obj_set_style_text_align(lbl_wb_total, LV_TEXT_ALIGN_RIGHT, 0);

    lbl_s2_sub1 = make_label(c_wb, 18, 56, "主项", F_CN, COL_MUTED);
    lbl_wb1 = make_label(c_wb, 80, 48, "--", F_NUM_28, COL_TEXT);
    lv_obj_set_width(lbl_wb1, 130);
    lv_obj_set_style_text_align(lbl_wb1, LV_TEXT_ALIGN_RIGHT, 0);

    bar_wb1 = lv_bar_create(c_wb);
    lv_obj_set_pos(bar_wb1, 18, 84);
    lv_obj_set_size(bar_wb1, 192, 4);
    lv_bar_set_range(bar_wb1, 0, 100);
    lv_bar_set_value(bar_wb1, 0, LV_ANIM_OFF);
    lv_obj_set_style_radius(bar_wb1, 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar_wb1, lv_color_hex(0x22222C), LV_PART_MAIN);
    lv_obj_set_style_radius(bar_wb1, 2, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(bar_wb1, lv_color_hex(COL_AMBER), LV_PART_INDICATOR);

    lbl_s2_sub2 = make_label(c_wb, 18, 114, "次项", F_CN, COL_MUTED);
    lbl_wb2 = make_label(c_wb, 90, 106, "--", F_NUM_28, COL_TEXT);
    lv_obj_set_width(lbl_wb2, 120);
    lv_obj_set_style_text_align(lbl_wb2, LV_TEXT_ALIGN_RIGHT, 0);

    bar_wb2 = lv_bar_create(c_wb);
    lv_obj_set_pos(bar_wb2, 18, 142);
    lv_obj_set_size(bar_wb2, 192, 4);
    lv_bar_set_range(bar_wb2, 0, 100);
    lv_bar_set_value(bar_wb2, 0, LV_ANIM_OFF);
    lv_obj_set_style_radius(bar_wb2, 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar_wb2, lv_color_hex(0x22222C), LV_PART_MAIN);
    lv_obj_set_style_radius(bar_wb2, 2, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(bar_wb2, lv_color_hex(0x78788A), LV_PART_INDICATOR);

    /* 底部内嵌圆角状态胶囊（避开父卡片 24px 物理圆角） */
    exp_footer = lv_obj_create(c_wb);
    lv_obj_remove_style_all(exp_footer);
    lv_obj_set_pos(exp_footer, 14, 174);
    lv_obj_set_size(exp_footer, 200, 36);
    lv_obj_set_style_bg_color(exp_footer, lv_color_hex(COL_SURFACE_2), 0);
    lv_obj_set_style_bg_opa(exp_footer, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(exp_footer, 12, 0);
    lv_obj_set_style_border_width(exp_footer, 1, 0);
    lv_obj_set_style_border_color(exp_footer, lv_color_hex(COL_BORDER), 0);
    lv_obj_clear_flag(exp_footer, LV_OBJ_FLAG_SCROLLABLE);

    lbl_home_exp = make_label(exp_footer, 12, 9, "等待数据", F_CN, COL_MUTED);
    lv_obj_set_width(lbl_home_exp, 176);
    lv_label_set_long_mode(lbl_home_exp, LV_LABEL_LONG_DOT);
    lbl_home_exp_arr = NULL;

    /* --- 右下上：电脑负载 + 4 格功率柱（260, 194, 192×106） --- */
    card_pc = make_card(pg, 260, 194, 192, 106);
    card_set_tint(card_pc, TINT_BLUE_T, TINT_BLUE_B, TINT_BLUE_BD);
    make_label(card_pc, 16, 14, "电脑负载", F_CN, COL_MUTED);
    pill_pc_mode = make_pill(card_pc, 126, 12, 50, 22, 0x153152, 11);
    lbl_mode = make_label(pill_pc_mode, 0, 0, "--", F_CN, 0x60A5FA);
    lv_obj_center(lbl_mode);

    lbl_power = make_label(card_pc, 16, 56, "-- W", F_NUM_28, COL_TEXT);
    make_signal_bars(card_pc, 148, 86, bar_pwr);

    /* --- 右下下：VPN 链路 + 4 格延迟质量柱（260, 312, 192×106） --- */
    card_vpn = make_card(pg, 260, 312, 192, 106);
    make_label(card_vpn, 16, 14, "VPN 链路", F_CN, COL_MUTED);
    pill_vpn_st = make_pill(card_vpn, 126, 12, 50, 22, 0x22222C, 11);
    lbl_vpn_state = make_label(pill_vpn_st, 0, 0, "--", F_CN, COL_MUTED);
    lv_obj_center(lbl_vpn_state);

    lbl_vpn_ms = make_label(card_vpn, 16, 56, "-- ms", F_NUM_28, COL_TEXT);
    make_signal_bars(card_vpn, 148, 86, bar_vpn);
}

/* ================= 状态栏 / 小白条 ================= */

static void bar_media_click_cb(lv_event_t *e)
{
    (void)e;
    carousel_recenter(3);
}

static void build_status_bar(lv_obj_t *scr)
{
    lv_obj_t *bar = lv_obj_create(scr);
    lv_obj_remove_style_all(bar);
    lv_obj_set_pos(bar, 0, 0);
    lv_obj_set_size(bar, VIS_W, 44);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_add_flag(bar, LV_OBJ_FLAG_CLICKABLE);

    lbl_time = make_label(bar, 44, 11, "--:--", F_NUM_20, COL_TEXT);
    dot_bridge = make_dot(bar, 108, 18, COL_MUTED);
    lv_obj_set_size(dot_bridge, 6, 6);
    lv_obj_clear_flag(dot_bridge, LV_OBJ_FLAG_CLICKABLE);

    dot_unread = make_dot(bar, 120, 18, COL_RED);
    lv_obj_set_size(dot_unread, 6, 6);
    lv_obj_clear_flag(dot_unread, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(dot_unread, LV_OBJ_FLAG_HIDDEN);

    lbl_offline = lv_obj_create(bar);
    lv_obj_remove_style_all(lbl_offline);
    lv_obj_set_pos(lbl_offline, 132, 11);
    lv_obj_set_size(lbl_offline, 44, 20);
    lv_obj_set_style_bg_color(lbl_offline, lv_color_hex(0x261B0D), 0);
    lv_obj_set_style_bg_opa(lbl_offline, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(lbl_offline, 8, 0);
    lv_obj_add_flag(lbl_offline, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(lbl_offline, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *off_t = make_label(lbl_offline, 0, 0, "离线", F_CN, COL_AMBER);
    lv_obj_center(off_t);

    btn_bar_media = lv_obj_create(bar);
    lv_obj_remove_style_all(btn_bar_media);
    lv_obj_set_pos(btn_bar_media, 232, 10);
    lv_obj_set_size(btn_bar_media, 78, 24);
    lv_obj_set_style_bg_color(btn_bar_media, lv_color_hex(0x152236), 0);
    lv_obj_set_style_bg_opa(btn_bar_media, 190, 0);
    lv_obj_set_style_radius(btn_bar_media, 12, 0);
    lv_obj_set_style_border_width(btn_bar_media, 1, 0);
    lv_obj_set_style_border_color(btn_bar_media, lv_color_hex(0x3D5A80), 0);
    lv_obj_set_style_border_opa(btn_bar_media, LV_OPA_COVER, 0);
    lv_obj_clear_flag(btn_bar_media, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(btn_bar_media, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_EVENT_BUBBLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *m_ic = make_label(btn_bar_media, 8, 4, LV_SYMBOL_AUDIO, F_NUM_12, COL_AMBER);
    lv_obj_clear_flag(m_ic, LV_OBJ_FLAG_CLICKABLE);
    lbl_bar_media_txt = make_label(btn_bar_media, 24, 3, "", F_CN, COL_AMBER);
    lv_obj_set_width(lbl_bar_media_txt, 48);
    lv_label_set_long_mode(lbl_bar_media_txt, LV_LABEL_LONG_DOT);
    lv_obj_clear_flag(lbl_bar_media_txt, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(btn_bar_media, 8);
    lv_obj_add_event_cb(btn_bar_media, bar_media_click_cb, LV_EVENT_CLICKED, NULL);

    lbl_wifi = make_label(bar, 320, 13, LV_SYMBOL_WIFI, F_NUM_16, COL_MUTED);
    lbl_bat_icon = make_label(bar, 354, 13, LV_SYMBOL_BATTERY_EMPTY, F_NUM_16, COL_MUTED);
    lbl_bat_pct = make_label(bar, 384, 13, "--", F_NUM_16, COL_MUTED);

    lv_obj_add_event_cb(bar, bar_touch_cb, LV_EVENT_PRESSED, (void *)(intptr_t)1);
    lv_obj_add_event_cb(bar, bar_touch_cb, LV_EVENT_PRESSING, (void *)(intptr_t)1);
    lv_obj_add_event_cb(bar, bar_touch_cb, LV_EVENT_RELEASED, (void *)(intptr_t)1);
    lv_obj_add_event_cb(bar, bar_touch_cb, LV_EVENT_PRESS_LOST, (void *)(intptr_t)1);
}

static void build_home_bar(lv_obj_t *scr)
{
    lv_obj_t *hit = lv_obj_create(scr);
    lv_obj_remove_style_all(hit);
    lv_obj_set_pos(hit, 0, VIS_H - 42);
    lv_obj_set_size(hit, VIS_W, 42);
    lv_obj_clear_flag(hit, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(hit, LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_add_flag(hit, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *dots_row = lv_obj_create(hit);
    lv_obj_remove_style_all(dots_row);
    lv_obj_set_size(dots_row, 84, 10);
    lv_obj_align(dots_row, LV_ALIGN_BOTTOM_MID, 0, -22);
    lv_obj_set_flex_flow(dots_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dots_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(dots_row, 6, 0);
    lv_obj_clear_flag(dots_row, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < 4; i++) {
        pg_dots[i] = lv_obj_create(dots_row);
        lv_obj_remove_style_all(pg_dots[i]);
        lv_obj_set_size(pg_dots[i], i == 2 ? 18 : 5, 4);
        lv_obj_set_style_radius(pg_dots[i], 2, 0);
        lv_obj_set_style_bg_color(pg_dots[i], lv_color_hex(i == 2 ? COL_AMBER : 0x6F88A8), 0);
        lv_obj_set_style_bg_opa(pg_dots[i], LV_OPA_COVER, 0);
        lv_obj_clear_flag(pg_dots[i], LV_OBJ_FLAG_CLICKABLE);
    }

    lv_obj_t *pill = lv_obj_create(hit);
    lv_obj_remove_style_all(pill);
    lv_obj_set_size(pill, 96, 4);
    lv_obj_align(pill, LV_ALIGN_BOTTOM_MID, 0, -9);
    lv_obj_set_style_radius(pill, 2, 0);
    lv_obj_set_style_bg_color(pill, lv_color_hex(0x9FB5D1), 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    lv_obj_clear_flag(pill, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_add_event_cb(hit, bar_touch_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(hit, bar_touch_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(hit, bar_touch_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(hit, bar_touch_cb, LV_EVENT_PRESS_LOST, NULL);
}

/* ================= 手势入口 ================= */
static lv_point_t s_press_pt;
static bool s_gesture_fired = false;

static void bar_touch_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    if (indev == NULL) return;
    bool is_top_bar = ((intptr_t)lv_event_get_user_data(e) != 0);

    if (code == LV_EVENT_PRESSED) {
        lv_indev_get_point(indev, &s_press_pt);
        s_gesture_fired = false;
        return;
    }
    if (s_gesture_fired) return;

    lv_point_t cur;
    lv_indev_get_point(indev, &cur);
    int dx = cur.x - s_press_pt.x;
    int dy = cur.y - s_press_pt.y;
    bool vertical_main = (abs(dy) >= abs(dx));
    bool want_panel = is_top_bar ? (dy > 14) : (dy < -14);

    bool fire = vertical_main && want_panel &&
                (code == LV_EVENT_PRESSING || code == LV_EVENT_RELEASED ||
                 code == LV_EVENT_PRESS_LOST);
    if (fire) {
        s_gesture_fired = true;
        if (is_top_bar) {
            if (!lv_obj_has_flag(recents_panel, LV_OBJ_FLAG_HIDDEN)) {
                recents_close_anim();
            } else if (lv_obj_has_flag(quick_panel, LV_OBJ_FLAG_HIDDEN)) {
                quick_panel_open();
            }
        } else {
            if (!lv_obj_has_flag(quick_panel, LV_OBJ_FLAG_HIDDEN)) {
                quick_panel_close_anim();
            } else if (lv_obj_has_flag(recents_panel, LV_OBJ_FLAG_HIDDEN)) {
                recents_open();
            }
        }
    }
}

static lv_point_t s_panel_pt;
static bool s_panel_fired = false;

static void panel_swipe_close_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    if (indev == NULL) return;
    bool is_quick = ((intptr_t)lv_event_get_user_data(e) == 1);

    if (code == LV_EVENT_PRESSED) {
        lv_indev_get_point(indev, &s_panel_pt);
        s_panel_fired = false;
        return;
    }
    if (s_panel_fired) return;

    if (code == LV_EVENT_PRESSING || code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        lv_point_t cur;
        lv_indev_get_point(indev, &cur);
        int dx = cur.x - s_panel_pt.x;
        int dy = cur.y - s_panel_pt.y;
        if (abs(dy) > 20 && abs(dy) > abs(dx)) {
            if (is_quick && dy < -20) {
                s_panel_fired = true;
                lv_indev_reset(indev, NULL);
                quick_panel_close_anim();
            } else if (!is_quick && dy > 20) {
                s_panel_fired = true;
                lv_indev_reset(indev, NULL);
                recents_close_anim();
            }
        }
    }
}

/* ================= 面板开合 ================= */

static void quick_hide_ready_cb(lv_anim_t *a)
{
    (void)a;
    lv_obj_add_flag(quick_panel, LV_OBJ_FLAG_HIDDEN);
}

static void recents_hide_ready_cb(lv_anim_t *a)
{
    (void)a;
    lv_obj_add_flag(recents_panel, LV_OBJ_FLAG_HIDDEN);
}

static void quick_panel_open(void)
{
    s_unread_notes = 0;
    if (dot_unread) lv_obj_add_flag(dot_unread, LV_OBJ_FLAG_HIDDEN);

    lv_obj_clear_flag(quick_backdrop, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(quick_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(quick_backdrop);
    lv_obj_move_foreground(quick_panel);

    if (lbl_netinfo) {
        char ssid[33], ip[16];
        int8_t rssi;
        bool on = wifi_get_info(ssid, ip, &rssi);
        char buf[112];
        if (on) snprintf(buf, sizeof(buf), "%s %ddBm · %s", ip, rssi, bridge_sd_summary());
        else snprintf(buf, sizeof(buf), "Wi-Fi 未连接 · %s", bridge_sd_summary());
        lv_label_set_text(lbl_netinfo, buf);
        if (btn_q_wifi) {
            lv_obj_set_style_bg_color(btn_q_wifi, lv_color_hex(on ? COL_ACCENT : 0x21212B), 0);
        }
        if (lbl_q_wifi_sub) {
            label_set_if_changed(lbl_q_wifi_sub, on ? ssid : "未连接");
        }
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, quick_panel);
    lv_anim_set_values(&a, -366, 0);
    lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_set_time(&a, 180);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

static void recents_open(void)
{
    lv_obj_clear_flag(recents_backdrop, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(recents_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(recents_backdrop);
    lv_obj_move_foreground(recents_panel);
    update_page_dots(s_cur_page);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, recents_panel);
    lv_anim_set_values(&a, VIS_H, 132);
    lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_set_time(&a, 180);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

static void quick_panel_close_anim(void)
{
    lv_obj_add_flag(quick_backdrop, LV_OBJ_FLAG_HIDDEN);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, quick_panel);
    lv_anim_set_values(&a, 0, -366);
    lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_set_time(&a, 160);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
    lv_anim_set_ready_cb(&a, quick_hide_ready_cb);
    lv_anim_start(&a);
}

static void recents_close_anim(void)
{
    lv_obj_add_flag(recents_backdrop, LV_OBJ_FLAG_HIDDEN);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, recents_panel);
    lv_anim_set_values(&a, 132, VIS_H);
    lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_set_time(&a, 160);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
    lv_anim_set_ready_cb(&a, recents_hide_ready_cb);
    lv_anim_start(&a);
}

static void backdrop_click_cb(lv_event_t *e)
{
    if (lv_event_get_user_data(e) == (void *)(uintptr_t)1) quick_panel_close_anim();
    else                                                   recents_close_anim();
}

static lv_obj_t *make_backdrop(lv_obj_t *scr, int tag)
{
    lv_obj_t *bd = lv_obj_create(scr);
    lv_obj_remove_style_all(bd);
    lv_obj_set_pos(bd, 0, 0);
    lv_obj_set_size(bd, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(bd, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(bd, LV_OPA_70, 0);
    lv_obj_clear_flag(bd, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(bd, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(bd, backdrop_click_cb, LV_EVENT_CLICKED,
                        (void *)(uintptr_t)tag);
    return bd;
}

static lv_obj_t *make_toggle(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                             const char *sym, bool active, lv_obj_t **out_ic)
{
    lv_obj_t *c = lv_btn_create(parent);
    lv_obj_set_pos(c, x, y);
    lv_obj_set_size(c, 56, 56);
    lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(c, lv_color_hex(active ? COL_ACCENT : 0x21212B), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_border_color(c, lv_color_hex(active ? 0x3B9EFF : 0x2F2F3D), 0);
    lv_obj_set_style_shadow_width(c, 0, 0);
    lv_obj_set_style_pad_all(c, 0, 0);
    lv_obj_set_style_bg_color(c, lv_color_hex(0x2F2F3C), LV_STATE_PRESSED);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_ext_click_area(c, 6);

    lv_obj_t *ic = lv_label_create(c);
    lv_label_set_text(ic, sym);
    lv_obj_set_style_text_font(ic, F_NUM_20, 0);
    lv_obj_set_style_text_color(ic, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(ic);
    if (out_ic) *out_ic = ic;
    return c;
}

/* ================= 快捷面板交互 ================= */

static void btn_wifi_cb(lv_event_t *e)
{
    (void)e;
    const char *next_ssid = wifi_switch_next();
    if (lbl_netinfo) {
        char buf[64];
        snprintf(buf, sizeof(buf), "切换: %s...", next_ssid);
        lv_label_set_text(lbl_netinfo, buf);
    }
    if (lbl_q_wifi_sub) label_set_if_changed(lbl_q_wifi_sub, next_ssid);
}

static void ui_set_power_profile(bool low_power)
{
    if (low_power) {
        if (s_cpu_max_lock && s_cpu_max_held) {
            esp_pm_lock_release(s_cpu_max_lock);
            s_cpu_max_held = false;
        }
    } else {
        if (s_cpu_max_lock && !s_cpu_max_held) {
            esp_pm_lock_acquire(s_cpu_max_lock);
            s_cpu_max_held = true;
        }
    }
    wifi_set_power_save(low_power);
    qmi_set_low_power(low_power);
    pmu_set_low_power(low_power);
}

static bool bridge_cmd_allow(void)
{
    uint32_t now = lv_tick_get();
    if ((uint32_t)(now - s_last_cmd_ms) < 250U) return false;
    s_last_cmd_ms = now;
    return true;
}

static void push_local_note(uint8_t level, const char *title, const char *text);

static bool bridge_cmd_online_or_toast(void)
{
    if (!bridge_cmd_allow()) return false;
    if (!s_bridge_online) {
        push_local_note(2, "电脑离线", "数据桥未连接，请检查 PC 端");
        return false;
    }
    return true;
}

static void record_bridge_sync_time(const char *fallback_hhmm)
{
    time_t now = 0;
    struct tm tm_now;
    time(&now);
    localtime_r(&now, &tm_now);
    if (tm_now.tm_year + 1900 >= 2024) {
        snprintf(s_last_sync_hhmm, sizeof(s_last_sync_hhmm), "%02d:%02d",
                 tm_now.tm_hour, tm_now.tm_min);
        s_has_synced_once = true;
    } else if (fallback_hhmm && fallback_hhmm[0]) {
        strlcpy(s_last_sync_hhmm, fallback_hhmm, sizeof(s_last_sync_hhmm));
        s_has_synced_once = true;
    }
}

static void btn_mode_cb(lv_event_t *e)
{
    (void)e;
    if (!bridge_cmd_online_or_toast()) return;
    if (lbl_mode) label_set_if_changed(lbl_mode, "切换中...");
    if (lbl_q_mode_sub) label_set_if_changed(lbl_q_mode_sub, "切换中");
    bridge_send_cmd("next_mode");
}

static void btn_mute_cb(lv_event_t *e)
{
    (void)e;
    if (!bridge_cmd_online_or_toast()) return;
    apply_mute_ui(!s_pc_muted);
    bridge_send_cmd("mute");
}

static void btn_aod_cb(lv_event_t *e)
{
    (void)e;
    quick_panel_close_anim();
    aod_set(true, false);
}

static void slider_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_VALUE_CHANGED && code != LV_EVENT_RELEASED) return;
    lv_obj_t *s = lv_event_get_target(e);
    int v = (int)lv_slider_get_value(s);
    if (v < 5) v = 5;
    s_brightness = v;
    if (s_aod) aod_set(false, false);
    s_aod_pwr_lock = false;
    s_idle_stage = 0;
    if (s_burn_aod_cover) lv_obj_add_flag(s_burn_aod_cover, LV_OBJ_FLAG_HIDDEN);

    uint32_t now = lv_tick_get();
    if (code == LV_EVENT_RELEASED ||
        (v != s_last_bri_hw_val && (uint32_t)(now - s_last_bri_hw_ms) >= 40U)) {
        s_last_bri_hw_ms = now;
        s_last_bri_hw_val = v;
        bsp_display_brightness_set(v);
    }
    if (code == LV_EVENT_RELEASED) {
        bemfa_notify_screen_changed(!s_aod, s_brightness);
    }
    if (lbl_bri_pct) {
        char buf[12];
        snprintf(buf, sizeof(buf), "%d%%", v);
        label_set_if_changed(lbl_bri_pct, buf);
    }
}

static void burn_aod_update_time(bool move_pos)
{
    if (lbl_burn_aod_time) {
        if (s_slot1_custom) return;
    time_t now = time(NULL);
        struct tm t;
        localtime_r(&now, &t);
        char tbuf[8];
        if (now > 1700000000L) {
            snprintf(tbuf, sizeof(tbuf), "%02d:%02d", t.tm_hour, t.tm_min);
        } else {
            strlcpy(tbuf, "--:--", sizeof(tbuf));
        }
        label_set_if_changed(lbl_burn_aod_time, tbuf);
        if (move_pos) {
            /* 在 416x336 安全区域内随机坐标漂移 (x: 32..320, y: 72..348) */
            lv_coord_t rx = (lv_coord_t)lv_rand(32, 320);
            lv_coord_t ry = (lv_coord_t)lv_rand(72, 348);
            lv_obj_set_pos(lbl_burn_aod_time, rx, ry);
        }
    }
}

static void burn_aod_reset(void)
{
    if (s_burn_aod_cover) lv_obj_add_flag(s_burn_aod_cover, LV_OBJ_FLAG_HIDDEN);
    if (s_idle_stage != 0) {
        s_idle_stage = 0;
        if (!s_aod) bsp_display_brightness_set(s_brightness);
    }
}

static void burn_aod_wake_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_PRESSING && code != LV_EVENT_CLICKED) return;
    burn_aod_reset();
}

static void aod_wake_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_PRESSING && code != LV_EVENT_CLICKED) return;
    if (!s_aod) return;
    if (s_aod_pwr_lock || !s_charging) return;
    aod_set(false, false);
}

static void ncard_click_cb(lv_event_t *e)
{
    (void)e;
    note_hist_open();
}

static void build_quick_panel(lv_obj_t *scr)
{
    quick_backdrop = make_backdrop(scr, 1);

    quick_panel = make_card(scr, 0, -366, VIS_W, 366);
    card_set_tint(quick_panel, 0x0E182A, 0x0E182A, 0x3D5A80);
    lv_obj_set_style_bg_opa(quick_panel, 228, 0);
    lv_obj_set_style_border_opa(quick_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(quick_panel, 28, 0);
    lv_obj_add_flag(quick_panel, LV_OBJ_FLAG_HIDDEN);

    lv_obj_add_event_cb(quick_panel, panel_swipe_close_cb, LV_EVENT_PRESSED, (void *)(intptr_t)1);
    lv_obj_add_event_cb(quick_panel, panel_swipe_close_cb, LV_EVENT_PRESSING, (void *)(intptr_t)1);
    lv_obj_add_event_cb(quick_panel, panel_swipe_close_cb, LV_EVENT_RELEASED, (void *)(intptr_t)1);
    lv_obj_add_event_cb(quick_panel, panel_swipe_close_cb, LV_EVENT_PRESS_LOST, (void *)(intptr_t)1);

    int bx[4] = { 44, 154, 264, 374 };
    btn_q_wifi = make_toggle(quick_panel, bx[0], 44, LV_SYMBOL_WIFI, true, NULL);
    lv_obj_add_flag(btn_q_wifi, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(btn_q_wifi, btn_wifi_cb, LV_EVENT_CLICKED, NULL);
    btn_q_mode = make_toggle(quick_panel, bx[1], 44, LV_SYMBOL_CHARGE, true, &lbl_q_mode_ic);
    lv_obj_add_flag(btn_q_mode, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(btn_q_mode, btn_mode_cb, LV_EVENT_CLICKED, NULL);
    btn_q_mute = make_toggle(quick_panel, bx[2], 44, LV_SYMBOL_VOLUME_MAX, false, NULL);
    lv_obj_add_flag(btn_q_mute, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(btn_q_mute, btn_mute_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *b_aod = make_toggle(quick_panel, bx[3], 44, LV_SYMBOL_POWER, false, NULL);
    lv_obj_add_flag(b_aod, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(b_aod, btn_aod_cb, LV_EVENT_CLICKED, NULL);

    lbl_q_wifi_sub = make_label(quick_panel, bx[0] - 12, 106, "Wi-Fi", F_CN, COL_MUTED);
    lv_obj_set_width(lbl_q_wifi_sub, 80);
    lv_obj_set_style_text_align(lbl_q_wifi_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(lbl_q_wifi_sub, LV_LABEL_LONG_DOT);

    lbl_q_mode_sub = make_label(quick_panel, bx[1] - 12, 106, "模式", F_CN, COL_MUTED);
    lv_obj_set_width(lbl_q_mode_sub, 80);
    lv_obj_set_style_text_align(lbl_q_mode_sub, LV_TEXT_ALIGN_CENTER, 0);

    lbl_q_mute_sub = make_label(quick_panel, bx[2] - 12, 106, "正常", F_CN, COL_MUTED);
    lv_obj_set_width(lbl_q_mute_sub, 80);
    lv_obj_set_style_text_align(lbl_q_mute_sub, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *aod_sub = make_label(quick_panel, bx[3] - 12, 106, "息屏", F_CN, COL_MUTED);
    lv_obj_set_width(aod_sub, 80);
    lv_obj_set_style_text_align(aod_sub, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *slider = lv_slider_create(quick_panel);
    s_bri_slider = slider;
    lv_obj_set_pos(slider, 22, 134);
    lv_obj_set_size(slider, 428, 44);
    lv_slider_set_range(slider, 5, 100);
    lv_slider_set_value(slider, 100, LV_ANIM_OFF);
    lv_obj_clear_flag(slider, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_set_ext_click_area(slider, 10);
    lv_obj_set_style_radius(slider, 16, LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, lv_color_hex(0x1B2B44), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(slider, 16, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, lv_color_hex(COL_AMBER), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(slider, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_pad_all(slider, 0, LV_PART_KNOB);
    lv_obj_add_event_cb(slider, slider_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(slider, slider_cb, LV_EVENT_RELEASED, NULL);

    lv_obj_t *bri_l = make_label(slider, 16, 13, "亮度", F_CN, 0xFFFFFF);
    lv_obj_clear_flag(bri_l, LV_OBJ_FLAG_CLICKABLE);
    lbl_bri_pct = make_label(slider, 350, 13, "100%", F_NUM_16, 0xFFFFFF);
    lv_obj_set_width(lbl_bri_pct, 62);
    lv_obj_set_style_text_align(lbl_bri_pct, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_clear_flag(lbl_bri_pct, LV_OBJ_FLAG_CLICKABLE);

    /* 电脑音量滑块（紧贴亮度下方，仿照亮度样式，放在下拉快捷面板防误触） */
    lv_obj_t *vslider = lv_slider_create(quick_panel);
    s_vol_slider = vslider;
    lv_obj_set_pos(vslider, 22, 186);
    lv_obj_set_size(vslider, 428, 44);
    lv_slider_set_range(vslider, 0, 100);
    lv_slider_set_value(vslider, s_pc_vol, LV_ANIM_OFF);
    lv_obj_clear_flag(vslider, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_set_ext_click_area(vslider, 8);
    lv_obj_set_style_radius(vslider, 16, LV_PART_MAIN);
    lv_obj_set_style_bg_color(vslider, lv_color_hex(0x1B2B44), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(vslider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(vslider, 16, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(vslider, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(vslider, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(vslider, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_pad_all(vslider, 0, LV_PART_KNOB);
    lv_obj_add_event_cb(vslider, vol_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(vslider, vol_slider_cb, LV_EVENT_RELEASED, NULL);

    lv_obj_t *vol_l = make_label(vslider, 16, 13, "音量", F_CN, 0xFFFFFF);
    lv_obj_clear_flag(vol_l, LV_OBJ_FLAG_CLICKABLE);
    lbl_vol_pct = make_label(vslider, 350, 13, "50%", F_NUM_16, 0xFFFFFF);
    lv_obj_set_width(lbl_vol_pct, 62);
    lv_obj_set_style_text_align(lbl_vol_pct, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_clear_flag(lbl_vol_pct, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *ncard = make_card(quick_panel, 22, 240, 428, 50);
    card_set_tint(ncard, 0x152338, 0x152338, 0x3D5A80);
    lv_obj_set_style_bg_opa(ncard, 200, 0);
    lv_obj_set_style_border_opa(ncard, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ncard, 16, 0);
    lv_obj_add_flag(ncard, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(ncard, ncard_click_cb, LV_EVENT_CLICKED, NULL);
    dot_notice = make_dot(ncard, 16, 21, COL_GREEN);
    lv_obj_clear_flag(dot_notice, LV_OBJ_FLAG_CLICKABLE);
    lbl_notice = make_label(ncard, 34, 16, "系统运行正常", F_CN, COL_TEXT);
    lv_obj_set_width(lbl_notice, 322);
    lv_label_set_long_mode(lbl_notice, LV_LABEL_LONG_DOT);
    lv_obj_t *ntag = make_label(ncard, 364, 16, "历史 >", F_CN, COL_AMBER);
    lv_obj_set_width(ntag, 48);
    lv_obj_set_style_text_align(ntag, LV_TEXT_ALIGN_RIGHT, 0);

    lbl_netinfo = make_label(quick_panel, 24, 304, "", F_CN, COL_MUTED);
    lv_obj_set_width(lbl_netinfo, 316);
    lv_label_set_long_mode(lbl_netinfo, LV_LABEL_LONG_DOT);

    btn_q_tf = make_press_btn(quick_panel, 352, 298, 98, 30, 0x20314B);
    lv_obj_set_style_bg_opa(btn_q_tf, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(btn_q_tf, 15, 0);
    lv_obj_set_style_border_width(btn_q_tf, 0, 0);
    lv_obj_set_ext_click_area(btn_q_tf, 8);
    lv_obj_add_flag(btn_q_tf, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_t *q_tfl = make_label(btn_q_tf, 0, 0, "TF卡 >", F_CN, COL_TEXT);
    lv_obj_center(q_tfl);
    lv_obj_add_event_cb(btn_q_tf, quick_tf_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *handle = lv_obj_create(quick_panel);
    lv_obj_remove_style_all(handle);
    lv_obj_set_pos(handle, 204, 294);
    lv_obj_set_size(handle, 64, 4);
    lv_obj_set_style_radius(handle, 2, 0);
    lv_obj_set_style_bg_color(handle, lv_color_hex(0x7A93B5), 0);
    lv_obj_set_style_bg_opa(handle, LV_OPA_COVER, 0);
    lv_obj_clear_flag(handle, LV_OBJ_FLAG_CLICKABLE);
}

static void recents_wifi_cb(lv_event_t *e)
{
    (void)e;
    wifi_switch_next();
    recents_close_anim();
}

static void build_recents_panel(lv_obj_t *scr)
{
    recents_backdrop = make_backdrop(scr, 2);

    recents_panel = make_card(scr, 0, VIS_H, VIS_W, 334);
    card_set_tint(recents_panel, 0x0E182A, 0x0E182A, 0x3D5A80);
    lv_obj_set_style_bg_opa(recents_panel, 228, 0);
    lv_obj_set_style_border_opa(recents_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(recents_panel, 28, 0);
    lv_obj_add_flag(recents_panel, LV_OBJ_FLAG_HIDDEN);

    lv_obj_add_event_cb(recents_panel, panel_swipe_close_cb, LV_EVENT_PRESSED, (void *)(intptr_t)2);
    lv_obj_add_event_cb(recents_panel, panel_swipe_close_cb, LV_EVENT_PRESSING, (void *)(intptr_t)2);
    lv_obj_add_event_cb(recents_panel, panel_swipe_close_cb, LV_EVENT_RELEASED, (void *)(intptr_t)2);
    lv_obj_add_event_cb(recents_panel, panel_swipe_close_cb, LV_EVENT_PRESS_LOST, (void *)(intptr_t)2);

    lv_obj_t *handle = lv_obj_create(recents_panel);
    lv_obj_remove_style_all(handle);
    lv_obj_set_pos(handle, 204, 10);
    lv_obj_set_size(handle, 64, 4);
    lv_obj_set_style_radius(handle, 2, 0);
    lv_obj_set_style_bg_color(handle, lv_color_hex(0x7A93B5), 0);
    lv_obj_set_style_bg_opa(handle, LV_OPA_COVER, 0);
    lv_obj_clear_flag(handle, LV_OBJ_FLAG_CLICKABLE);

    make_label(recents_panel, 24, 24, "多任务切换", F_CN, COL_TEXT);

    lv_obj_t *r_tf = make_press_btn(recents_panel, 352, 20, 98, 28, 0x20314B);
    lv_obj_set_style_bg_opa(r_tf, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(r_tf, 14, 0);
    lv_obj_set_style_border_width(r_tf, 0, 0);
    lv_obj_set_ext_click_area(r_tf, 8);
    lv_obj_add_flag(r_tf, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_t *r_tfl = make_label(r_tf, 0, 0, "TF卡 >", F_CN, COL_TEXT);
    lv_obj_center(r_tfl);
    lv_obj_add_event_cb(r_tf, recents_tf_cb, LV_EVENT_CLICKED, NULL);

    const char *titles[4] = { "我的设备", "TF 卡相框", "主仪表盘", "电脑控制台" };
    const char *init_b[4] = { "0 台", "相册", "主页", "--:--" };
    const char *init_s[4] = { "等待同步设备", "离线相册", "AI 与电脑状态", "电脑未在播放" };
    uint32_t bcols[4] = { COL_ACCENT, COL_ACCENT, COL_GREEN, COL_AMBER };
    int rx[4] = { 22, 240, 22, 240 };
    int ry[4] = { 62, 62, 156, 156 };

    for (int i = 0; i < 4; i++) {
        lv_obj_t *c = make_card(recents_panel, rx[i], ry[i], 210, 84);
        card_set_tint(c, 0x16253B, 0x16253B, 0x3D5A80);
        lv_obj_set_style_bg_opa(c, 205, 0);
        lv_obj_set_style_border_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(c, lv_color_hex(0x283C5C), LV_STATE_PRESSED);
        lv_obj_set_style_radius(c, 18, 0);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_add_event_cb(c, jump_card_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        rec_cards[i] = c;

        make_label(c, 14, 14, titles[i], F_CN, COL_TEXT);
        lbl_rec_badge[i] = make_label(c, 112, 14, init_b[i], F_CN, bcols[i]);
        lv_obj_set_width(lbl_rec_badge[i], 84);
        lv_obj_set_style_text_align(lbl_rec_badge[i], LV_TEXT_ALIGN_RIGHT, 0);

        lbl_rec_sub[i] = make_label(c, 14, 48, init_s[i], F_CN, COL_MUTED);
        lv_obj_set_width(lbl_rec_sub[i], 182);
        lv_label_set_long_mode(lbl_rec_sub[i], LV_LABEL_LONG_DOT);
    }

    lv_obj_t *aod = make_press_btn(recents_panel, 22, 256, 206, 46, 0x281418);
    lv_obj_set_style_border_color(aod, lv_color_hex(0x5A232C), 0);
    lv_obj_add_flag(aod, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_t *al = make_label(aod, 0, 0, "一键息屏", F_CN, 0xFF6B63);
    lv_obj_center(al);
    lv_obj_add_event_cb(aod, recents_aod_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *rw = make_press_btn(recents_panel, 244, 256, 206, 46, 0x142236);
    lv_obj_set_style_border_color(rw, lv_color_hex(0x264670), 0);
    lv_obj_add_flag(rw, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_t *wl = make_label(rw, 0, 0, "切换 Wi-Fi", F_CN, 0x60A5FA);
    lv_obj_center(wl);
    lv_obj_add_event_cb(rw, recents_wifi_cb, LV_EVENT_CLICKED, NULL);
}

/* ================= 离线 TF 卡浏览器 ================= */

static void sd_populate_dir(void);

static bool sd_ext_is_text(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    const char *exts[] = { ".txt", ".md", ".json", ".csv", ".log",
                           ".c", ".h", ".py", ".ini", ".cfg", ".xml", ".yml" };
    for (int i = 0; i < 12; i++) {
        const char *a = dot;
        const char *b = exts[i];
        bool eq = true;
        while (*a && *b) {
            if (tolower((unsigned char)*a) != *b) { eq = false; break; }
            a++; b++;
        }
        if (eq && *a == '\0' && *b == '\0') return true;
    }
    return false;
}

static void sd_format_size(uint32_t sz, char *out, size_t n)
{
    if (sz < 1024) snprintf(out, n, "%luB", (unsigned long)sz);
    else if (sz < 1024 * 1024) snprintf(out, n, "%.1fKB", sz / 1024.0);
    else snprintf(out, n, "%.1fMB", sz / (1024.0 * 1024.0));
}

static void sd_item_click_cb(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= s_sd_item_cnt) return;
    const sd_item_t *it = &s_sd_items[idx];

    if (it->is_dir) {
        size_t cur_len = strlen(s_sd_path);
        size_t add_len = strlen(it->name) + 1;
        if (cur_len + add_len < sizeof(s_sd_path)) {
            strcat(s_sd_path, "/");
            strcat(s_sd_path, it->name);
            sd_populate_dir();
        }
        return;
    }

    char *full = (char *)psram_alloc_once((void **)&s_full_path, 360);
    char *prev = (char *)psram_alloc_once((void **)&s_sd_preview, 1600);
    if (!full || !prev) return;
    snprintf(full, 360, "%s/%s", s_sd_path, it->name);
    FILE *fp = fopen(full, "rb");
    if (!fp) {
        snprintf(prev, 1600, "无法打开文件: %s", it->name);
    } else if (it->size == 0) {
        fclose(fp);
        snprintf(prev, 1600, "（空文件）");
    } else {
        size_t n = fread(prev, 1, 1536, fp);
        fclose(fp);
        bool has_nul = false;
        size_t good = 0;
        for (size_t i = 0; i < n; i++) {
            unsigned char c = (unsigned char)prev[i];
            if (c == 0) { has_nul = true; break; }
            if ((c >= 0x20 && c <= 0x7E) || c == '\n' || c == '\r' || c == '\t' || c >= 0x80) {
                good++;
            }
        }
        bool is_txt = !has_nul && (sd_ext_is_text(it->name) || (n > 0 && good * 100 / n >= 85));
        if (is_txt) {
            while (n > 0 && (((unsigned char)prev[n - 1] & 0xC0) == 0x80)) n--;
            if (n > 0 && (((unsigned char)prev[n - 1] & 0x80) != 0)) {
                unsigned char lead = (unsigned char)prev[n - 1];
                if ((lead & 0xE0) == 0xC0 || (lead & 0xF0) == 0xE0 || (lead & 0xF8) == 0xF0) n--;
            }
            prev[n] = '\0';
            if (it->size > 1536) strlcat(prev, "\n--- 仅预览前 1.5KB ---", 1600);
        } else {
            snprintf(prev, 1600,
                     "文件: %s\n大小: %lu 字节\n\n暂不支持预览此格式",
                     it->name, (unsigned long)it->size);
        }
    }

    label_set_if_changed(sd_lbl_path, it->name);
    lv_label_set_text(sd_lbl_viewer, prev);
    lv_obj_scroll_to_y(sd_viewer, 0, LV_ANIM_OFF);
    lv_obj_add_flag(sd_list, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(sd_viewer, LV_OBJ_FLAG_HIDDEN);
    s_sd_in_viewer = true;
}

static void sd_populate_dir(void)
{
    lv_obj_clean(sd_list);
    s_sd_item_cnt = 0;
    label_set_if_changed(sd_lbl_path, s_sd_path);
    label_set_if_changed(sd_lbl_info, bridge_sd_summary());

    if (!bridge_sd_is_mounted()) {
        lv_obj_t *l = make_label(sd_list, 0, 0, "未检测到 TF 卡\n插卡后点右上角刷新", F_CN, COL_MUTED);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(l);
        return;
    }

    DIR *dir = opendir(s_sd_path);
    if (!dir) {
        lv_obj_t *l = make_label(sd_list, 0, 0, "目录打开失败", F_CN, COL_RED);
        lv_obj_center(l);
        return;
    }

    if (!psram_alloc_once((void **)&s_sd_items, sizeof(sd_item_t) * SD_MAX_ITEMS)) {
        closedir(dir);
        return;
    }
    char *full = (char *)psram_alloc_once((void **)&s_full_path, 360);
    if (!full) { closedir(dir); return; }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL && s_sd_item_cnt < SD_MAX_ITEMS) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        sd_item_t *it = &s_sd_items[s_sd_item_cnt];
        strlcpy(it->name, ent->d_name, sizeof(it->name));
        it->is_dir = (ent->d_type == DT_DIR);
        it->size = 0;
        snprintf(full, 360, "%s/%s", s_sd_path, ent->d_name);
        struct stat st;
        if (stat(full, &st) == 0) {
            it->is_dir = S_ISDIR(st.st_mode);
            if (!it->is_dir) it->size = (uint32_t)st.st_size;
        }
        s_sd_item_cnt++;
    }
    closedir(dir);

    for (int i = 1; i < s_sd_item_cnt; i++) {
        sd_item_t key = s_sd_items[i];
        int j = i - 1;
        while (j >= 0 && !s_sd_items[j].is_dir && key.is_dir) {
            s_sd_items[j + 1] = s_sd_items[j];
            j--;
        }
        s_sd_items[j + 1] = key;
    }

    if (s_sd_item_cnt == 0) {
        lv_obj_t *l = make_label(sd_list, 0, 0, "目录为空", F_CN, COL_MUTED);
        lv_obj_center(l);
        return;
    }

    for (int i = 0; i < s_sd_item_cnt; i++) {
        const sd_item_t *it = &s_sd_items[i];
        lv_obj_t *row = make_press_btn(sd_list, 0, i * 60, 432, 52, COL_CARD_BOT);
        lv_obj_set_style_radius(row, 14, 0);
        lv_obj_add_event_cb(row, sd_item_click_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *ic = make_label(row, 16, 17, it->is_dir ? LV_SYMBOL_DIRECTORY : LV_SYMBOL_FILE,
                                  F_NUM_16, it->is_dir ? COL_ACCENT : COL_MUTED);
        (void)ic;

        lv_obj_t *fn = make_label(row, 44, 16, it->name, F_CN, COL_TEXT);
        lv_obj_set_width(fn, 286);
        lv_label_set_long_mode(fn, LV_LABEL_LONG_DOT);

        char szbuf[20];
        if (it->is_dir) strlcpy(szbuf, "目录", sizeof(szbuf));
        else sd_format_size(it->size, szbuf, sizeof(szbuf));
        lv_obj_t *sz = make_label(row, 334, 16, szbuf, F_CN, COL_MUTED);
        lv_obj_set_width(sz, 84);
        lv_obj_set_style_text_align(sz, LV_TEXT_ALIGN_RIGHT, 0);
    }
}

static void sd_back_cb(lv_event_t *e)
{
    (void)e;
    if (s_sd_in_viewer) {
        lv_obj_add_flag(sd_viewer, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(sd_list, LV_OBJ_FLAG_HIDDEN);
        label_set_if_changed(sd_lbl_path, s_sd_path);
        s_sd_in_viewer = false;
        return;
    }
    if (strcmp(s_sd_path, "/sdcard") != 0) {
        char *slash = strrchr(s_sd_path, '/');
        if (slash && slash > s_sd_path) *slash = '\0';
        else strlcpy(s_sd_path, "/sdcard", sizeof(s_sd_path));
        sd_populate_dir();
        return;
    }
    lv_obj_clean(sd_list);
    lv_obj_add_flag(sd_overlay, LV_OBJ_FLAG_HIDDEN);
}

static void sd_refresh_cb(lv_event_t *e)
{
    (void)e;
    bool ok = bridge_sd_refresh();
    if (s_sd_in_viewer) {
        lv_obj_add_flag(sd_viewer, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(sd_list, LV_OBJ_FLAG_HIDDEN);
        s_sd_in_viewer = false;
    }
    if (!ok) strlcpy(s_sd_path, "/sdcard", sizeof(s_sd_path));
    sd_populate_dir();
}

static void sd_browser_open(void)
{
    if (!bridge_sd_is_mounted()) bridge_sd_refresh();
    s_sd_in_viewer = false;
    lv_obj_add_flag(sd_viewer, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(sd_list, LV_OBJ_FLAG_HIDDEN);
    strlcpy(s_sd_path, "/sdcard", sizeof(s_sd_path));
    sd_populate_dir();
    lv_obj_clear_flag(sd_overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(sd_overlay);
}

static void quick_tf_cb(lv_event_t *e)
{
    (void)e;
    quick_panel_close_anim();
    sd_browser_open();
}

static void recents_tf_cb(lv_event_t *e)
{
    (void)e;
    recents_close_anim();
    sd_browser_open();
}

static void build_sd_overlay(lv_obj_t *scr)
{
    sd_overlay = lv_obj_create(scr);
    lv_obj_set_pos(sd_overlay, 0, 0);
    lv_obj_set_size(sd_overlay, VIS_W, VIS_H);
    lv_obj_set_style_bg_color(sd_overlay, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(sd_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(sd_overlay, 0, 0);
    lv_obj_set_style_pad_all(sd_overlay, 0, 0);
    lv_obj_add_flag(sd_overlay, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(sd_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(sd_overlay, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *b_back = make_press_btn(sd_overlay, 24, 48, 72, 34, COL_SURFACE_2);
    lv_obj_set_style_radius(b_back, 14, 0);
    lv_obj_t *bl = make_label(b_back, 0, 0, "返回", F_CN, COL_TEXT);
    lv_obj_center(bl);
    lv_obj_add_event_cb(b_back, sd_back_cb, LV_EVENT_CLICKED, NULL);

    sd_lbl_path = make_label(sd_overlay, 106, 56, "/sdcard", F_CN, COL_TEXT);
    lv_obj_set_width(sd_lbl_path, 260);
    lv_label_set_long_mode(sd_lbl_path, LV_LABEL_LONG_DOT);

    lv_obj_t *b_ref = make_press_btn(sd_overlay, 374, 48, 74, 34, COL_SURFACE_2);
    lv_obj_set_style_radius(b_ref, 14, 0);
    lv_obj_t *rl = make_label(b_ref, 0, 0, "刷新", F_CN, COL_TEXT);
    lv_obj_center(rl);
    lv_obj_add_event_cb(b_ref, sd_refresh_cb, LV_EVENT_CLICKED, NULL);

    sd_lbl_info = make_label(sd_overlay, 24, 90, "TF: 未检测", F_CN, COL_MUTED);
    lv_obj_set_width(sd_lbl_info, 424);

    sd_list = lv_obj_create(sd_overlay);
    lv_obj_set_pos(sd_list, 20, 114);
    lv_obj_set_size(sd_list, 432, 314);
    lv_obj_set_style_bg_opa(sd_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(sd_list, 0, 0);
    lv_obj_set_style_pad_all(sd_list, 0, 0);
    lv_obj_set_scroll_dir(sd_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(sd_list, LV_SCROLLBAR_MODE_AUTO);

    sd_viewer = make_card(sd_overlay, 20, 114, 432, 314);
    lv_obj_set_style_radius(sd_viewer, 18, 0);
    lv_obj_set_style_pad_all(sd_viewer, 16, 0);
    lv_obj_set_scroll_dir(sd_viewer, LV_DIR_VER);
    lv_obj_add_flag(sd_viewer, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_HIDDEN);

    sd_lbl_viewer = lv_label_create(sd_viewer);
    lv_obj_set_width(sd_lbl_viewer, 400);
    lv_label_set_long_mode(sd_lbl_viewer, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(sd_lbl_viewer, F_CN, 0);
    lv_obj_set_style_text_color(sd_lbl_viewer, lv_color_hex(COL_TEXT), 0);
    lv_label_set_text(sd_lbl_viewer, "");
}

/* ================= 我的设备页（第 0 页：电脑已连接外设列表） ================= */

static void build_devices_page(lv_obj_t *pg)
{
    make_label(pg, 24, 52, "我的设备", F_CN, COL_TEXT);

    pill_dev_cnt = make_pill(pg, 342, 48, 108, 26, 0x142842, 13);
    lv_obj_set_style_border_width(pill_dev_cnt, 1, 0);
    lv_obj_set_style_border_color(pill_dev_cnt, lv_color_hex(TINT_BLUE_BD), 0);
    lbl_dev_cnt = make_label(pill_dev_cnt, 0, 0, "等待同步", F_CN, 0x60A5FA);
    lv_obj_center(lbl_dev_cnt);

    /* 空状态卡片（未收到设备或已连 0 台时显示） */
    card_dev_empty = make_card(pg, 20, 88, 432, 112);
    lv_obj_set_style_radius(card_dev_empty, 22, 0);
    lv_obj_t *eic = make_pill(card_dev_empty, 18, 28, 56, 56, COL_SURFACE_2, 16);
    lv_obj_t *eic_l = make_label(eic, 0, 0, LV_SYMBOL_USB, F_NUM_24, COL_MUTED);
    lv_obj_center(eic_l);
    make_label(card_dev_empty, 90, 32, "暂无已连接外设", F_CN, COL_TEXT);
    make_label(card_dev_empty, 90, 60, "蓝牙 / USB / 外接显示器自动同步", F_CN, COL_MUTED);

    /* 4 张 2×2 网格半透明玻璃外设卡片（210×156，带电量进度条） */
    for (int i = 0; i < UI_DEV_MAX; i++) {
        int col = i % 2;
        int row = i / 2;
        int x = 20 + col * 222;
        int y = 88 + row * 168;
        lv_obj_t *card = make_card(pg, x, y, 210, 156);
        lv_obj_set_style_radius(card, 22, 0);
        lv_obj_add_flag(card, LV_OBJ_FLAG_HIDDEN);
        card_dev[i] = card;

        box_dev_ic[i] = make_pill(card, 14, 14, 42, 42, 0x153152, 13);
        lbl_dev_ic[i] = make_label(box_dev_ic[i], 0, 0, LV_SYMBOL_USB, F_NUM_20, 0x60A5FA);
        lv_obj_center(lbl_dev_ic[i]);

        pill_dev_st[i] = make_pill(card, 120, 20, 76, 26, COL_SURFACE_2, 13);
        lv_obj_set_style_border_width(pill_dev_st[i], 1, 0);
        lv_obj_set_style_border_color(pill_dev_st[i], lv_color_hex(COL_BORDER), 0);
        lbl_dev_st[i] = make_label(pill_dev_st[i], 0, 0, "已连接", F_CN, COL_MUTED);
        lv_obj_center(lbl_dev_st[i]);

        lbl_dev_name[i] = make_label(card, 14, 68, "", F_CN, COL_TEXT);
        lv_obj_set_width(lbl_dev_name[i], 182);
        lv_obj_set_height(lbl_dev_name[i], 22);
        lv_label_set_long_mode(lbl_dev_name[i], LV_LABEL_LONG_DOT);

        lbl_dev_sub[i] = make_label(card, 14, 95, "", F_CN, COL_MUTED);
        lv_obj_set_width(lbl_dev_sub[i], 182);
        lv_label_set_long_mode(lbl_dev_sub[i], LV_LABEL_LONG_DOT);

        bar_dev_bat[i] = lv_bar_create(card);
        lv_obj_set_pos(bar_dev_bat[i], 14, 128);
        lv_obj_set_size(bar_dev_bat[i], 182, 8);
        lv_bar_set_range(bar_dev_bat[i], 0, 100);
        lv_bar_set_value(bar_dev_bat[i], 100, LV_ANIM_OFF);
        lv_obj_clear_flag(bar_dev_bat[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(bar_dev_bat[i], 4, LV_PART_MAIN);
        lv_obj_set_style_bg_color(bar_dev_bat[i], lv_color_hex(0x1C2D47), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(bar_dev_bat[i], LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(bar_dev_bat[i], 4, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(bar_dev_bat[i], lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(bar_dev_bat[i], LV_OPA_COVER, LV_PART_INDICATOR);
    }
}

/* ================= TF 卡相框页（第 1 页：画廊装裱 + 实色标题栏） ================= */

static bool photo_has_ext(const char *name, const char *ext)
{
    size_t nl = strlen(name);
    size_t el = strlen(ext);
    if (nl <= el) return false;
    const char *p = name + nl - el;
    for (size_t i = 0; i < el; i++) {
        if (tolower((unsigned char)p[i]) != ext[i]) return false;
    }
    return true;
}

static bool photo_load_file(const char *name)
{
    if (!s_photo_buf) {
        s_photo_buf = (uint8_t *)heap_caps_malloc(PHOTO_BYTES, MALLOC_CAP_SPIRAM);
        if (!s_photo_buf) return false;
    }

    char *full = (char *)psram_alloc_once((void **)&s_full_path, 360);
    if (!full) return false;
    snprintf(full, 360, "/sdcard/photos/%s", name);
    FILE *fp = fopen(full, "rb");
    if (!fp) return false;

    bool ok = false;
    if (photo_has_ext(name, ".rgb565") || photo_has_ext(name, ".rgb")) {
        memset(s_photo_buf, 0, PHOTO_BYTES);
        size_t n = fread(s_photo_buf, 1, PHOTO_BYTES, fp);
        ok = (n > 0);
    } else if (photo_has_ext(name, ".bmp")) {
        uint8_t hdr[54];
        if (fread(hdr, 1, 54, fp) == 54 && hdr[0] == 'B' && hdr[1] == 'M') {
            uint32_t data_off = hdr[10] | ((uint32_t)hdr[11] << 8) | ((uint32_t)hdr[12] << 16) | ((uint32_t)hdr[13] << 24);
            int32_t bw = (int32_t)(hdr[18] | ((uint32_t)hdr[19] << 8) | ((uint32_t)hdr[20] << 16) | ((uint32_t)hdr[21] << 24));
            int32_t bh = (int32_t)(hdr[22] | ((uint32_t)hdr[23] << 8) | ((uint32_t)hdr[24] << 16) | ((uint32_t)hdr[25] << 24));
            uint16_t bpp = hdr[28] | ((uint16_t)hdr[29] << 8);
            uint32_t comp = hdr[30] | ((uint32_t)hdr[31] << 8) | ((uint32_t)hdr[32] << 16) | ((uint32_t)hdr[33] << 24);
            bool top_down = (bh < 0);
            int32_t abs_h = top_down ? -bh : bh;
            if (bpp == 24 && comp == 0 && bw > 0 && bw <= 640 && abs_h > 0) {
                memset(s_photo_buf, 0, PHOTO_BYTES);
                fseek(fp, (long)data_off, SEEK_SET);
                uint32_t row_stride = ((uint32_t)bw * 3 + 3) & ~3U;
                uint8_t *row_buf = (uint8_t *)psram_alloc_once((void **)&s_bmp_row_buf, 1924);
                if (!row_buf) { fclose(fp); return false; }
                int32_t x_off = (PHOTO_W - bw) / 2;
                int32_t y_off = (PHOTO_H - abs_h) / 2;
                for (int32_t r = 0; r < abs_h; r++) {
                    if (fread(row_buf, 1, row_stride, fp) != row_stride) break;
                    int32_t dy = top_down ? (y_off + r) : (y_off + (abs_h - 1 - r));
                    if (dy < 0 || dy >= PHOTO_H) continue;
                    uint16_t *dst = (uint16_t *)(s_photo_buf + dy * PHOTO_W * 2);
                    for (int32_t c = 0; c < bw; c++) {
                        int32_t dx = x_off + c;
                        if (dx < 0 || dx >= PHOTO_W) continue;
                        uint8_t b = row_buf[c * 3];
                        uint8_t g = row_buf[c * 3 + 1];
                        uint8_t red = row_buf[c * 3 + 2];
                        dst[dx] = (uint16_t)(((red & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
                    }
                }
                ok = true;
            }
        }
    }
    fclose(fp);

    if (ok) {
        s_photo_dsc.data = s_photo_buf;
        lv_image_set_src(photo_img, &s_photo_dsc);
        lv_obj_invalidate(photo_img);
    }
    return ok;
}

static void photo_scan_and_show(void)
{
    if (!bridge_sd_is_mounted()) bridge_sd_refresh();
    s_photo_cnt = 0;
    if (!psram_alloc_once((void **)&s_photo_names, PHOTO_MAX * 64)) return;
    DIR *dir = bridge_sd_is_mounted() ? opendir("/sdcard/photos") : NULL;
    if (dir) {
        struct dirent *ent;
        while ((ent = readdir(dir)) != NULL && s_photo_cnt < PHOTO_MAX) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
            if (photo_has_ext(ent->d_name, ".rgb565") || photo_has_ext(ent->d_name, ".rgb") || photo_has_ext(ent->d_name, ".bmp")) {
                strlcpy(s_photo_names[s_photo_cnt], ent->d_name, sizeof(s_photo_names[0]));
                s_photo_cnt++;
            }
        }
        closedir(dir);
    }
    if (s_photo_cnt > 0) {
        if (s_photo_idx >= s_photo_cnt) s_photo_idx = 0;
        if (photo_load_file(s_photo_names[s_photo_idx])) {
            lv_obj_add_flag(photo_empty_card, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(photo_img, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(lbl_photo_badge, LV_OBJ_FLAG_HIDDEN);
            if (lbl_photo_name) label_set_if_changed(lbl_photo_name, s_photo_names[s_photo_idx]);
            char b[24];
            snprintf(b, sizeof(b), "%d/%d 刷新", s_photo_idx + 1, s_photo_cnt);
            lv_label_set_text(lv_obj_get_child(lbl_photo_badge, 0), b);
            if (lbl_rec_badge[1]) {
                snprintf(b, sizeof(b), "%d/%d", s_photo_idx + 1, s_photo_cnt);
                label_set_if_changed(lbl_rec_badge[1], b);
            }
            if (lbl_rec_sub[1]) label_set_if_changed(lbl_rec_sub[1], s_photo_names[s_photo_idx]);
            return;
        }
    }
    lv_obj_add_flag(photo_img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(lbl_photo_badge, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(photo_empty_card, LV_OBJ_FLAG_HIDDEN);
    if (lbl_photo_name) label_set_if_changed(lbl_photo_name, "TF 卡相框");
    if (lbl_rec_badge[1]) label_set_if_changed(lbl_rec_badge[1], "0张");
    if (lbl_rec_sub[1]) label_set_if_changed(lbl_rec_sub[1], "等待导入图片");
}

static void photo_next_cb(lv_event_t *e)
{
    (void)e;
    if (s_photo_cnt <= 0) {
        photo_scan_and_show();
        return;
    }
    s_photo_idx = (s_photo_idx + 1) % s_photo_cnt;
    if (photo_load_file(s_photo_names[s_photo_idx])) {
        if (lbl_photo_name) label_set_if_changed(lbl_photo_name, s_photo_names[s_photo_idx]);
        char b[24];
        snprintf(b, sizeof(b), "%d/%d 刷新", s_photo_idx + 1, s_photo_cnt);
        lv_label_set_text(lv_obj_get_child(lbl_photo_badge, 0), b);
        if (lbl_rec_sub[1]) label_set_if_changed(lbl_rec_sub[1], s_photo_names[s_photo_idx]);
    }
}

static void photo_refresh_cb(lv_event_t *e)
{
    (void)e;
    photo_scan_and_show();
}

void ui_photo_refresh(void)
{
    if (photo_img) photo_scan_and_show();
}

static void build_photo_page(lv_obj_t *pg)
{
    lbl_photo_name = make_label(pg, 24, 52, "TF 卡相框", F_CN, COL_MUTED);
    lv_obj_set_width(lbl_photo_name, 310);
    lv_label_set_long_mode(lbl_photo_name, LV_LABEL_LONG_DOT);

    lbl_photo_badge = make_press_btn(pg, 354, 48, 96, 28, COL_SURFACE_2);
    lv_obj_set_style_radius(lbl_photo_badge, 14, 0);
    lv_obj_add_flag(lbl_photo_badge, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *bl = make_label(lbl_photo_badge, 0, 0, "1/1 刷新", F_CN, COL_TEXT);
    lv_obj_center(bl);
    lv_obj_add_event_cb(lbl_photo_badge, photo_refresh_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *frame = make_card(pg, 20, 82, 432, 344);
    card_set_tint(frame, 0x0B0B10, 0x0B0B10, 0x1E1E28);
    lv_obj_set_style_radius(frame, 24, 0);

    photo_img = lv_image_create(frame);
    lv_obj_set_pos(photo_img, 8, 4);
    lv_obj_set_size(photo_img, PHOTO_W, PHOTO_H);
    lv_obj_add_flag(photo_img, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(photo_img, photo_next_cb, LV_EVENT_CLICKED, NULL);

    photo_empty_card = lv_obj_create(frame);
    lv_obj_remove_style_all(photo_empty_card);
    lv_obj_set_pos(photo_empty_card, 0, 0);
    lv_obj_set_size(photo_empty_card, 432, 344);
    make_label(photo_empty_card, 32, 48, "TF 卡相框", F_CN_24, COL_TEXT);
    make_label(photo_empty_card, 32, 100, "将图片放入 /sdcard/photos", F_CN, COL_MUTED);
    make_label(photo_empty_card, 32, 130, "支持 416x336 .rgb / .bmp", F_CN, COL_MUTED);

    lv_obj_t *bref = make_press_btn(photo_empty_card, 32, 212, 136, 44, COL_ACCENT);
    lv_obj_set_style_radius(bref, 22, 0);
    lv_obj_set_style_border_width(bref, 0, 0);
    lv_obj_t *rl = make_label(bref, 0, 0, "刷新相册", F_CN, 0xFFFFFF);
    lv_obj_center(rl);
    lv_obj_add_event_cb(bref, photo_refresh_cb, LV_EVENT_CLICKED, NULL);
}

/* ================= 第 3 页：电脑控制台（图标圆钮 2×2 + 氛围播放卡） ================= */

static void aod_set(bool on, bool pwr_lock)
{
    s_aod = on;
    s_aod_pwr_lock = on ? pwr_lock : false;
    if (!on) {
        s_facedown_aod = false;
        s_bridge_auto_slept = false;
    }
    s_idle_stage = 0;
    if (s_burn_aod_cover) lv_obj_add_flag(s_burn_aod_cover, LV_OBJ_FLAG_HIDDEN);
    if (on) {
        bsp_display_brightness_set((pwr_lock || !s_charging) ? 0 : 1);
        if (aod_cover) {
            lv_obj_clear_flag(aod_cover, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(aod_cover);
        }
    } else {
        bsp_display_brightness_set(s_brightness);
        if (aod_cover) lv_obj_add_flag(aod_cover, LV_OBJ_FLAG_HIDDEN);
    }
    ui_set_power_profile(s_aod && !s_island_woke_aod);
    bemfa_notify_screen_changed(!s_aod, s_brightness);
}

void ui_set_facedown(bool down)
{
    if (down) {
        if (!s_aod) {
            s_facedown_aod = true;
            aod_set(true, false);
            bsp_display_brightness_set(0);
        }
    } else {
        if (s_aod && s_facedown_aod && !s_aod_pwr_lock) {
            s_facedown_aod = false;
            aod_set(false, false);
        }
    }
}

static void push_local_note(uint8_t level, const char *title, const char *text)
{
    ui_note_t n = { .level = level };
    strlcpy(n.title, title, sizeof(n.title));
    strlcpy(n.text, text, sizeof(n.text));
    ui_push_note(&n);
}

static void start_unlock_action(void)
{
    s_unlock_confirm = false;
    s_unlock_confirm_deadline = 0;
    if (!ble_hid_is_connected()) {
        push_local_note(2, "解锁电脑", "蓝牙未连接，请在电脑配对 PhoneUI Key");
        apply_lock_btn_ui();
        return;
    }
    if (!ble_hid_has_pin()) {
        push_local_note(2, "解锁电脑", "未设置解锁PIN，请运行 set_unlock_pin.py");
        apply_lock_btn_ui();
        return;
    }
    if (ble_hid_trigger_unlock()) {
        s_unlocking_until = lv_tick_get() + 2500;
    }
    apply_lock_btn_ui();
}

static void remote_btn_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    int role = (int)(intptr_t)lv_event_get_user_data(e);
    if (role == 4) {
        if (code != LV_EVENT_CLICKED) return;
        if (ble_hid_is_connected()) {
            ble_hid_send_screenshot();
        }
        bridge_send_cmd("screenshot");
        push_local_note(1, "快捷截图", "已触发截图");
        return;
    }
    if (role != 3) {
        if (code != LV_EVENT_CLICKED) return;
        if (!bridge_cmd_online_or_toast()) return;
        if (role == 0) {
            if (lbl_mode) label_set_if_changed(lbl_mode, "切换中...");
            if (lbl_q_mode_sub) label_set_if_changed(lbl_q_mode_sub, "切换中");
            bridge_send_cmd("next_mode");
        } else if (role == 1) {
            apply_mute_ui(!s_pc_muted);
            bridge_send_cmd("mute");
        } else if (role == 2) {
            bridge_send_cmd("mon");
        }
        return;
    }

    if (code == LV_EVENT_LONG_PRESSED) {
        s_lock_long_handled = true;
        start_unlock_action();
        return;
    }
    if (code != LV_EVENT_CLICKED) return;
    if (s_lock_long_handled) {
        s_lock_long_handled = false;
        return;
    }

    if (!s_pc_locked) {
        if (s_bridge_online) bridge_send_cmd("lock");
        else if (ble_hid_is_connected()) ble_hid_send_win_l();
        else push_local_note(2, "锁定电脑", "数据桥和蓝牙均未连接");
        return;
    }

    if (!ble_hid_is_connected()) {
        push_local_note(2, "解锁电脑", "蓝牙未连接，请在电脑配对 PhoneUI Key");
        apply_lock_btn_ui();
        return;
    }
    if (!ble_hid_has_pin()) {
        push_local_note(2, "解锁电脑", "未设置解锁PIN，请运行 set_unlock_pin.py");
        apply_lock_btn_ui();
        return;
    }

    if (!s_unlock_confirm) {
        s_unlock_confirm = true;
        s_unlock_confirm_deadline = lv_tick_get() + 5000;
        apply_lock_btn_ui();
    } else {
        start_unlock_action();
    }
}

static void media_btn_cb(lv_event_t *e)
{
    if (!bridge_cmd_online_or_toast()) return;
    int role = (int)(intptr_t)lv_event_get_user_data(e);
    if (role == 0) bridge_send_cmd("media_prev");
    else if (role == 1) bridge_send_cmd("media_toggle");
    else if (role == 2) bridge_send_cmd("media_next");
}

static void media_hash_colors(const char *s, uint32_t *art_col, uint32_t *card_top)
{
    static const uint32_t art_pal[6] = { 0x2563EB, 0x0E7490, 0x6D28D9, 0xB45309, 0x047857, 0xBE123C };
    static const uint32_t top_pal[6] = { 0x16243A, 0x11252C, 0x1F1834, 0x2B1E12, 0x11261D, 0x2B141D };
    if (!s || !s[0]) {
        *art_col = COL_SURFACE_2;
        *card_top = COL_CARD_TOP;
        return;
    }
    uint32_t h = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        h = (h ^ *p) * 16777619u;
    }
    *art_col = art_pal[h % 6];
    *card_top = top_pal[h % 6];
}

static void vol_slider_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_VALUE_CHANGED && code != LV_EVENT_RELEASED) return;
    lv_obj_t *s = lv_event_get_target(e);
    int v = (int)lv_slider_get_value(s);
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    s_pc_vol = v;
    if (lbl_vol_pct) {
        char buf[12];
        snprintf(buf, sizeof(buf), "%d%%", v);
        label_set_if_changed(lbl_vol_pct, buf);
    }
    uint32_t now = lv_tick_get();
    if (code == LV_EVENT_RELEASED ||
        (v != s_last_vol_send_val && (uint32_t)(now - s_last_vol_send_ms) >= 50U)) {
        s_last_vol_send_ms = now;
        s_last_vol_send_val = v;
        char cmd[48];
        snprintf(cmd, sizeof(cmd), "{\"cmd\":\"vol\",\"val\":%d}\n", v);
        bridge_send_raw(cmd);
    }
}

static lv_obj_t *make_ctrl_tile_sz(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                                   lv_coord_t w, lv_coord_t h,
                                   const char *sym, const char *title, const char *sub,
                                   lv_obj_t **out_ic_box, lv_obj_t **out_ic,
                                   lv_obj_t **out_title, lv_obj_t **out_sub)
{
    lv_obj_t *btn = make_press_btn(parent, x, y, w, h, COL_BTN_TOP);
    lv_obj_set_style_bg_grad_dir(btn, LV_GRAD_DIR_NONE, 0);
    lv_obj_set_style_radius(btn, 18, 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(COL_BORDER), 0);

    bool compact = (w < 170 || h < 62);
    lv_coord_t ib_s = compact ? 32 : 38;
    lv_coord_t ib_x = compact ? 10 : 14;
    lv_coord_t ib_y = (h - ib_s) / 2;
    lv_obj_t *ib = make_pill(btn, ib_x, ib_y, ib_s, ib_s, 0x242430, compact ? 11 : 13);
    lv_obj_t *il = make_label(ib, 0, 0, sym, F_NUM_16, COL_TEXT);
    lv_obj_center(il);

    lv_coord_t tx = ib_x + ib_s + (compact ? 8 : 12);
    lv_coord_t ty = compact ? 9 : 14;
    lv_coord_t sy = compact ? 30 : 38;
    lv_obj_t *tl = make_label(btn, tx, ty, title, F_CN, COL_TEXT);
    lv_obj_clear_flag(tl, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *sl = make_label(btn, tx, sy, sub, F_CN, COL_MUTED);
    lv_obj_set_width(sl, w - tx - 8);
    lv_label_set_long_mode(sl, LV_LABEL_LONG_DOT);
    lv_obj_clear_flag(sl, LV_OBJ_FLAG_CLICKABLE);

    if (out_ic_box) *out_ic_box = ib;
    if (out_ic)     *out_ic = il;
    if (out_title)  *out_title = tl;
    if (out_sub)    *out_sub = sl;
    return btn;
}

static lv_obj_t *make_ctrl_tile(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                                const char *sym, const char *title, const char *sub,
                                lv_obj_t **out_ic_box, lv_obj_t **out_ic,
                                lv_obj_t **out_title, lv_obj_t **out_sub)
{
    return make_ctrl_tile_sz(parent, x, y, 210, 68, sym, title, sub,
                             out_ic_box, out_ic, out_title, out_sub);
}

static void build_clock_page(lv_obj_t *pg)
{
    /* 第 1 层：正在播放卡（20, 44, 432×120, 垂直氛围渐变） */
    media_card = make_card(pg, 20, 44, 432, 120);

    media_art = lv_obj_create(media_card);
    lv_obj_set_pos(media_art, 16, 12);
    lv_obj_set_size(media_art, 56, 56);
    lv_obj_set_style_bg_color(media_art, lv_color_hex(COL_SURFACE_2), 0);
    lv_obj_set_style_bg_opa(media_art, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(media_art, 16, 0);
    lv_obj_set_style_border_width(media_art, 0, 0);
    lv_obj_clear_flag(media_art, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *art_ic = make_label(media_art, 0, 0, LV_SYMBOL_AUDIO, F_NUM_24, COL_TEXT);
    lv_obj_center(art_ic);

    lbl_media_ti = make_label(media_card, 86, 14, "未在播放", F_CN, COL_MUTED);
    lv_obj_set_width(lbl_media_ti, 192);
    lv_label_set_long_mode(lbl_media_ti, LV_LABEL_LONG_SCROLL_CIRCULAR);

    lbl_media_ar = make_label(media_card, 86, 40, "打开播放器同步", F_CN, COL_MUTED);
    lv_obj_set_width(lbl_media_ar, 192);
    lv_label_set_long_mode(lbl_media_ar, LV_LABEL_LONG_DOT);

    const char *m_syms[3] = { LV_SYMBOL_PREV, LV_SYMBOL_PLAY, LV_SYMBOL_NEXT };
    int mb_x[3] = { 286, 330, 382 };
    int mb_y[3] = { 22, 18, 22 };
    int mb_s[3] = { 36, 44, 36 };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *mb = make_press_btn(media_card, mb_x[i], mb_y[i], mb_s[i], mb_s[i],
                                      i == 1 ? COL_TEXT : 0x232C3D);
        lv_obj_set_style_radius(mb, mb_s[i] / 2, 0);
        lv_obj_set_style_border_width(mb, 0, 0);
        lv_obj_t *ml = make_label(mb, 0, 0, m_syms[i], F_NUM_16, i == 1 ? 0x0B0B0F : COL_TEXT);
        lv_obj_center(ml);
        if (i == 1) lbl_media_play_ic = ml;
        lv_obj_set_ext_click_area(mb, 8);
        lv_obj_add_event_cb(mb, media_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }

    bar_media = lv_bar_create(media_card);
    lv_obj_set_pos(bar_media, 16, 80);
    lv_obj_set_size(bar_media, 400, 5);
    lv_bar_set_range(bar_media, 0, 100);
    lv_bar_set_value(bar_media, 0, LV_ANIM_OFF);
    lv_obj_set_style_radius(bar_media, 3, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar_media, lv_color_hex(0x262C38), LV_PART_MAIN);
    lv_obj_set_style_radius(bar_media, 3, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(bar_media, lv_color_hex(COL_TEXT), LV_PART_INDICATOR);

    lbl_media_tm = make_label(media_card, 16, 91, "0:00", F_NUM_16, 0x9BA3B8);
    lv_obj_set_width(lbl_media_tm, 90);
    lbl_media_dur = make_label(media_card, 326, 91, "0:00", F_NUM_16, 0x9BA3B8);
    lv_obj_set_width(lbl_media_dur, 90);
    lv_obj_set_style_text_align(lbl_media_dur, LV_TEXT_ALIGN_RIGHT, 0);

    /* 第 2 层：紧凑时钟 + BLE 就绪胶囊（20, 170, 432×44） */
    lv_obj_t *dial = make_card(pg, 20, 170, 432, 44);
    lv_obj_set_style_radius(dial, 16, 0);

    lbl_bigclock = make_label(dial, 20, 7, "--:--", F_NUM_28, COL_TEXT);

    pill_ble = make_pill(dial, 200, 9, 84, 26, 0x22222C, 13);
    lbl_ble = make_label(pill_ble, 0, 0, "BLE 未连", F_CN, COL_MUTED);
    lv_obj_center(lbl_ble);

    lv_obj_t *dpill = make_pill(dial, 294, 9, 120, 26, 0x292011, 13);
    lbl_date = make_label(dpill, 0, 0, "等待同步", F_CN, COL_AMBER);
    lv_obj_center(lbl_date);

    /* 第 3 层：2×2 标准大按钮（210×62，左右严丝合缝对齐） */
    btn_mode = make_ctrl_tile_sz(pg, 20, 222, 210, 62, LV_SYMBOL_CHARGE, "电源模式", "--",
                                 &ic_box_mode, &ic_mode, &lbl_mode_title, &lbl_mode_sub);
    card_set_tint(btn_mode, TINT_BLUE_T, TINT_BLUE_B, TINT_BLUE_BD);
    lv_obj_set_style_bg_color(ic_box_mode, lv_color_hex(0x173459), 0);
    lv_obj_set_style_text_color(ic_mode, lv_color_hex(0x60A5FA), 0);
    lv_obj_add_event_cb(btn_mode, remote_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)0);

    btn_mute = make_ctrl_tile_sz(pg, 242, 222, 210, 62, LV_SYMBOL_VOLUME_MAX, "电脑音频", "正常出声",
                                 &ic_box_mute, &ic_mute, &lbl_mute_title, &lbl_mute_sub);
    lv_obj_add_event_cb(btn_mute, remote_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);

    btn_mon = make_ctrl_tile_sz(pg, 20, 292, 210, 62, LV_SYMBOL_EYE_OPEN, "显示器", "已开启",
                                &ic_box_mon, &ic_mon, &lbl_mon_btn, &lbl_mon_sub);
    lv_obj_add_event_cb(btn_mon, remote_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)2);

    btn_lock = make_ctrl_tile_sz(pg, 242, 292, 210, 62, LV_SYMBOL_POWER, "锁定电脑", "Win+L",
                                 &ic_box_lock, &ic_lock, &lbl_lock_title, &lbl_lock_sub);
    lv_obj_add_event_cb(btn_lock, remote_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)3);
    lv_obj_add_event_cb(btn_lock, remote_btn_cb, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)3);
    apply_lock_btn_ui();

    /* 第 4 层：通栏快捷截图条（20, 362, 432×48） */
    btn_shot = make_press_btn(pg, 20, 362, 432, 48, COL_BTN_TOP);
    lv_obj_set_style_bg_grad_dir(btn_shot, LV_GRAD_DIR_NONE, 0);
    lv_obj_set_style_radius(btn_shot, 18, 0);
    lv_obj_set_style_border_color(btn_shot, lv_color_hex(COL_BORDER), 0);
    ic_box_shot = make_pill(btn_shot, 14, 9, 30, 30, 0x242430, 10);
    ic_shot = make_label(ic_box_shot, 0, 0, LV_SYMBOL_IMAGE, F_NUM_16, COL_TEXT);
    lv_obj_center(ic_shot);
    lbl_shot_title = make_label(btn_shot, 56, 14, "快捷截图", F_CN, COL_TEXT);
    lv_obj_clear_flag(lbl_shot_title, LV_OBJ_FLAG_CLICKABLE);
    lbl_shot_sub = make_label(btn_shot, 292, 15, "Win + Shift + S", F_NUM_16, COL_MUTED);
    lv_obj_set_width(lbl_shot_sub, 124);
    lv_obj_set_style_text_align(lbl_shot_sub, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_clear_flag(lbl_shot_sub, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(btn_shot, remote_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)4);
}

/* ================= 后台页跳卡 + 循环翻页 + 实体按键 ================= */

static void carousel_recenter(int center_idx)
{
    if (!s_pages) return;
    s_recentering = true;
    center_idx = ((center_idx % 4) + 4) % 4;
    s_cur_page = center_idx;

    int prev = (center_idx + 3) % 4;
    int next = (center_idx + 1) % 4;
    int far  = (center_idx + 2) % 4;

    lv_anim_delete(s_pages, NULL);

    lv_obj_clear_flag(pgs[prev], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(pgs[prev], LV_OBJ_FLAG_SNAPPABLE);
    lv_obj_clear_flag(pgs[center_idx], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(pgs[center_idx], LV_OBJ_FLAG_SNAPPABLE);
    lv_obj_clear_flag(pgs[next], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(pgs[next], LV_OBJ_FLAG_SNAPPABLE);

    lv_obj_add_flag(pgs[far], LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(pgs[far], LV_OBJ_FLAG_SNAPPABLE);

    lv_obj_set_pos(pgs[prev], 0, 0);
    lv_obj_set_pos(pgs[center_idx], SCREEN_W, 0);
    lv_obj_set_pos(pgs[next], SCREEN_W * 2, 0);
    lv_obj_set_pos(pgs[far], SCREEN_W, 0);

    lv_obj_update_layout(s_pages);
    lv_obj_scroll_to_x(s_pages, SCREEN_W, LV_ANIM_OFF);
    update_page_dots(center_idx);
    if (btn_bar_media) {
        if (s_media_state == 1 && s_cur_page != 3) lv_obj_clear_flag(btn_bar_media, LV_OBJ_FLAG_HIDDEN);
        else                                       lv_obj_add_flag(btn_bar_media, LV_OBJ_FLAG_HIDDEN);
    }
    s_recentering = false;
}

static void jump_card_cb(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    carousel_recenter(idx);
    recents_close_anim();
}

static void recents_aod_cb(lv_event_t *e)
{
    (void)e;
    recents_close_anim();
    aod_set(true, false);
}

static void scroll_end_snap_cb(lv_event_t *e)
{
    (void)e;
    if (s_recentering || !s_pages) return;
    int32_t sx = lv_obj_get_scroll_x(s_pages);
    if (sx < SCREEN_W / 2) {
        carousel_recenter((s_cur_page + 3) % 4);
    } else if (sx > SCREEN_W + SCREEN_W / 2) {
        carousel_recenter((s_cur_page + 1) % 4);
    } else if (sx != SCREEN_W) {
        lv_obj_scroll_to_x(s_pages, SCREEN_W, LV_ANIM_ON);
    }
}

/* 物理按键全部投递标志位到 LVGL 主线程执行，杜绝跨任务栈溢出与锁竞争 */
#define BTN_PEND_PWR_SHORT  (1U << 0)
#define BTN_PEND_NEXT_PAGE  (1U << 1)
#define BTN_PEND_WIFI_SW    (1U << 2)
static volatile uint8_t s_pend_btn_mask = 0;
static volatile bool s_pend_remote_scr_dirty = false;
static volatile bool s_pend_remote_scr_on = true;
static volatile int  s_pend_remote_bri = -1;
static volatile bool s_pend_remote_note_dirty = false;
static ui_note_t     s_pend_remote_note;

void ui_remote_set_screen(bool on, int brightness_pct)
{
    s_pend_remote_scr_on = on;
    s_pend_remote_bri = brightness_pct;
    s_pend_remote_scr_dirty = true;
}

void ui_remote_get_screen_state(bool *on, int *brightness_pct)
{
    if (on) *on = !s_aod;
    if (brightness_pct) *brightness_pct = s_brightness;
}

void ui_remote_push_note(const ui_note_t *n)
{
    if (!n) return;
    s_pend_remote_note = *n;
    s_pend_remote_note_dirty = true;
}

void ui_btn_pwr_short(void)
{
    s_pend_btn_mask |= BTN_PEND_PWR_SHORT;
}

void ui_btn_next_page(void)
{
    s_pend_btn_mask |= BTN_PEND_NEXT_PAGE;
}

void ui_btn_wifi_switch(void)
{
    s_pend_btn_mask |= BTN_PEND_WIFI_SW;
}

static void handle_pending_buttons_on_lvgl(void)
{
    if (s_pend_remote_note_dirty) {
        s_pend_remote_note_dirty = false;
        ui_note_t note = s_pend_remote_note;
        ui_push_note(&note);
    }

    if (s_pend_remote_scr_dirty) {
        s_pend_remote_scr_dirty = false;
        bool on = s_pend_remote_scr_on;
        int bri = s_pend_remote_bri;
        if (on) {
            if (bri >= 5 && bri <= 100) {
                s_brightness = bri;
                if (s_bri_slider) lv_slider_set_value(s_bri_slider, bri, LV_ANIM_OFF);
                if (lbl_bri_pct) {
                    char buf[12];
                    snprintf(buf, sizeof(buf), "%d%%", bri);
                    label_set_if_changed(lbl_bri_pct, buf);
                }
            }
            if (s_aod) {
                aod_set(false, false);
            } else {
                bsp_display_brightness_set(s_brightness);
                bemfa_notify_screen_changed(true, s_brightness);
            }
        } else {
            if (!s_aod || !s_aod_pwr_lock) {
                aod_set(true, true);
            } else {
                bemfa_notify_screen_changed(false, s_brightness);
            }
        }
    }

    uint8_t m = s_pend_btn_mask;
    if (m == 0) return;
    s_pend_btn_mask = 0;

    if ((m & BTN_PEND_PWR_SHORT) && aod_cover) {
        aod_set(!s_aod, !s_aod);
    }
    if ((m & BTN_PEND_NEXT_PAGE) && s_pages && !s_aod) {
        int32_t sx = lv_obj_get_scroll_x(s_pages);
        if (sx > SCREEN_W + SCREEN_W / 2) {
            carousel_recenter((s_cur_page + 1) % 4);
        } else if (sx < SCREEN_W / 2) {
            carousel_recenter((s_cur_page + 3) % 4);
        } else if (sx != SCREEN_W) {
            carousel_recenter(s_cur_page);
        }
        lv_obj_scroll_to_x(s_pages, SCREEN_W * 2, LV_ANIM_ON);
    }
    if (m & BTN_PEND_WIFI_SW) {
        const char *next_ssid = wifi_switch_next();
        if (lbl_netinfo) {
            char buf[64];
            snprintf(buf, sizeof(buf), "切换: %s...", next_ssid);
            lv_label_set_text(lbl_netinfo, buf);
        }
        if (lbl_q_wifi_sub) label_set_if_changed(lbl_q_wifi_sub, next_ssid);
    }
}

/* ================= 数据刷新（跨任务无锁投递，杜绝 AB-BA 死锁） ================= */

static volatile bool s_pend_bat_dirty  = false;
static volatile int  s_pend_bat_pct    = -1;
static volatile bool s_pend_bat_chg    = false;
static volatile bool s_pend_wifi_dirty = false;
static volatile bool s_pend_wifi_conn  = false;
static volatile bool s_pend_ble_dirty  = false;
static volatile bool s_pend_time_dirty = false;
static volatile bool s_pend_time_ntp   = false;
static char          s_pend_time_str[8] = "";

static void apply_pending_cross_task_ui(void)
{
    if (s_pend_bat_dirty && lbl_bat_pct != NULL) {
        s_pend_bat_dirty = false;
        int pct = s_pend_bat_pct;
        bool charging = s_pend_bat_chg;
        if (charging != s_charging) {
            s_charging = charging;
        }
        if (pct < 0 || pct > 100) {
            label_set_if_changed(lbl_bat_pct, "--");
            label_set_if_changed(lbl_bat_icon, LV_SYMBOL_BATTERY_EMPTY);
            lv_obj_set_style_text_color(lbl_bat_icon, lv_color_hex(COL_MUTED), 0);
            lv_obj_set_style_text_color(lbl_bat_pct, lv_color_hex(COL_MUTED), 0);
        } else {
            char buf[8];
            snprintf(buf, sizeof(buf), "%d%%", pct);
            label_set_if_changed(lbl_bat_pct, buf);
            const char *sym = (charging || pct > 75) ? LV_SYMBOL_BATTERY_3
                            : (pct > 45 ? LV_SYMBOL_BATTERY_2
                            : (pct > 15 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY));
            label_set_if_changed(lbl_bat_icon, sym);
            uint32_t color = charging ? COL_GREEN
                           : (pct < 15 ? COL_RED : (pct < 30 ? COL_AMBER : COL_TEXT));
            lv_obj_set_style_text_color(lbl_bat_icon, lv_color_hex(color), 0);
            lv_obj_set_style_text_color(lbl_bat_pct, lv_color_hex(color), 0);
        }
    }

    if (s_pend_wifi_dirty && lbl_wifi != NULL) {
        s_pend_wifi_dirty = false;
        bool connected = s_pend_wifi_conn;
        lv_obj_set_style_text_color(lbl_wifi,
                                    lv_color_hex(connected ? COL_TEXT : COL_MUTED), 0);
        if (btn_q_wifi) {
            lv_obj_set_style_bg_color(btn_q_wifi,
                                      lv_color_hex(connected ? COL_ACCENT : 0x21212B), 0);
        }
    }

    if (s_pend_ble_dirty && btn_lock != NULL) {
        s_pend_ble_dirty = false;
        apply_lock_btn_ui();
    }

    if (s_pend_time_dirty && lbl_time != NULL) {
        s_pend_time_dirty = false;
        char hhmm[8];
        memcpy(hhmm, s_pend_time_str, sizeof(hhmm));
        hhmm[7] = '\0';
        if (hhmm[0]) {
            if (s_pend_time_ntp) s_ntp_synced = true;
            label_set_if_changed(lbl_time, hhmm);
            if (lbl_bigclock) label_set_if_changed(lbl_bigclock, hhmm);
            if (lbl_rec_badge[3]) label_set_if_changed(lbl_rec_badge[3], hhmm);
        }
        if (!s_has_bridge_date) {
            if (s_slot1_custom) return;
    time_t now = time(NULL);
            struct tm tmb;
            localtime_r(&now, &tmb);
            if (tmb.tm_year + 1900 > 2020) {
                static const char *wds[7] = { "周日", "周一", "周二", "周三", "周四", "周五", "周六" };
                int wd = (tmb.tm_wday >= 0 && tmb.tm_wday < 7) ? tmb.tm_wday : 0;
                char db[32];
                snprintf(db, sizeof(db), "%02d-%02d %s", tmb.tm_mon + 1, tmb.tm_mday, wds[wd]);
                if (lbl_date) label_set_if_changed(lbl_date, db);
                if (lbl_rec_sub[3] && s_media_state == 0) label_set_if_changed(lbl_rec_sub[3], db);
            }
        }
    }
}

void ui_set_battery(int pct, bool charging)
{
    s_pend_bat_pct = pct;
    s_pend_bat_chg = charging;
    s_pend_bat_dirty = true;
    bemfa_notify_battery(pct);
}

void ui_set_wifi(bool connected)
{
    s_pend_wifi_conn = connected;
    s_pend_wifi_dirty = true;
}

void ui_set_ble_hid(bool connected)
{
    s_ble_hid_connected = connected;
    s_pend_ble_dirty = true;
}

void ui_refresh_lock_btn(void)
{
    apply_lock_btn_ui();
}

void ui_show_ip(const char *text)
{
    if (lbl_mode == NULL) return;
    if (!bsp_display_lock(100)) return;
    lv_label_set_text(lbl_mode, text);
    bsp_display_unlock();
}

void ui_set_time(const char *hhmm, bool from_ntp)
{
    if (hhmm && hhmm[0]) {
        strlcpy(s_pend_time_str, hhmm, sizeof(s_pend_time_str));
    }
    if (from_ntp) s_pend_time_ntp = true;
    s_pend_time_dirty = true;
}

static void update_quota_countdown_ui(void)
{
    if (s_slot1_custom) return;
    time_t now = time(NULL);
    bool time_ok = (now > 1700000000L);
    char b5[32] = "--";
    char bw[32] = "--";
    char short5[16] = "--";

    if (time_ok && s_agy_5h_reset > 0) {
        int64_t diff = s_agy_5h_reset - (int64_t)now;
        if (diff <= 0) {
            snprintf(b5, sizeof(b5), "即将重置");
            snprintf(short5, sizeof(short5), "即将");
        } else if (diff < 3600) {
            int mins = (int)((diff + 59) / 60);
            snprintf(b5, sizeof(b5), "%d分后", mins);
            snprintf(short5, sizeof(short5), "%dm", mins);
        } else {
            int hrs = (int)(diff / 3600);
            int mins = (int)((diff % 3600) / 60);
            snprintf(b5, sizeof(b5), "%dh%02dm", hrs, mins);
            snprintf(short5, sizeof(short5), "%dh%02dm", hrs, mins);
        }
    }

    if (time_ok && s_agy_wk_reset > 0) {
        int64_t diff = s_agy_wk_reset - (int64_t)now;
        if (diff <= 0) {
            snprintf(bw, sizeof(bw), "即将重置");
        } else if (diff > 86400) {
            static const char *wds[7] = { "日", "一", "二", "三", "四", "五", "六" };
            time_t rt = (time_t)s_agy_wk_reset;
            struct tm tmb;
            localtime_r(&rt, &tmb);
            int wd = (tmb.tm_wday >= 0 && tmb.tm_wday < 7) ? tmb.tm_wday : 0;
            snprintf(bw, sizeof(bw), "周%s %02d:%02d", wds[wd], tmb.tm_hour, tmb.tm_min);
        } else {
            int hrs = (int)((diff + 3599) / 3600);
            snprintf(bw, sizeof(bw), "%dh后", hrs);
        }
    }

    if (lbl_agy_5h_sub) {
        label_set_if_changed(lbl_agy_5h_sub, b5);
        bool hi = (s_agy_5h_pct > 85);
        lv_obj_set_style_text_color(lbl_agy_5h_sub, lv_color_hex(hi ? COL_AMBER : 0x8EC5FF), 0);
        if (pill_agy_5h) lv_obj_set_style_bg_color(pill_agy_5h, lv_color_hex(hi ? 0x332410 : 0x142842), 0);
    }
    if (lbl_agy_wk_sub) {
        label_set_if_changed(lbl_agy_wk_sub, bw);
        bool hi = (s_agy_wk_pct > 85);
        lv_obj_set_style_text_color(lbl_agy_wk_sub, lv_color_hex(hi ? COL_AMBER : 0x7CE69B), 0);
        if (pill_agy_wk) lv_obj_set_style_bg_color(pill_agy_wk, lv_color_hex(hi ? 0x332410 : 0x132E1E), 0);
    }
    if (lbl_rec_sub[2]) {
        char rbuf[48];
        if (s_agy_5h_pct >= 0) {
            snprintf(rbuf, sizeof(rbuf), "5h %ld%% · %s", (long)s_agy_5h_pct, short5);
        } else {
            snprintf(rbuf, sizeof(rbuf), "AI -- · %s", s_last_mode_str);
        }
        label_set_if_changed(lbl_rec_sub[2], rbuf);
    }
}

void ui_update_data(const ui_data_t *d)
{
    char buf[48];
    record_bridge_sync_time(d->time_str);

    /* --- 槽位 2：支持通用 s2 动态协议 + 向下兼容旧版 wb1/wb2/exp --- */
    if (d->slot2.valid) {
        if (d->slot2.title[0]) {
            strlcpy(s_slot2_title, d->slot2.title, sizeof(s_slot2_title));
            if (lbl_s2_title) label_set_if_changed(lbl_s2_title, s_slot2_title);
        }
        if (lbl_s2_sub1) label_set_if_changed(lbl_s2_sub1, "主项");
        if (lbl_s2_sub2) label_set_if_changed(lbl_s2_sub2, (d->slot2.v2 >= 0) ? "次项" : "--");
        if (d->slot2.v >= 0) {
            snprintf(buf, sizeof(buf), "%ld", (long)d->slot2.v);
            label_set_if_changed(lbl_wb1, buf);
            if (bar_wb1) {
                int bv = (d->slot2.v <= 100) ? (int)d->slot2.v : 100;
                lv_bar_set_value(bar_wb1, bv, LV_ANIM_OFF);
            }
        } else {
            label_set_if_changed(lbl_wb1, "--");
            if (bar_wb1) lv_bar_set_value(bar_wb1, 0, LV_ANIM_OFF);
        }
        if (d->slot2.v2 >= 0) {
            snprintf(buf, sizeof(buf), "%ld", (long)d->slot2.v2);
            label_set_if_changed(lbl_wb2, buf);
            if (bar_wb2) {
                int bv2 = (d->slot2.v2 <= 100) ? (int)d->slot2.v2 : 100;
                lv_bar_set_value(bar_wb2, bv2, LV_ANIM_OFF);
            }
        } else {
            label_set_if_changed(lbl_wb2, "--");
            if (bar_wb2) lv_bar_set_value(bar_wb2, 0, LV_ANIM_OFF);
        }
        if (lbl_wb_total) {
            label_set_if_changed(lbl_wb_total, d->slot2.tag[0] ? d->slot2.tag : "--");
        }
    } else if (d->wb1_points >= 0 || d->wb2_points >= 0 || d->wb_exp_cnt > 0) {
        int32_t w1 = (d->wb1_points >= 0) ? d->wb1_points : 0;
        int32_t w2 = (d->wb2_points >= 0) ? d->wb2_points : 0;
        if (lbl_s2_sub1) label_set_if_changed(lbl_s2_sub1, "主项");
        if (lbl_s2_sub2) label_set_if_changed(lbl_s2_sub2, "次项");
        if (d->wb1_points >= 0) {
            snprintf(buf, sizeof(buf), "%ld", (long)d->wb1_points);
            label_set_if_changed(lbl_wb1, buf);
        } else {
            label_set_if_changed(lbl_wb1, "--");
        }
        if (d->wb2_points >= 0) {
            snprintf(buf, sizeof(buf), "%ld", (long)d->wb2_points);
            label_set_if_changed(lbl_wb2, buf);
        } else {
            label_set_if_changed(lbl_wb2, "--");
        }
        if (lbl_wb_total) {
            snprintf(buf, sizeof(buf), "%ld", (long)(w1 + w2));
            label_set_if_changed(lbl_wb_total, buf);
        }
        if (bar_wb1 && bar_wb2) {
            int32_t sum = w1 + w2;
            lv_bar_set_value(bar_wb1, sum > 0 ? (int)((w1 * 100LL) / sum) : 0, LV_ANIM_OFF);
            lv_bar_set_value(bar_wb2, sum > 0 ? (int)((w2 * 100LL) / sum) : 0, LV_ANIM_OFF);
        }
    }

    /* --- 槽位 1：支持通用 s1 动态协议 + 向下兼容旧版 a5/aw/a5r/awr --- */
    if (d->slot1.valid) {
        s_slot1_custom = true;
        if (d->slot1.title[0]) {
            strlcpy(s_slot1_title, d->slot1.title, sizeof(s_slot1_title));
            if (lbl_s1_title) label_set_if_changed(lbl_s1_title, s_slot1_title);
        }
        if (lbl_s1_title2) label_set_if_changed(lbl_s1_title2, "次进度");
        s_agy_5h_pct = d->slot1.v;
        s_agy_wk_pct = d->slot1.v2;
        const char *tag_txt = d->slot1.tag[0] ? d->slot1.tag : "正常";
        quota_set(lbl_agy_5h, arc_agy_5h, lbl_agy_5h_st, d->slot1.v, COL_ACCENT, tag_txt);
        quota_set(lbl_agy_wk, arc_agy_wk, lbl_agy_wk_st, d->slot1.v2, COL_GREEN, tag_txt);
        if (lbl_agy_5h_sub) label_set_if_changed(lbl_agy_5h_sub, d->slot1.sub[0] ? d->slot1.sub : "主进度");
        if (lbl_agy_wk_sub) label_set_if_changed(lbl_agy_wk_sub, d->slot1.tag[0] ? d->slot1.tag : "--");
        if (d->pc_mode[0]) strlcpy(s_last_mode_str, d->pc_mode, sizeof(s_last_mode_str));
    } else if (d->agy_5h >= 0 || d->agy_wk >= 0 || d->agy_5h_reset > 0 || d->agy_wk_reset > 0) {
        s_slot1_custom = false;
        if (lbl_s1_title) label_set_if_changed(lbl_s1_title, "指标 1");
        if (lbl_s1_title2) label_set_if_changed(lbl_s1_title2, "次进度");
        s_agy_5h_pct = d->agy_5h;
        s_agy_wk_pct = d->agy_wk;
        if (d->agy_5h_reset > 0) s_agy_5h_reset = d->agy_5h_reset;
        else if (d->agy_5h < 0) s_agy_5h_reset = -1;
        if (d->agy_wk_reset > 0) s_agy_wk_reset = d->agy_wk_reset;
        else if (d->agy_wk < 0) s_agy_wk_reset = -1;

        quota_set(lbl_agy_5h, arc_agy_5h, lbl_agy_5h_st, d->agy_5h, COL_ACCENT, "额度充裕");
        quota_set(lbl_agy_wk, arc_agy_wk, lbl_agy_wk_st, d->agy_wk, COL_GREEN,  "正常消耗");
        if (d->pc_mode[0]) strlcpy(s_last_mode_str, d->pc_mode, sizeof(s_last_mode_str));
        update_quota_countdown_ui();
    } else {
        if (d->pc_mode[0]) strlcpy(s_last_mode_str, d->pc_mode, sizeof(s_last_mode_str));
    }

    /* VPN 卡片 + 4 格延迟信号柱 */
    if (d->vpn_on == 1) {
        card_set_tint(card_vpn, TINT_GREEN_T, TINT_GREEN_B, TINT_GREEN_BD);
        if (pill_vpn_st) lv_obj_set_style_bg_color(pill_vpn_st, lv_color_hex(0x143624), 0);
        label_set_if_changed(lbl_vpn_state, "已连");
        lv_obj_set_style_text_color(lbl_vpn_state, lv_color_hex(COL_GREEN), 0);
        if (d->vpn_ms >= 0) {
            snprintf(buf, sizeof(buf), "%ld ms", (long)d->vpn_ms);
            label_set_if_changed(lbl_vpn_ms, buf);
            int q = (d->vpn_ms < 80) ? 4 : (d->vpn_ms < 160 ? 3 : (d->vpn_ms < 300 ? 2 : 1));
            uint32_t qc = (q >= 3) ? COL_GREEN : (q == 2 ? COL_AMBER : COL_RED);
            set_signal_bars(bar_vpn, q, qc);
        } else {
            label_set_if_changed(lbl_vpn_ms, "-- ms");
            set_signal_bars(bar_vpn, 0, COL_MUTED);
        }
    } else if (d->vpn_on == 0) {
        card_set_tint(card_vpn, TINT_RED_T, TINT_RED_B, TINT_RED_BD);
        if (pill_vpn_st) lv_obj_set_style_bg_color(pill_vpn_st, lv_color_hex(0x3D1920), 0);
        label_set_if_changed(lbl_vpn_state, "未连");
        lv_obj_set_style_text_color(lbl_vpn_state, lv_color_hex(0xFF6B63), 0);
        label_set_if_changed(lbl_vpn_ms, "-- ms");
        set_signal_bars(bar_vpn, 0, COL_RED);
    } else {
        card_set_tint(card_vpn, COL_CARD_TOP, COL_CARD_BOT, COL_BORDER);
        if (pill_vpn_st) lv_obj_set_style_bg_color(pill_vpn_st, lv_color_hex(0x22222C), 0);
        label_set_if_changed(lbl_vpn_state, "--");
        lv_obj_set_style_text_color(lbl_vpn_state, lv_color_hex(COL_MUTED), 0);
        label_set_if_changed(lbl_vpn_ms, "-- ms");
        set_signal_bars(bar_vpn, 0, COL_MUTED);
    }

    if (d->pc_mode[0]) apply_mode_colors(d->pc_mode);
    snprintf(buf, sizeof(buf), "%.1f W", (double)d->pc_power_w);
    label_set_if_changed(lbl_power, buf);
    {
        float pw = d->pc_power_w;
        int lvl = (pw < 5.0f) ? 0 : (pw < 30.0f ? 1 : (pw < 60.0f ? 2 : (pw < 100.0f ? 3 : 4)));
        uint32_t pc = (lvl >= 4) ? COL_RED : (lvl == 3 ? COL_AMBER : COL_ACCENT);
        set_signal_bars(bar_pwr, lvl, pc);
    }

    if (d->date_str[0]) {
        s_has_bridge_date = true;
        if (lbl_date) label_set_if_changed(lbl_date, d->date_str);
        if (lbl_rec_sub[3] && s_media_state == 0) label_set_if_changed(lbl_rec_sub[3], d->date_str);
    }

    if (d->pc_muted >= 0) {
        bool muted = (d->pc_muted != 0);
        if (muted != s_pc_muted) apply_mute_ui(muted);
    }

    if (s_pc_mon_off != d->pc_mon_off) {
        s_pc_mon_off = d->pc_mon_off;
        if (btn_mon) {
            card_set_tint(btn_mon,
                s_pc_mon_off ? TINT_BLUE_T : COL_BTN_TOP,
                s_pc_mon_off ? TINT_BLUE_B : COL_BTN_BOT,
                s_pc_mon_off ? TINT_BLUE_BD : 0x2A2A36);
        }
        if (ic_box_mon) lv_obj_set_style_bg_color(ic_box_mon, lv_color_hex(s_pc_mon_off ? 0x173459 : 0x242430), 0);
        if (ic_mon) {
            label_set_if_changed(ic_mon, s_pc_mon_off ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN);
            lv_obj_set_style_text_color(ic_mon, lv_color_hex(s_pc_mon_off ? 0x60A5FA : COL_TEXT), 0);
        }
        if (lbl_mon_btn) label_set_if_changed(lbl_mon_btn, s_pc_mon_off ? "唤醒屏幕" : "显示器");
        if (lbl_mon_sub) {
            label_set_if_changed(lbl_mon_sub, s_pc_mon_off ? "已熄屏" : "已开启");
            lv_obj_set_style_text_color(lbl_mon_sub,
                lv_color_hex(s_pc_mon_off ? 0x60A5FA : COL_MUTED), 0);
        }
    }

    if (d->pc_locked >= 0) {
        bool locked = (d->pc_locked != 0);
        if (locked != s_pc_locked) {
            s_pc_locked = locked;
            if (!locked) {
                s_unlock_confirm = false;
                s_unlock_confirm_deadline = 0;
                s_unlocking_until = 0;
            }
            apply_lock_btn_ui();
            bemfa_notify_pc_locked(s_pc_locked);
        }
    }

    if (d->pc_vol >= 0 && d->pc_vol <= 100 && d->pc_vol != s_pc_vol) {
        s_pc_vol = d->pc_vol;
        if (s_vol_slider && !lv_obj_has_state(s_vol_slider, LV_STATE_PRESSED)) {
            lv_slider_set_value(s_vol_slider, s_pc_vol, LV_ANIM_OFF);
        }
        if (lbl_vol_pct) {
            char vbuf[12];
            snprintf(vbuf, sizeof(vbuf), "%d%%", s_pc_vol);
            label_set_if_changed(lbl_vol_pct, vbuf);
        }
    }

    if (lbl_home_exp) {
        if (d->slot2.valid) {
            const char *sub_txt = d->slot2.sub[0] ? d->slot2.sub : "数据已同步";
            label_set_if_changed(lbl_home_exp, sub_txt);
            lv_obj_set_style_text_color(lbl_home_exp, lv_color_hex(COL_TEXT), 0);
            if (exp_footer) {
                lv_obj_set_style_bg_color(exp_footer, lv_color_hex(COL_SURFACE_2), 0);
                lv_obj_set_style_border_color(exp_footer, lv_color_hex(COL_BORDER), 0);
            }
        } else if (d->wb_exp_cnt > 0) {
            bool red = (d->wb_exp[0].days <= 3);
            if (d->wb_exp[0].days <= 0) snprintf(buf, sizeof(buf), "今日到期 · %ld分", (long)d->wb_exp[0].rem);
            else snprintf(buf, sizeof(buf), "%ld天后 · %ld分", (long)d->wb_exp[0].days, (long)d->wb_exp[0].rem);
            label_set_if_changed(lbl_home_exp, buf);
            lv_obj_set_style_text_color(lbl_home_exp, lv_color_hex(red ? 0xFF6B63 : COL_AMBER), 0);
            if (exp_footer) {
                lv_obj_set_style_bg_color(exp_footer, lv_color_hex(red ? 0x261317 : 0x211A10), 0);
                lv_obj_set_style_border_color(exp_footer, lv_color_hex(red ? 0x4D2129 : 0x3D2E16), 0);
            }
        } else if (d->wb1_points >= 0 || d->wb2_points >= 0) {
            label_set_if_changed(lbl_home_exp, "临期: 暂无");
            lv_obj_set_style_text_color(lbl_home_exp, lv_color_hex(COL_MUTED), 0);
            if (exp_footer) {
                lv_obj_set_style_bg_color(exp_footer, lv_color_hex(COL_SURFACE_2), 0);
                lv_obj_set_style_border_color(exp_footer, lv_color_hex(COL_BORDER), 0);
            }
        }
    }

    if (lbl_rec_badge[2]) {
        snprintf(buf, sizeof(buf), "%.0fW", (double)d->pc_power_w);
        label_set_if_changed(lbl_rec_badge[2], buf);
    }

    if (lbl_notice && s_note_hist_cnt == 0) {
        char nbuf[96];
        uint32_t ncol = COL_GREEN;
        if (!s_bridge_online && bridge_last_rx_age_ms() >= 10000) {
            snprintf(nbuf, sizeof(nbuf), "数据桥未连接 · 检查热点/USB");
            ncol = COL_AMBER;
        } else if (s_agy_5h_pct >= 85 || s_agy_wk_pct >= 85) {
            snprintf(nbuf, sizeof(nbuf), "%s 已用超 85%%", s_slot1_title);
            ncol = COL_RED;
        } else if (d->wb_exp_cnt > 0 && d->wb_exp[0].days <= 3) {
            snprintf(nbuf, sizeof(nbuf), "%s %ld天后到期 %ld分",
                     s_slot2_title, (long)d->wb_exp[0].days, (long)d->wb_exp[0].rem);
            ncol = COL_RED;
        } else {
            snprintf(nbuf, sizeof(nbuf), "数据桥正常 · %s %.1fW",
                     d->pc_mode[0] ? d->pc_mode : "在线", (double)d->pc_power_w);
            ncol = COL_GREEN;
        }
        label_set_if_changed(lbl_notice, nbuf);
        if (dot_notice) lv_obj_set_style_bg_color(dot_notice, lv_color_hex(ncol), 0);
    }
}

static void update_media_progress_ui(void)
{
    int32_t cur_pos = s_media_pos;
    if (s_media_state == 1 && s_media_rx_tick > 0) {
        uint32_t dt = (lv_tick_get() - s_media_rx_tick) / 1000U;
        cur_pos += (int32_t)dt;
    }
    if (s_media_dur > 0 && cur_pos > s_media_dur) cur_pos = s_media_dur;
    if (cur_pos < 0) cur_pos = 0;

    if (bar_media) {
        int pct = (s_media_state != 0 && s_media_dur > 0) ? (int)((cur_pos * 100LL) / s_media_dur) : 0;
        if (pct > 100) pct = 100;
        lv_bar_set_value(bar_media, pct, LV_ANIM_OFF);
    }
    if (lbl_media_tm) {
        char tb[16];
        if (s_media_state != 0 && s_media_dur > 0) {
            snprintf(tb, sizeof(tb), "%ld:%02ld", (long)(cur_pos / 60), (long)(cur_pos % 60));
        } else {
            snprintf(tb, sizeof(tb), "0:00");
        }
        label_set_if_changed(lbl_media_tm, tb);
    }
    if (lbl_media_dur) {
        char db[16];
        if (s_media_state != 0 && s_media_dur > 0) {
            snprintf(db, sizeof(db), "%ld:%02ld", (long)(s_media_dur / 60), (long)(s_media_dur % 60));
        } else {
            snprintf(db, sizeof(db), "0:00");
        }
        label_set_if_changed(lbl_media_dur, db);
    }
}

void ui_update_media(const ui_media_t *m)
{
    if (!m) return;
    s_media_state = m->state;
    s_media_pos = m->pos;
    s_media_dur = m->dur;
    s_media_rx_tick = lv_tick_get();
    strlcpy(s_media_title, m->title, sizeof(s_media_title));
    strlcpy(s_media_artist, m->artist, sizeof(s_media_artist));

    uint32_t art_c = COL_SURFACE_2, top_c = COL_CARD_TOP;
    if (m->state != 0) media_hash_colors(m->title, &art_c, &top_c);

    if (media_card) {
        card_set_tint(media_card, top_c, COL_CARD_BOT, COL_BORDER);
    }
    if (media_art) {
        lv_obj_set_style_bg_color(media_art, lv_color_hex(art_c), 0);
    }
    if (lbl_media_ti) {
        label_set_if_changed(lbl_media_ti,
            (m->state != 0 && m->title[0]) ? m->title : "未在播放");
        lv_obj_set_style_text_color(lbl_media_ti,
            lv_color_hex(m->state != 0 ? COL_TEXT : COL_MUTED), 0);
    }
    if (lbl_media_ar) {
        label_set_if_changed(lbl_media_ar,
            (m->state != 0 && m->artist[0]) ? m->artist : (m->state != 0 ? "正在播放" : "打开播放器同步"));
    }
    if (lbl_media_play_ic) {
        lv_label_set_text(lbl_media_play_ic, m->state == 1 ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    }
    if (lbl_bar_media_txt) {
        label_set_if_changed(lbl_bar_media_txt, m->title[0] ? m->title : "播放中");
    }
    if (btn_bar_media) {
        if (m->state == 1 && s_cur_page != 3) lv_obj_clear_flag(btn_bar_media, LV_OBJ_FLAG_HIDDEN);
        else                                   lv_obj_add_flag(btn_bar_media, LV_OBJ_FLAG_HIDDEN);
    }
    if (lbl_rec_sub[3]) {
        if (m->state != 0 && m->title[0]) {
            char rb[120];
            if (m->artist[0]) snprintf(rb, sizeof(rb), "%s - %s", m->title, m->artist);
            else              snprintf(rb, sizeof(rb), "%s", m->title);
            label_set_if_changed(lbl_rec_sub[3], rb);
        } else {
            label_set_if_changed(lbl_rec_sub[3], "电脑未在播放");
        }
    }
    update_media_progress_ui();
}

void ui_update_devices(const ui_devs_t *devs)
{
    if (!devs) return;
    record_bridge_sync_time(NULL);
    uint8_t cnt = devs->cnt;
    if (cnt > UI_DEV_MAX) cnt = UI_DEV_MAX;

    char buf[32];
    if (lbl_dev_cnt) {
        if (cnt > 0) snprintf(buf, sizeof(buf), "已连 %u 台", (unsigned)cnt);
        else snprintf(buf, sizeof(buf), "暂无设备");
        label_set_if_changed(lbl_dev_cnt, buf);
    }
    if (card_dev_empty) {
        if (cnt == 0) lv_obj_clear_flag(card_dev_empty, LV_OBJ_FLAG_HIDDEN);
        else          lv_obj_add_flag(card_dev_empty, LV_OBJ_FLAG_HIDDEN);
    }

    for (int i = 0; i < UI_DEV_MAX; i++) {
        if (!card_dev[i]) continue;
        if (i < cnt) {
            const ui_dev_item_t *it = &devs->items[i];
            lv_obj_clear_flag(card_dev[i], LV_OBJ_FLAG_HIDDEN);

            const char *sym = LV_SYMBOL_USB;
            const char *sub = "USB 外设";
            uint32_t ic_bg = 0x332612, ic_fg = COL_AMBER;
            uint32_t c_top = COL_CARD_TOP, c_bot = COL_CARD_BOT, c_bd = COL_BORDER;

            if (it->type == UI_DEV_BT) {
                sym = LV_SYMBOL_BLUETOOTH;
                sub = "蓝牙设备";
                ic_bg = 0x153152; ic_fg = 0x60A5FA;
                c_top = TINT_BLUE_T; c_bot = TINT_BLUE_B; c_bd = TINT_BLUE_BD;
            } else if (it->type == UI_DEV_MON) {
                sym = LV_SYMBOL_IMAGE;
                sub = "外接显示器";
                ic_bg = 0x143624; ic_fg = COL_GREEN;
                c_top = TINT_GREEN_T; c_bot = TINT_GREEN_B; c_bd = TINT_GREEN_BD;
            } else if (it->type == UI_DEV_AUDIO) {
                sym = LV_SYMBOL_AUDIO;
                sub = "音频设备";
                ic_bg = 0x162C38; ic_fg = 0x5AC8FA;
            }

            card_set_tint(card_dev[i], c_top, c_bot, c_bd);
            if (box_dev_ic[i]) lv_obj_set_style_bg_color(box_dev_ic[i], lv_color_hex(ic_bg), 0);
            if (lbl_dev_ic[i]) {
                label_set_if_changed(lbl_dev_ic[i], sym);
                lv_obj_set_style_text_color(lbl_dev_ic[i], lv_color_hex(ic_fg), 0);
            }
            if (lbl_dev_name[i]) label_set_if_changed(lbl_dev_name[i], it->name);
            if (lbl_dev_sub[i])  label_set_if_changed(lbl_dev_sub[i], sub);

            if (pill_dev_st[i] && lbl_dev_st[i]) {
                if (it->battery >= 0) {
                    uint32_t b_bg = (it->battery < 20) ? 0x3A191F : (it->battery < 50 ? 0x382913 : 0x143624);
                    uint32_t b_bd = (it->battery < 20) ? 0x5A232C : (it->battery < 50 ? 0x5C421C : 0x1E4431);
                    uint32_t b_fg = (it->battery < 20) ? COL_RED  : (it->battery < 50 ? COL_AMBER : COL_GREEN);
                    s_dev_st_cols[i] = b_fg;
                    lv_obj_set_style_bg_color(pill_dev_st[i], lv_color_hex(b_bg), 0);
                    lv_obj_set_style_border_color(pill_dev_st[i], lv_color_hex(b_bd), 0);
                    lv_obj_set_style_text_font(lbl_dev_st[i], F_NUM_16, 0);
                    lv_obj_set_style_text_color(lbl_dev_st[i], lv_color_hex(s_bridge_online ? b_fg : COL_DIM), 0);
                    snprintf(buf, sizeof(buf), "%d%%", (int)it->battery);
                    label_set_if_changed(lbl_dev_st[i], buf);
                    if (bar_dev_bat[i]) {
                        lv_bar_set_value(bar_dev_bat[i], it->battery, LV_ANIM_OFF);
                        lv_obj_set_style_bg_color(bar_dev_bat[i],
                            lv_color_hex(s_bridge_online ? b_fg : COL_DIM), LV_PART_INDICATOR);
                    }
                } else {
                    s_dev_st_cols[i] = COL_MUTED;
                    lv_obj_set_style_bg_color(pill_dev_st[i], lv_color_hex(0x1B1B24), 0);
                    lv_obj_set_style_border_color(pill_dev_st[i], lv_color_hex(0x2A2A36), 0);
                    lv_obj_set_style_text_font(lbl_dev_st[i], F_CN, 0);
                    lv_obj_set_style_text_color(lbl_dev_st[i], lv_color_hex(s_bridge_online ? COL_MUTED : COL_DIM), 0);
                    label_set_if_changed(lbl_dev_st[i], "已连接");
                    if (bar_dev_bat[i]) {
                        lv_bar_set_value(bar_dev_bat[i], 100, LV_ANIM_OFF);
                        lv_obj_set_style_bg_color(bar_dev_bat[i],
                            lv_color_hex(s_bridge_online ? COL_ACCENT : COL_DIM), LV_PART_INDICATOR);
                    }
                }
            }
        } else {
            lv_obj_add_flag(card_dev[i], LV_OBJ_FLAG_HIDDEN);
        }
    }

    if (lbl_rec_badge[0] && lbl_rec_sub[0]) {
        snprintf(buf, sizeof(buf), "%u 台", (unsigned)cnt);
        label_set_if_changed(lbl_rec_badge[0], buf);
        label_set_if_changed(lbl_rec_sub[0], cnt > 0 ? devs->items[0].name : "暂无外接设备");
    }
}

static volatile uint32_t s_lvgl_heartbeat = 0;

uint32_t ui_get_heartbeat(void)
{
    return s_lvgl_heartbeat;
}

static void ui_housekeep_timer_cb(lv_timer_t *t)
{
    (void)t;
    s_lvgl_heartbeat++;
    handle_pending_buttons_on_lvgl();
    apply_pending_cross_task_ui();
    static uint8_t s_div = 0;
    if (++s_div < 20) return; /* 50ms 响应按键，其余低频巡检保持 1 秒周期 */
    s_div = 0;
    if (!s_aod || s_island_woke_aod) {
        update_quota_countdown_ui();
        update_media_progress_ui();
    }

    uint32_t age = bridge_last_rx_age_ms();
    bool online = (age < 10000);
    bool lock_dirty = false;
    uint32_t now = lv_tick_get();
    if (s_unlock_confirm && (int32_t)(now - s_unlock_confirm_deadline) >= 0) {
        s_unlock_confirm = false;
        s_unlock_confirm_deadline = 0;
        lock_dirty = true;
    }
    if (s_unlocking_until != 0 && (int32_t)(now - s_unlocking_until) >= 0) {
        s_unlocking_until = 0;
        lock_dirty = true;
    }
    if (lock_dirty) apply_lock_btn_ui();

    if (online != s_bridge_online) {
        s_bridge_online = online;
        if (!online && s_has_synced_once && !s_aod) {
            s_bridge_auto_slept = true;
            aod_set(true, true);
        } else if (online && s_bridge_auto_slept) {
            s_bridge_auto_slept = false;
            if (s_aod) aod_set(false, false);
        }
        if (dot_bridge) {
            lv_obj_set_style_bg_color(dot_bridge,
                lv_color_hex(online ? COL_GREEN : COL_AMBER), 0);
        }
        if (lbl_offline) {
            if (online) lv_obj_add_flag(lbl_offline, LV_OBJ_FLAG_HIDDEN);
            else        lv_obj_clear_flag(lbl_offline, LV_OBJ_FLAG_HIDDEN);
        }
        uint32_t num_col = online ? COL_TEXT : COL_DIM;
        if (lbl_power)    lv_obj_set_style_text_color(lbl_power,    lv_color_hex(num_col), 0);
        if (lbl_vpn_ms)   lv_obj_set_style_text_color(lbl_vpn_ms,   lv_color_hex(num_col), 0);
        if (lbl_wb1)      lv_obj_set_style_text_color(lbl_wb1,      lv_color_hex(num_col), 0);
        if (lbl_wb2)      lv_obj_set_style_text_color(lbl_wb2,      lv_color_hex(num_col), 0);
        if (lbl_agy_5h)   lv_obj_set_style_text_color(lbl_agy_5h,   lv_color_hex(num_col), 0);
        if (lbl_agy_wk)   lv_obj_set_style_text_color(lbl_agy_wk,   lv_color_hex(num_col), 0);
        if (lbl_wb_total) lv_obj_set_style_text_color(lbl_wb_total, lv_color_hex(online ? COL_MUTED : COL_DIM), 0);
        if (lbl_dev_cnt)  lv_obj_set_style_text_color(lbl_dev_cnt,  lv_color_hex(online ? 0x60A5FA : COL_DIM), 0);
        for (int i = 0; i < UI_DEV_MAX; i++) {
            if (lbl_dev_st[i]) {
                lv_obj_set_style_text_color(lbl_dev_st[i],
                    lv_color_hex(online ? s_dev_st_cols[i] : COL_DIM), 0);
            }
        }

        if (lbl_notice && s_note_hist_cnt == 0) {
            if (!online) {
                char obuf[48];
                if (s_has_synced_once && s_last_sync_hhmm[0]) {
                    snprintf(obuf, sizeof(obuf), "离线 · 同步于 %s", s_last_sync_hhmm);
                } else {
                    snprintf(obuf, sizeof(obuf), "等待电脑数据桥连接");
                }
                label_set_if_changed(lbl_notice, obuf);
                if (dot_notice) lv_obj_set_style_bg_color(dot_notice, lv_color_hex(COL_AMBER), 0);
            } else {
                label_set_if_changed(lbl_notice, "系统运行正常");
                if (dot_notice) lv_obj_set_style_bg_color(dot_notice, lv_color_hex(COL_GREEN), 0);
            }
        }
    }

    /* 像素微移：每 60s 在严格 2px 对齐的 {-2,0,2} 环形轨迹上微移，匹配 CO5300 2px 对齐且防烧屏 */
    static const int8_t shift_dx[8] = { -2, 0, 2, 2, 2, 0, -2, -2 };
    static const int8_t shift_dy[8] = { -2, -2, -2, 0, 2, 2, 2, 0 };
    uint32_t now_tick = lv_tick_get();
    if (s_pages && (uint32_t)(now_tick - s_last_shift_ms) >= 60000U) {
        s_last_shift_ms = now_tick;
        s_shift_idx = (uint8_t)((s_shift_idx + 1U) & 7U);
        lv_obj_set_style_translate_x(s_pages, shift_dx[s_shift_idx], 0);
        lv_obj_set_style_translate_y(s_pages, shift_dy[s_shift_idx], 0);
    }

    if (s_idle_stage != 0) {
        burn_aod_reset();
    }
}

/* ================= 灵动岛提醒与历史抽屉 ================= */

static uint32_t note_level_col(uint8_t lv)
{
    if (lv == 1) return COL_GREEN;
    if (lv == 2) return COL_RED;
    return COL_ACCENT;
}

static void island_show_next(void);

static void island_hide_ready_cb(lv_anim_t *a)
{
    (void)a;
    if (island_box) lv_obj_add_flag(island_box, LV_OBJ_FLAG_HIDDEN);
    s_island_active = false;
    island_show_next();
}

static void island_dismiss(void)
{
    if (!island_box || !s_island_active) return;
    if (s_island_timer) lv_timer_pause(s_island_timer);
    if (island_prog) lv_anim_delete(island_prog, (lv_anim_exec_xcb_t)lv_obj_set_width);
    lv_anim_delete(island_box, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, island_box);
    lv_anim_set_values(&a, lv_obj_get_y(island_box), -92);
    lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_set_time(&a, 180);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
    lv_anim_set_ready_cb(&a, island_hide_ready_cb);
    lv_anim_start(&a);
}

static void island_timer_cb(lv_timer_t *t)
{
    (void)t;
    island_dismiss();
}

static lv_point_t s_isl_pt;
static void island_touch_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    if (code == LV_EVENT_PRESSED && indev) {
        lv_indev_get_point(indev, &s_isl_pt);
    } else if (code == LV_EVENT_PRESSING && indev) {
        lv_point_t cur;
        lv_indev_get_point(indev, &cur);
        if (cur.y - s_isl_pt.y < -16) {
            lv_indev_reset(indev, NULL);
            island_dismiss();
        }
    } else if (code == LV_EVENT_CLICKED) {
        island_dismiss();
    }
}

static void island_show_next(void)
{
    if (!island_box || s_island_active) return;
    if (s_note_q_cnt <= 0) {
        if (s_island_woke_aod) {
            s_island_woke_aod = false;
            if (s_aod) bsp_display_brightness_set(0);
            ui_set_power_profile(s_aod);
        }
        return;
    }

    ui_note_t n = s_note_q[s_note_q_head];
    s_note_q_head = (s_note_q_head + 1) % NOTE_Q_CAP;
    s_note_q_cnt--;

    if (s_aod && !s_aod_pwr_lock) {
        s_island_woke_aod = true;
        ui_set_power_profile(false);
        bsp_display_brightness_set(30);
    }

    uint32_t col = note_level_col(n.level);
    lv_obj_set_style_bg_color(island_dot, lv_color_hex(col), 0);
    lv_obj_set_style_border_color(island_box, lv_color_hex(col), 0);
    label_set_if_changed(island_title, n.title[0] ? n.title : "系统提醒");
    label_set_if_changed(island_age, "刚刚");
    label_set_if_changed(island_body, n.text[0] ? n.text : "完成");

    s_island_active = true;
    lv_obj_clear_flag(island_box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(island_box);

    lv_anim_delete(island_box, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, island_box);
    lv_anim_set_values(&a, -92, 10);
    lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_set_time(&a, 240);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);

    /* 底部 2px 倒计时细线动画（极小脏区，零掉帧） */
    if (island_prog) {
        lv_anim_delete(island_prog, (lv_anim_exec_xcb_t)lv_obj_set_width);
        lv_obj_set_style_bg_color(island_prog, lv_color_hex(col), 0);
        lv_obj_set_width(island_prog, 340);
        lv_anim_t pa;
        lv_anim_init(&pa);
        lv_anim_set_var(&pa, island_prog);
        lv_anim_set_values(&pa, 340, 0);
        lv_anim_set_exec_cb(&pa, (lv_anim_exec_xcb_t)lv_obj_set_width);
        lv_anim_set_time(&pa, 6000);
        lv_anim_start(&pa);
    }

    if (!s_island_timer) {
        s_island_timer = lv_timer_create(island_timer_cb, 6000, NULL);
    } else {
        lv_timer_set_period(s_island_timer, 6000);
        lv_timer_reset(s_island_timer);
        lv_timer_resume(s_island_timer);
    }
}

void ui_push_note(const ui_note_t *n)
{
    if (!n) return;
    int move = (s_note_hist_cnt < NOTE_HIST_CAP) ? s_note_hist_cnt : (NOTE_HIST_CAP - 1);
    for (int i = move; i > 0; i--) s_note_hist[i] = s_note_hist[i - 1];
    s_note_hist[0] = *n;
    if (s_note_hist_cnt < NOTE_HIST_CAP) s_note_hist_cnt++;

    if (lbl_notice) {
        char buf[140];
        snprintf(buf, sizeof(buf), "%s: %s",
                 n->title[0] ? n->title : "通知", n->text[0] ? n->text : "");
        label_set_if_changed(lbl_notice, buf);
        if (dot_notice) lv_obj_set_style_bg_color(dot_notice, lv_color_hex(note_level_col(n->level)), 0);
    }

    s_unread_notes++;
    if (dot_unread) lv_obj_clear_flag(dot_unread, LV_OBJ_FLAG_HIDDEN);

    if (s_aod && s_aod_pwr_lock) {
        return;
    }

    if (s_note_q_cnt < NOTE_Q_CAP) {
        s_note_q[s_note_q_tail] = *n;
        s_note_q_tail = (s_note_q_tail + 1) % NOTE_Q_CAP;
        s_note_q_cnt++;
    }
    if (!s_island_active) {
        island_show_next();
    }
}

static void note_hist_close_cb(lv_event_t *e)
{
    (void)e;
    if (note_hist_overlay) lv_obj_add_flag(note_hist_overlay, LV_OBJ_FLAG_HIDDEN);
}

static void note_hist_open(void)
{
    if (!note_hist_overlay) return;
    for (int i = 0; i < NOTE_HIST_CAP; i++) {
        if (i < s_note_hist_cnt) {
            char line[144];
            snprintf(line, sizeof(line), "%s · %s",
                     s_note_hist[i].title[0] ? s_note_hist[i].title : "通知",
                     s_note_hist[i].text[0] ? s_note_hist[i].text : "");
            label_set_if_changed(note_hist_lbls[i], line);
            lv_obj_set_style_text_color(note_hist_lbls[i], lv_color_hex(COL_TEXT), 0);
            lv_obj_set_style_bg_color(note_hist_dots[i],
                lv_color_hex(note_level_col(s_note_hist[i].level)), 0);
        } else {
            label_set_if_changed(note_hist_lbls[i], i == 0 ? "暂无历史提醒" : "--");
            lv_obj_set_style_text_color(note_hist_lbls[i], lv_color_hex(COL_MUTED), 0);
            lv_obj_set_style_bg_color(note_hist_dots[i], lv_color_hex(0x2E2E38), 0);
        }
    }
    lv_obj_clear_flag(note_hist_overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(note_hist_overlay);
}

static void build_island_and_history(lv_obj_t *scr)
{
    island_box = lv_obj_create(lv_layer_top());
    lv_obj_set_pos(island_box, 48, -92);
    lv_obj_set_size(island_box, 376, 74);
    lv_obj_set_style_bg_color(island_box, lv_color_hex(0x15151E), 0);
    lv_obj_set_style_bg_opa(island_box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(island_box, 24, 0);
    lv_obj_set_style_border_width(island_box, 1, 0);
    lv_obj_set_style_border_color(island_box, lv_color_hex(COL_GREEN), 0);
    lv_obj_set_style_shadow_width(island_box, 0, 0);
    lv_obj_set_style_pad_all(island_box, 0, 0);
    lv_obj_clear_flag(island_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(island_box, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(island_box, island_touch_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(island_box, island_touch_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(island_box, island_touch_cb, LV_EVENT_CLICKED, NULL);

    island_dot = make_dot(island_box, 18, 19, COL_GREEN);
    lv_obj_clear_flag(island_dot, LV_OBJ_FLAG_CLICKABLE);

    island_title = make_label(island_box, 34, 13, "", F_CN, COL_TEXT);
    lv_obj_set_width(island_title, 274);
    lv_label_set_long_mode(island_title, LV_LABEL_LONG_DOT);

    island_age = make_label(island_box, 312, 14, "刚刚", F_CN, COL_MUTED);
    lv_obj_set_width(island_age, 48);
    lv_obj_set_style_text_align(island_age, LV_TEXT_ALIGN_RIGHT, 0);

    island_body = make_label(island_box, 34, 41, "", F_CN, COL_MUTED);
    lv_obj_set_width(island_body, 326);
    lv_label_set_long_mode(island_body, LV_LABEL_LONG_DOT);

    island_prog = lv_obj_create(island_box);
    lv_obj_remove_style_all(island_prog);
    lv_obj_set_pos(island_prog, 18, 70);
    lv_obj_set_size(island_prog, 340, 2);
    lv_obj_set_style_bg_color(island_prog, lv_color_hex(COL_GREEN), 0);
    lv_obj_set_style_bg_opa(island_prog, LV_OPA_COVER, 0);
    lv_obj_clear_flag(island_prog, LV_OBJ_FLAG_CLICKABLE);

    note_hist_overlay = lv_obj_create(scr);
    lv_obj_set_pos(note_hist_overlay, 0, 0);
    lv_obj_set_size(note_hist_overlay, VIS_W, VIS_H);
    lv_obj_set_style_bg_color(note_hist_overlay, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(note_hist_overlay, LV_OPA_80, 0);
    lv_obj_set_style_border_width(note_hist_overlay, 0, 0);
    lv_obj_set_style_pad_all(note_hist_overlay, 0, 0);
    lv_obj_clear_flag(note_hist_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(note_hist_overlay, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(note_hist_overlay, note_hist_close_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *hcard = make_card(note_hist_overlay, 22, 66, 428, 336);
    make_label(hcard, 18, 16, "最近提醒（点空白关闭）", F_CN, COL_AMBER);
    for (int i = 0; i < NOTE_HIST_CAP; i++) {
        int y = 52 + i * 54;
        lv_obj_t *row = make_pill(hcard, 16, y, 396, 46, COL_SURFACE_2, 14);
        note_hist_dots[i] = make_dot(row, 14, 19, 0x2E2E38);
        lv_obj_clear_flag(note_hist_dots[i], LV_OBJ_FLAG_CLICKABLE);
        note_hist_lbls[i] = make_label(row, 30, 14, "--", F_CN, COL_MUTED);
        lv_obj_set_width(note_hist_lbls[i], 352);
        lv_label_set_long_mode(note_hist_lbls[i], LV_LABEL_LONG_DOT);
    }
}

/* ================= 入口 ================= */

static void *s_sd_font_buf = NULL;
static bool  s_font_from_sd = false;

static bool load_binfont_file(const char *fs_path, const char *lv_path)
{
    struct stat st;
    if (stat(fs_path, &st) != 0 || st.st_size <= 0) return false;

    lv_font_t *f = NULL;
    void *new_buf = NULL;
    FILE *fp = fopen(fs_path, "rb");
    if (fp) {
        size_t fsize = (size_t)st.st_size;
        void *buf = heap_caps_malloc(fsize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (buf) {
            size_t rd = fread(buf, 1, fsize, fp);
            if (rd == fsize) {
                f = lv_binfont_create_from_buffer(buf, (uint32_t)fsize);
                if (f) {
                    new_buf = buf;
                } else {
                    heap_caps_free(buf);
                }
            } else {
                heap_caps_free(buf);
            }
        }
        fclose(fp);
    }
    if (!f && lv_path) {
        f = lv_binfont_create(lv_path);
    }
    if (!f) return false;

    /* 释放旧字库（例如从 SPIFFS 升级到 TF 卡自定义字库时） */
    lv_font_t *old_font = s_sd_font;
    void *old_buf = s_sd_font_buf;

    f->fallback = &gb2312_16;
    s_sd_font = f;
    s_sd_font_buf = new_buf;
    s_font_16.fallback = s_sd_font;
    s_font_24.fallback = s_sd_font;

    if (old_font) lv_binfont_destroy(old_font);
    if (old_buf) heap_caps_free(old_buf);
    return true;
}

void ui_try_load_sd_font(void)
{
    if (s_font_from_sd) return;

    /* 优先级 1：TF 卡自定义字库 /sdcard/fonts/gb2312_16.bin */
    if (bridge_sd_is_mounted() &&
        load_binfont_file("/sdcard/fonts/gb2312_16.bin", "S:/sdcard/fonts/gb2312_16.bin")) {
        s_font_from_sd = true;
        return;
    }

    /* 优先级 2：内置 SPIFFS 默认中文字库 /spiffs/gb2312_16.bin */
    if (s_sd_font == NULL) {
        load_binfont_file("/spiffs/gb2312_16.bin", "S:/spiffs/gb2312_16.bin");
    }
}

static lv_image_dsc_t s_wp_dsc;

void ui_init(void)
{
    if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "ui_active", &s_cpu_max_lock) == ESP_OK && s_cpu_max_lock) {
        esp_pm_lock_acquire(s_cpu_max_lock);
        s_cpu_max_held = true;
    }

    s_font_16 = cn_16;
    s_font_24 = cn_24;
    s_font_16.fallback = &gb2312_16;
    s_font_24.fallback = &gb2312_16;

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);

    const lv_image_dsc_t *wp_src = &wallpaper_homeview_dsc;
    void *wp_buf = heap_caps_malloc(wallpaper_homeview_dsc.data_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (wp_buf) {
        memcpy(wp_buf, wallpaper_homeview_dsc.data, wallpaper_homeview_dsc.data_size);
        s_wp_dsc = wallpaper_homeview_dsc;
        s_wp_dsc.data = (const uint8_t *)wp_buf;
        wp_src = &s_wp_dsc;
    }

    lv_obj_t *bg_img = lv_image_create(scr);
    lv_image_set_src(bg_img, wp_src);
    lv_obj_set_pos(bg_img, 0, 0);
    lv_obj_set_size(bg_img, SCREEN_W, SCREEN_H);
    lv_obj_clear_flag(bg_img, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *pages = lv_obj_create(scr);
    s_pages = pages;
    lv_obj_set_pos(pages, 0, 0);
    lv_obj_set_size(pages, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_opa(pages, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(pages, 0, 0);
    lv_obj_set_style_pad_all(pages, 0, 0);
    lv_obj_set_scroll_dir(pages, LV_DIR_HOR);
    lv_obj_set_scroll_snap_x(pages, LV_SCROLL_SNAP_CENTER);
    lv_obj_set_scrollbar_mode(pages, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(pages, LV_OBJ_FLAG_SCROLL_ONE);
    lv_obj_add_event_cb(pages, scroll_end_snap_cb, LV_EVENT_SCROLL_END, NULL);

    lv_obj_t *pg_dev   = build_page(pages);
    lv_obj_t *pg_photo = build_page(pages);
    lv_obj_t *pg_home  = build_page(pages);
    lv_obj_t *pg_clock = build_page(pages);
    pgs[0] = pg_dev; pgs[1] = pg_photo; pgs[2] = pg_home; pgs[3] = pg_clock;
    build_devices_page(pg_dev);
    build_photo_page(pg_photo);
    build_home_page(pg_home);
    build_clock_page(pg_clock);

    carousel_recenter(2);

    build_status_bar(scr);
    build_home_bar(scr);
    build_sd_overlay(scr);
    build_quick_panel(scr);
    build_recents_panel(scr);
    build_island_and_history(scr);

    aod_cover = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(aod_cover);
    lv_obj_set_pos(aod_cover, 0, 0);
    lv_obj_set_size(aod_cover, SCREEN_W, SCREEN_H);
    lv_obj_clear_flag(aod_cover, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(aod_cover, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(aod_cover, aod_wake_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(aod_cover, aod_wake_cb, LV_EVENT_CLICKED, NULL);

    /* 纯黑漂移 AOD 屏保层（闲置 >= 180s 时启用，防烧屏） */
    s_burn_aod_cover = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_burn_aod_cover);
    lv_obj_set_pos(s_burn_aod_cover, 0, 0);
    lv_obj_set_size(s_burn_aod_cover, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(s_burn_aod_cover, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_burn_aod_cover, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_burn_aod_cover, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_burn_aod_cover, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_burn_aod_cover, burn_aod_wake_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s_burn_aod_cover, burn_aod_wake_cb, LV_EVENT_CLICKED, NULL);
    lbl_burn_aod_time = make_label(s_burn_aod_cover, 160, 200, "--:--", F_NUM_28, 0x666666);
    lv_obj_clear_flag(lbl_burn_aod_time, LV_OBJ_FLAG_CLICKABLE);

    for (lv_indev_t *indev = lv_indev_get_next(NULL); indev != NULL; indev = lv_indev_get_next(indev)) {
        if (lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            lv_indev_set_scroll_limit(indev, 24);
            lv_indev_set_long_press_time(indev, 600);
            lv_timer_t *rt = lv_indev_get_read_timer(indev);
            if (rt) lv_timer_set_period(rt, 15);
        }
    }

    lv_timer_create(ui_housekeep_timer_cb, 50, NULL);
}

void ui_shot_select_view(const char *view)
{
    lv_display_trigger_activity(NULL);
    if (s_aod) aod_set(false, false);
    if (s_idle_stage != 0) burn_aod_reset();
    if (s_burn_aod_cover) lv_obj_add_flag(s_burn_aod_cover, LV_OBJ_FLAG_HIDDEN);

    if (quick_panel) {
        lv_anim_del(quick_panel, NULL);
        lv_obj_add_flag(quick_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_y(quick_panel, -366);
    }
    if (quick_backdrop) lv_obj_add_flag(quick_backdrop, LV_OBJ_FLAG_HIDDEN);
    if (recents_panel) {
        lv_anim_del(recents_panel, NULL);
        lv_obj_add_flag(recents_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_y(recents_panel, VIS_H);
    }
    if (recents_backdrop) lv_obj_add_flag(recents_backdrop, LV_OBJ_FLAG_HIDDEN);

    if (!view || !view[0]) return;

    if (strcmp(view, "devices") == 0 || strcmp(view, "0") == 0) {
        carousel_recenter(0);
    } else if (strcmp(view, "photos") == 0 || strcmp(view, "1") == 0) {
        carousel_recenter(1);
    } else if (strcmp(view, "dashboard") == 0 || strcmp(view, "2") == 0) {
        carousel_recenter(2);
    } else if (strcmp(view, "console") == 0 || strcmp(view, "3") == 0) {
        carousel_recenter(3);
    } else if (strcmp(view, "quick") == 0) {
        carousel_recenter(2);
        if (lbl_netinfo) {
            char ssid[33], ip[16];
            int8_t rssi;
            bool on = wifi_get_info(ssid, ip, &rssi);
            char buf[112];
            if (on) snprintf(buf, sizeof(buf), "%s %ddBm · %s", ip, rssi, bridge_sd_summary());
            else snprintf(buf, sizeof(buf), "Wi-Fi 未连接 · %s", bridge_sd_summary());
            lv_label_set_text(lbl_netinfo, buf);
            if (btn_q_wifi) lv_obj_set_style_bg_color(btn_q_wifi, lv_color_hex(on ? COL_ACCENT : 0x21212B), 0);
            if (lbl_q_wifi_sub) label_set_if_changed(lbl_q_wifi_sub, on ? ssid : "未连接");
        }
        if (quick_backdrop) {
            lv_obj_clear_flag(quick_backdrop, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(quick_backdrop);
        }
        if (quick_panel) {
            lv_obj_clear_flag(quick_panel, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(quick_panel);
            lv_obj_set_y(quick_panel, 0);
        }
    } else if (strcmp(view, "recents") == 0) {
        carousel_recenter(2);
        update_page_dots(s_cur_page);
        if (recents_backdrop) {
            lv_obj_clear_flag(recents_backdrop, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(recents_backdrop);
        }
        if (recents_panel) {
            lv_obj_clear_flag(recents_panel, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(recents_panel);
            lv_obj_set_y(recents_panel, VIS_H - 334);
        }
    }
}
