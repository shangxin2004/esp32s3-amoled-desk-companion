/* 电脑数据桥接收：USB-Serial-JTAG + Wi-Fi UDP 双通道收 JSON，解析后刷 UI
 * 协议（电脑 → 板子，每 1s 一行）：
 * {"t":"17:41","d":"11-29 周日","wb1":2103,"wb2":1154,"a5":20,"aw":35,"g5":10,"gw":15,
 *  "xy":0,"oa":1,"mode":"安静模式","cp":23.5,"mon":0}
 */
#include "bridge_rx.h"
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include <sys/time.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/usb_serial_jtag.h"
#include "cJSON.h"
#include "bsp/esp-bsp.h"
#include "esp_lcd_touch.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "sdmmc_cmd.h"
#include "wifi.h"
#include "pmu.h"
#include "bemfa.h"
#include "ble_hid.h"
#include "ui.h"

extern esp_lcd_touch_handle_t bsp_get_touch_handle(void);
extern esp_err_t bsp_sdcard_unmount(void);

static bool s_usb_ready = false;
static TickType_t s_last_cmd_tick = 0;
static char s_last_cmd[24] = "";
static volatile TickType_t s_last_rx_tick = 0;
static volatile bool s_has_rx = false;
static bool s_sd_mounted = false;
static char s_sd_summary[48] = "TF: 未检测";
static char s_sd_json[224] = "{\"cmd\":\"sd\",\"ok\":0,\"err\":\"not_init\"}\n";

const char *bridge_sd_summary(void)
{
    return s_sd_summary;
}

bool bridge_sd_is_mounted(void)
{
    return s_sd_mounted && bsp_sdcard != NULL;
}

static void send_sd_json(void)
{
    int len = (int)strlen(s_sd_json);
    if (len <= 0) return;
    udp_send_cmd(s_sd_json, len);
    if (s_usb_ready) {
        usb_serial_jtag_write_bytes(s_sd_json, len, pdMS_TO_TICKS(50));
    }
}

static void sd_update_stats(void)
{
    uint32_t mb = (uint32_t)(((uint64_t)bsp_sdcard->csd.capacity * bsp_sdcard->csd.sector_size) / (1024ULL * 1024ULL));
    int cnt = 0;
    char sample[96] = "";
    int pos = 0;
    DIR *dir = opendir(BSP_SD_MOUNT_POINT);
    if (dir) {
        struct dirent *ent;
        while ((ent = readdir(dir)) != NULL) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
            cnt++;
            if (cnt <= 3 && pos < (int)sizeof(sample) - 4) {
                if (pos > 0) sample[pos++] = ',';
                for (const char *p = ent->d_name; *p && pos < (int)sizeof(sample) - 2; p++) {
                    char c = *p;
                    if (c == '"' || c == '\\' || (unsigned char)c < 0x20) c = '_';
                    sample[pos++] = c;
                }
                sample[pos] = '\0';
            }
        }
        closedir(dir);
    }
    if (mb >= 1024) {
        snprintf(s_sd_summary, sizeof(s_sd_summary), "TF: %.1fGB (%d文件)", mb / 1024.0, cnt);
    } else {
        snprintf(s_sd_summary, sizeof(s_sd_summary), "TF: %luMB (%d文件)", (unsigned long)mb, cnt);
    }
    snprintf(s_sd_json, sizeof(s_sd_json),
             "{\"cmd\":\"sd\",\"ok\":1,\"mb\":%lu,\"name\":\"%.5s\",\"cnt\":%d,\"sample\":\"%s\"}\n",
             (unsigned long)mb, bsp_sdcard->cid.name, cnt, sample);
}

void bridge_sd_init(void)
{
    if (s_sd_mounted && bsp_sdcard != NULL) return;
    esp_err_t err = bsp_sdcard_mount();
    if (err == ESP_OK && bsp_sdcard != NULL) {
        s_sd_mounted = true;
        mkdir("/sdcard/photos", 0755);
        sd_update_stats();
    } else {
        s_sd_mounted = false;
        const char *ename = esp_err_to_name(err);
        snprintf(s_sd_summary, sizeof(s_sd_summary), "TF: 未识别(%s)", ename);
        snprintf(s_sd_json, sizeof(s_sd_json),
                 "{\"cmd\":\"sd\",\"ok\":0,\"err\":\"%s\"}\n", ename);
    }
}

bool bridge_sd_refresh(void)
{
    if (s_sd_mounted && bsp_sdcard != NULL) {
        DIR *dir = opendir(BSP_SD_MOUNT_POINT);
        if (dir) {
            closedir(dir);
            sd_update_stats();
            return true;
        }
        bsp_sdcard_unmount();
        bsp_sdcard = NULL;
        s_sd_mounted = false;
    }
    bridge_sd_init();
    return bridge_sd_is_mounted();
}

uint32_t bridge_last_rx_age_ms(void)
{
    if (!s_has_rx) return UINT32_MAX;
    return (uint32_t)((xTaskGetTickCount() - s_last_rx_tick) * portTICK_PERIOD_MS);
}

/* 向电脑发送控制命令（板 → 电脑：800ms 防重，防按键触发两次） */
void bridge_send_cmd(const char *cmd)
{
    if (cmd == NULL) return;
    TickType_t now = xTaskGetTickCount();
    if (strcmp(cmd, s_last_cmd) == 0 && (now - s_last_cmd_tick) < pdMS_TO_TICKS(800)) {
        return;
    }
    strlcpy(s_last_cmd, cmd, sizeof(s_last_cmd));
    s_last_cmd_tick = now;

    char buf[64];
    int n = snprintf(buf, sizeof(buf), "{\"cmd\":\"%s\"}\n", cmd);
    if (n <= 0) return;

    /* 通道 1：Wi-Fi UDP 无线回传 */
    udp_send_cmd(buf, n);

    /* 通道 2：USB 虚拟串口（拔线也不卡 UI） */
    if (s_usb_ready) {
        usb_serial_jtag_write_bytes(buf, n, pdMS_TO_TICKS(20));
    }
}

void bridge_send_raw(const char *json_line)
{
    if (!json_line || !json_line[0]) return;
    int n = (int)strlen(json_line);
    udp_send_cmd(json_line, n);
    if (s_usb_ready) {
        usb_serial_jtag_write_bytes(json_line, n, pdMS_TO_TICKS(20));
    }
}

void bridge_handle_line(const char *line)
{
    const char *js = strchr(line, '{');
    if (!js) return;

    cJSON *root = cJSON_Parse(js);
    if (!root) return;

    s_last_rx_tick = xTaskGetTickCount();
    s_has_rx = true;

    /* 独立行事件分流：通知提醒 / BLE PIN 配置 */
    const cJSON *ev_j = cJSON_GetObjectItem(root, "ev");
    if (ev_j && cJSON_IsString(ev_j)) {
        if (strcmp(ev_j->valuestring, "note") == 0) {
            ui_note_t n = {0};
            const cJSON *f;
            if ((f = cJSON_GetObjectItem(root, "lv")) && cJSON_IsString(f)) {
                if (strcmp(f->valuestring, "ok") == 0) n.level = 1;
                else if (strcmp(f->valuestring, "err") == 0) n.level = 2;
            }
            if ((f = cJSON_GetObjectItem(root, "ti")) && cJSON_IsString(f))
                strlcpy(n.title, f->valuestring, sizeof(n.title));
            if ((f = cJSON_GetObjectItem(root, "tx")) && cJSON_IsString(f))
                strlcpy(n.text, f->valuestring, sizeof(n.text));
            if ((f = cJSON_GetObjectItem(root, "ts")) && cJSON_IsNumber(f))
                n.ts = (int64_t)f->valuedouble;
            if (bsp_display_lock(500)) {
                ui_push_note(&n);
                bsp_display_unlock();
            }
            cJSON_Delete(root);
            return;
        }
        if (strcmp(ev_j->valuestring, "set_pin") == 0) {
            const cJSON *pj = cJSON_GetObjectItem(root, "pin");
            esp_err_t err = (pj && cJSON_IsString(pj))
                            ? ble_hid_set_pin(pj->valuestring)
                            : ESP_ERR_INVALID_ARG;
            ui_note_t n = {
                .level = (err == ESP_OK) ? 1 : 2,
                .title = "解锁配置",
            };
            strlcpy(n.text, (err == ESP_OK) ? "解锁PIN已保存" : "PIN格式无效(需4-16位)", sizeof(n.text));
            if (bsp_display_lock(500)) {
                ui_refresh_lock_btn();
                ui_push_note(&n);
                bsp_display_unlock();
            }
            cJSON_Delete(root);
            return;
        }
        if (strcmp(ev_j->valuestring, "clear_pin") == 0) {
            ble_hid_set_pin("");
            ui_note_t n = { .level = 0, .title = "解锁配置", .text = "解锁PIN已清除" };
            if (bsp_display_lock(500)) {
                ui_refresh_lock_btn();
                ui_push_note(&n);
                bsp_display_unlock();
            }
            cJSON_Delete(root);
            return;
        }
        if (strcmp(ev_j->valuestring, "ble_unpair") == 0) {
            ble_hid_clear_bonds();
            ui_note_t n = { .level = 0, .title = "蓝牙配对", .text = "蓝牙配对已重置" };
            if (bsp_display_lock(500)) {
                ui_refresh_lock_btn();
                ui_push_note(&n);
                bsp_display_unlock();
            }
            cJSON_Delete(root);
            return;
        }
        if (strcmp(ev_j->valuestring, "set_bemfa") == 0) {
            const cJSON *uj = cJSON_GetObjectItem(root, "uid");
            esp_err_t err = (uj && cJSON_IsString(uj))
                            ? bemfa_set_uid(uj->valuestring)
                            : ESP_ERR_INVALID_ARG;
            ui_note_t n = {
                .level = (err == ESP_OK) ? 1 : 2,
                .title = "米家接入",
            };
            strlcpy(n.text, (err == ESP_OK) ? "巴法云私钥已保存，正在连接" : "巴法云私钥格式无效", sizeof(n.text));
            if (bsp_display_lock(500)) {
                ui_push_note(&n);
                bsp_display_unlock();
            }
            cJSON_Delete(root);
            return;
        }
        if (strcmp(ev_j->valuestring, "clear_bemfa") == 0) {
            bemfa_set_uid("");
            ui_note_t n = { .level = 0, .title = "米家接入", .text = "巴法云私钥已清除" };
            if (bsp_display_lock(500)) {
                ui_push_note(&n);
                bsp_display_unlock();
            }
            cJSON_Delete(root);
            return;
        }
        if (strcmp(ev_j->valuestring, "pc_sleep") == 0) {
            ui_remote_set_screen(false, -1);
            cJSON_Delete(root);
            return;
        }
        if (strcmp(ev_j->valuestring, "pc_wake") == 0) {
            ui_remote_set_screen(true, -1);
            cJSON_Delete(root);
            return;
        }
    }

    /* 独立行事件分流：媒体播放状态 */
    const cJSON *m_obj = cJSON_GetObjectItem(root, "m");
    if (m_obj && cJSON_IsObject(m_obj)) {
        ui_media_t m = {0};
        const cJSON *f;
        if ((f = cJSON_GetObjectItem(m_obj, "st")) && cJSON_IsNumber(f))
            m.state = (uint8_t)f->valueint;
        if ((f = cJSON_GetObjectItem(m_obj, "ti")) && cJSON_IsString(f))
            strlcpy(m.title, f->valuestring, sizeof(m.title));
        if ((f = cJSON_GetObjectItem(m_obj, "ar")) && cJSON_IsString(f))
            strlcpy(m.artist, f->valuestring, sizeof(m.artist));
        if ((f = cJSON_GetObjectItem(m_obj, "pos")) && cJSON_IsNumber(f))
            m.pos = (int32_t)f->valuedouble;
        if ((f = cJSON_GetObjectItem(m_obj, "dur")) && cJSON_IsNumber(f))
            m.dur = (int32_t)f->valuedouble;
        if (bsp_display_lock(500)) {
            ui_update_media(&m);
            bsp_display_unlock();
        }
        cJSON_Delete(root);
        return;
    }

    /* 独立行事件分流：电脑已连接设备列表 */
    const cJSON *dev_arr = cJSON_GetObjectItem(root, "dev");
    if (dev_arr && cJSON_IsArray(dev_arr)) {
        ui_devs_t devs = {0};
        int n = cJSON_GetArraySize(dev_arr);
        if (n > UI_DEV_MAX) n = UI_DEV_MAX;
        for (int i = 0; i < n; i++) {
            const cJSON *it = cJSON_GetArrayItem(dev_arr, i);
            if (!cJSON_IsObject(it)) continue;
            ui_dev_item_t *dst = &devs.items[devs.cnt];
            dst->battery = -1;
            dst->type = UI_DEV_USB;
            const cJSON *f;
            if ((f = cJSON_GetObjectItem(it, "n")) && cJSON_IsString(f))
                strlcpy(dst->name, f->valuestring, sizeof(dst->name));
            if ((f = cJSON_GetObjectItem(it, "t")) && cJSON_IsString(f)) {
                if (strcmp(f->valuestring, "bt") == 0) dst->type = UI_DEV_BT;
                else if (strcmp(f->valuestring, "mon") == 0) dst->type = UI_DEV_MON;
                else if (strcmp(f->valuestring, "au") == 0) dst->type = UI_DEV_AUDIO;
                else dst->type = UI_DEV_USB;
            }
            if ((f = cJSON_GetObjectItem(it, "b")) && cJSON_IsNumber(f)) {
                int bv = f->valueint;
                dst->battery = (bv >= 0 && bv <= 100) ? (int8_t)bv : -1;
            }
            if (dst->name[0]) devs.cnt++;
        }
        if (bsp_display_lock(500)) {
            ui_update_devices(&devs);
            bsp_display_unlock();
        }
        cJSON_Delete(root);
        return;
    }

    ui_data_t d = {0};
    d.slot1.v = -1;
    d.slot1.v2 = -1;
    d.slot2.v = -1;
    d.slot2.v2 = -1;
    d.wb1_points = -1;
    d.wb2_points = -1;
    d.agy_5h = -1;
    d.agy_wk = -1;
    d.agy_5h_reset = -1;
    d.agy_wk_reset = -1;
    d.vpn_on = -1;
    d.vpn_ms = -1;
    d.pc_muted = -1;
    d.pc_locked = -1;
    d.pc_vol = -1;

    const cJSON *j;
    /* 通用指标槽 s1 / s2 动态解析 */
    const cJSON *s1_obj = cJSON_GetObjectItem(root, "s1");
    if (s1_obj && cJSON_IsObject(s1_obj)) {
        d.slot1.valid = true;
        if ((j = cJSON_GetObjectItem(s1_obj, "t")) && cJSON_IsString(j))
            strlcpy(d.slot1.title, j->valuestring, sizeof(d.slot1.title));
        if ((j = cJSON_GetObjectItem(s1_obj, "v")) && cJSON_IsNumber(j))
            d.slot1.v = (int32_t)j->valuedouble;
        if ((j = cJSON_GetObjectItem(s1_obj, "v2")) && cJSON_IsNumber(j))
            d.slot1.v2 = (int32_t)j->valuedouble;
        if ((j = cJSON_GetObjectItem(s1_obj, "sub")) && cJSON_IsString(j))
            strlcpy(d.slot1.sub, j->valuestring, sizeof(d.slot1.sub));
        if ((j = cJSON_GetObjectItem(s1_obj, "tag")) && cJSON_IsString(j))
            strlcpy(d.slot1.tag, j->valuestring, sizeof(d.slot1.tag));
    }
    const cJSON *s2_obj = cJSON_GetObjectItem(root, "s2");
    if (s2_obj && cJSON_IsObject(s2_obj)) {
        d.slot2.valid = true;
        if ((j = cJSON_GetObjectItem(s2_obj, "t")) && cJSON_IsString(j))
            strlcpy(d.slot2.title, j->valuestring, sizeof(d.slot2.title));
        if ((j = cJSON_GetObjectItem(s2_obj, "v")) && cJSON_IsNumber(j))
            d.slot2.v = (int32_t)j->valuedouble;
        if ((j = cJSON_GetObjectItem(s2_obj, "v2")) && cJSON_IsNumber(j))
            d.slot2.v2 = (int32_t)j->valuedouble;
        if ((j = cJSON_GetObjectItem(s2_obj, "sub")) && cJSON_IsString(j))
            strlcpy(d.slot2.sub, j->valuestring, sizeof(d.slot2.sub));
        if ((j = cJSON_GetObjectItem(s2_obj, "tag")) && cJSON_IsString(j))
            strlcpy(d.slot2.tag, j->valuestring, sizeof(d.slot2.tag));
    }
    if ((j = cJSON_GetObjectItem(root, "t")) && cJSON_IsString(j))
        snprintf(d.time_str, sizeof(d.time_str), "%s", j->valuestring);
    if ((j = cJSON_GetObjectItem(root, "d")) && cJSON_IsString(j))
        snprintf(d.date_str, sizeof(d.date_str), "%s", j->valuestring);
    if ((j = cJSON_GetObjectItem(root, "wb1")) && cJSON_IsNumber(j))
        d.wb1_points = (int32_t)j->valuedouble;
    if ((j = cJSON_GetObjectItem(root, "wb2")) && cJSON_IsNumber(j))
        d.wb2_points = (int32_t)j->valuedouble;
    if ((j = cJSON_GetObjectItem(root, "exp")) && cJSON_IsArray(j)) {
        int n = cJSON_GetArraySize(j);
        if (n > 3) n = 3;
        for (int i = 0; i < n; i++) {
            const cJSON *item = cJSON_GetArrayItem(j, i);
            if (cJSON_IsArray(item) && cJSON_GetArraySize(item) >= 3) {
                d.wb_exp[d.wb_exp_cnt].acc = (uint8_t)cJSON_GetArrayItem(item, 0)->valueint;
                d.wb_exp[d.wb_exp_cnt].rem = (int32_t)cJSON_GetArrayItem(item, 1)->valuedouble;
                d.wb_exp[d.wb_exp_cnt].days = (int32_t)cJSON_GetArrayItem(item, 2)->valuedouble;
                d.wb_exp_cnt++;
            }
        }
    }
    if ((j = cJSON_GetObjectItem(root, "a5")) && cJSON_IsNumber(j))
        d.agy_5h = (int32_t)j->valuedouble;
    if ((j = cJSON_GetObjectItem(root, "aw")) && cJSON_IsNumber(j))
        d.agy_wk = (int32_t)j->valuedouble;
    if ((j = cJSON_GetObjectItem(root, "a5r")) && cJSON_IsNumber(j))
        d.agy_5h_reset = (int64_t)j->valuedouble;
    if ((j = cJSON_GetObjectItem(root, "awr")) && cJSON_IsNumber(j))
        d.agy_wk_reset = (int64_t)j->valuedouble;
    if ((j = cJSON_GetObjectItem(root, "vpn")) && cJSON_IsNumber(j))
        d.vpn_on = (j->valuedouble != 0) ? 1 : 0;
    if ((j = cJSON_GetObjectItem(root, "vms")) && cJSON_IsNumber(j))
        d.vpn_ms = (int32_t)j->valuedouble;
    if ((j = cJSON_GetObjectItem(root, "xy")) && cJSON_IsNumber(j))
        d.task_xianyu = j->valuedouble != 0;
    if ((j = cJSON_GetObjectItem(root, "oa")) && cJSON_IsNumber(j))
        d.task_oa = j->valuedouble != 0;
    if ((j = cJSON_GetObjectItem(root, "mode")) && cJSON_IsString(j))
        snprintf(d.pc_mode, sizeof(d.pc_mode), "%s", j->valuestring);
    if ((j = cJSON_GetObjectItem(root, "cp")) && cJSON_IsNumber(j))
        d.pc_power_w = (float)j->valuedouble;
    if ((j = cJSON_GetObjectItem(root, "mon")) && cJSON_IsNumber(j))
        d.pc_mon_off = j->valuedouble != 0;
    if ((j = cJSON_GetObjectItem(root, "mute")) && cJSON_IsNumber(j))
        d.pc_muted = (j->valuedouble != 0) ? 1 : 0;
    if ((j = cJSON_GetObjectItem(root, "lk")) && cJSON_IsNumber(j))
        d.pc_locked = (j->valuedouble != 0) ? 1 : 0;
    if ((j = cJSON_GetObjectItem(root, "vol")) && cJSON_IsNumber(j)) {
        int v = (int)j->valuedouble;
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        d.pc_vol = (int8_t)v;
    }

    if ((j = cJSON_GetObjectItem(root, "ts")) && cJSON_IsNumber(j)) {
        time_t ts = (time_t)j->valuedouble;
        if (ts > 1700000000L) {
            static time_t s_last_rtc_sync = 0;
            time_t now = time(NULL);
            if (now < 1700000000L || labs((long)(ts - now)) > 5L || (ts - s_last_rtc_sync) >= 3600L) {
                struct timeval tv = { .tv_sec = ts, .tv_usec = 0 };
                settimeofday(&tv, NULL);
                struct tm t;
                localtime_r(&ts, &t);
                rtc_write_time(&t);
                s_last_rtc_sync = ts;
            }
        }
    }

    /* DEBUG: "tm":[mirror_x, mirror_y, swap_xy] 运行时调触摸映射 */
    if ((j = cJSON_GetObjectItem(root, "tm")) && cJSON_IsArray(j) &&
        cJSON_GetArraySize(j) == 3) {
        esp_lcd_touch_handle_t tp = bsp_get_touch_handle();
        if (tp) {
            esp_lcd_touch_set_mirror_x(tp, cJSON_GetArrayItem(j, 0)->valueint != 0);
            esp_lcd_touch_set_mirror_y(tp, cJSON_GetArrayItem(j, 1)->valueint != 0);
            esp_lcd_touch_set_swap_xy(tp, cJSON_GetArrayItem(j, 2)->valueint != 0);
        }
    }

    if (cJSON_GetObjectItem(root, "sd_probe")) {
        send_sd_json();
    }

    if (bsp_display_lock(500)) {
        if (d.time_str[0]) ui_set_time(d.time_str, false);
        ui_update_data(&d);
        bsp_display_unlock();
    }

    cJSON_Delete(root);
}

static void bridge_handle_sdput(const char *args)
{
    char fname[48] = {0};
    unsigned long fsize = 0;
    if (sscanf(args, "%47s %lu", fname, &fsize) != 2 || fname[0] == '\0' ||
        strchr(fname, '/') != NULL || strchr(fname, '\\') != NULL ||
        strstr(fname, "..") != NULL || fsize == 0 || fsize > 2097152UL) {
        const char *msg = "{\"cmd\":\"sdput\",\"ok\":0,\"err\":\"args\"}\n";
        usb_serial_jtag_write_bytes(msg, strlen(msg), pdMS_TO_TICKS(100));
        return;
    }

    if (!bridge_sd_is_mounted()) bridge_sd_init();
    if (!bridge_sd_is_mounted()) {
        const char *msg = "{\"cmd\":\"sdput\",\"ok\":0,\"err\":\"no_sd\"}\n";
        usb_serial_jtag_write_bytes(msg, strlen(msg), pdMS_TO_TICKS(100));
        return;
    }
    mkdir("/sdcard/photos", 0755);

    char path[96];
    snprintf(path, sizeof(path), "/sdcard/photos/%s", fname);
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        const char *msg = "{\"cmd\":\"sdput\",\"ok\":0,\"err\":\"open\"}\n";
        usb_serial_jtag_write_bytes(msg, strlen(msg), pdMS_TO_TICKS(100));
        return;
    }

    const char *ready_msg = "{\"cmd\":\"sdput\",\"ready\":1}\n";
    usb_serial_jtag_write_bytes(ready_msg, strlen(ready_msg), pdMS_TO_TICKS(100));

    uint8_t rxbuf[512];
    unsigned long got = 0;
    while (got < fsize) {
        unsigned long rem = fsize - got;
        size_t to_read = rem > sizeof(rxbuf) ? sizeof(rxbuf) : (size_t)rem;
        int r = usb_serial_jtag_read_bytes(rxbuf, to_read, pdMS_TO_TICKS(5000));
        if (r <= 0) break;
        if (fwrite(rxbuf, 1, (size_t)r, fp) != (size_t)r) break;
        got += (unsigned long)r;
    }
    fflush(fp);
    fclose(fp);

    char resp[128];
    if (got == fsize) {
        sd_update_stats();
        snprintf(resp, sizeof(resp), "{\"cmd\":\"sdput\",\"ok\":1,\"name\":\"%s\",\"size\":%lu}\n", fname, got);
        usb_serial_jtag_write_bytes(resp, strlen(resp), pdMS_TO_TICKS(100));
        bsp_display_lock(-1);
        ui_photo_refresh();
        bsp_display_unlock();
    } else {
        remove(path);
        snprintf(resp, sizeof(resp), "{\"cmd\":\"sdput\",\"ok\":0,\"err\":\"timeout\",\"got\":%lu}\n", got);
        usb_serial_jtag_write_bytes(resp, strlen(resp), pdMS_TO_TICKS(100));
    }
}

void bridge_rx_task(void *arg)
{
    (void)arg;
    usb_serial_jtag_driver_config_t cfg = {
        .rx_buffer_size = 2048,
        .tx_buffer_size = 512,
    };
    if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) {
        vTaskDelete(NULL);
        return;
    }
    s_usb_ready = true;
    bridge_sd_init();
    if (bridge_sd_is_mounted()) {
        wifi_load_sd_list();
    }
    send_sd_json();
    if (bsp_display_lock(500)) {
        ui_try_load_sd_font();
        if (bridge_sd_is_mounted()) {
            ui_photo_refresh();
        }
        bsp_display_unlock();
    }
    ESP_LOGI("bridge_rx", "ready: free_internal=%u, largest=%u, free_psram=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

    char line[512];
    int idx = 0;
    uint8_t buf[128];

    while (1) {
        int n = usb_serial_jtag_read_bytes(buf, sizeof(buf), pdMS_TO_TICKS(100));
        for (int i = 0; i < n; i++) {
            char c = (char)buf[i];
            if (c == '\n' || c == '\r') {
                if (idx > 0) {
                    line[idx] = '\0';
                    if (strncmp(line, "SDPUT ", 6) == 0) {
                        bridge_handle_sdput(line + 6);
                        idx = 0;
                        break;
                    }
                    bridge_handle_line(line);
                    idx = 0;
                }
            } else if (idx < (int)sizeof(line) - 1) {
                line[idx++] = c;
            } else {
                idx = 0;    /* 超长行丢弃 */
            }
        }
    }
}
