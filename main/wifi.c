/* Wi-Fi STA 连接 + SNTP 时间同步（东八区）
 * 连上后状态栏 Wi-Fi 图标点亮，时间走 NTP（桥的 t 作为未联网时的后备）
 */
#include "wifi.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "nvs_flash.h"
#include "esp_log.h"

#include "ui.h"
#include "pmu.h"

static const char *TAG = "wifi";

#define WIFI_MAX_APS 4

typedef struct {
    char ssid[33];
    char pass[65];
} wifi_ap_entry_t;

static wifi_ap_entry_t s_aps[WIFI_MAX_APS] = { 0 };
static int s_ap_cnt = 0;
static int s_ap_idx = 0;
static int s_fail_cycles = 0;
static volatile bool s_need_apply = false;

static EventGroupHandle_t s_events;
#define EV_CONNECTED BIT0
#define EV_IP        BIT1

static volatile uint32_t s_disconn_ticks = 0;

EventGroupHandle_t wifi_get_events(void)
{
    return s_events;
}

/* 网络信息给快捷面板：SSID / IP / RSSI / 连接状态 */
static char s_ssid[33] = "";
static char s_ip[16] = "";
static int8_t s_rssi = 0;

bool wifi_get_info(char *ssid, char *ip, int8_t *rssi)
{
    if ((xEventGroupGetBits(s_events) & EV_IP) != 0) {
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            strlcpy(s_ssid, (char *)ap.ssid, sizeof(s_ssid));
            s_rssi = ap.rssi;
        }
        strlcpy(ssid, s_ssid, 33);
        strlcpy(ip, s_ip, 16);
        *rssi = s_rssi;
        return true;
    }
    ssid[0] = '\0';
    ip[0] = '\0';
    *rssi = 0;
    return false;
}

static void wifi_apply_current(void)
{
    if (s_ap_cnt <= 0 || s_ap_idx < 0 || s_ap_idx >= s_ap_cnt) return;
    wifi_config_t wc = { 0 };
    strlcpy((char *)wc.sta.ssid, s_aps[s_ap_idx].ssid, sizeof(wc.sta.ssid));
    strlcpy((char *)wc.sta.password, s_aps[s_ap_idx].pass, sizeof(wc.sta.password));
    wc.sta.threshold.authmode = (s_aps[s_ap_idx].pass[0] == '\0')
                                    ? WIFI_AUTH_OPEN
                                    : WIFI_AUTH_WPA_PSK;
    wc.sta.pmf_cfg.capable = true;
    wc.sta.pmf_cfg.required = false;
    esp_err_t rc = esp_wifi_set_config(WIFI_IF_STA, &wc);
    ESP_LOGI(TAG, "apply AP [%d/%d]: %s (rc=%d)",
             s_ap_idx + 1, s_ap_cnt, s_aps[s_ap_idx].ssid, (int)rc);
}

static void wifi_do_switch_current(void)
{
    if (s_ap_cnt <= 0) return;
    s_need_apply = true;
    s_disconn_ticks = 0;
    xEventGroupClearBits(s_events, EV_CONNECTED | EV_IP);
    esp_wifi_disconnect();
}

int wifi_ap_count(void)
{
    return s_ap_cnt;
}

static void trim_ws(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    size_t start = 0;
    while (s[start] && isspace((unsigned char)s[start])) start++;
    if (start > 0) memmove(s, s + start, len - start + 1);
}

void wifi_load_sd_list(void)
{
    const char *path = "/sdcard/wifi.txt";
    FILE *fp = fopen(path, "r");
    if (!fp) {
        if (s_ap_cnt == 0) {
            ESP_LOGW(TAG, "No Wi-Fi configured, please create /sdcard/wifi.txt");
        }
        return;
    }

    wifi_ap_entry_t tmp[WIFI_MAX_APS];
    int cnt = 0;
    char line[128];
    while (fgets(line, sizeof(line), fp) && cnt < WIFI_MAX_APS) {
        trim_ws(line);
        if (line[0] == '\0' || line[0] == '#') continue;
        char *comma = strchr(line, ',');
        if (!comma) continue;
        *comma = '\0';
        char *pass = comma + 1;
        trim_ws(line);
        trim_ws(pass);
        if (line[0] == '\0') continue;
        strlcpy(tmp[cnt].ssid, line, sizeof(tmp[cnt].ssid));
        strlcpy(tmp[cnt].pass, pass, sizeof(tmp[cnt].pass));
        cnt++;
    }
    fclose(fp);

    if (cnt > 0) {
        bool had_none = (s_ap_cnt == 0);
        bool first_changed = had_none || (strcmp(s_aps[0].ssid, tmp[0].ssid) != 0);
        memcpy(s_aps, tmp, sizeof(wifi_ap_entry_t) * cnt);
        s_ap_cnt = cnt;
        if (s_ap_idx >= s_ap_cnt) s_ap_idx = 0;
        ESP_LOGI(TAG, "loaded %d Wi-Fi entries from SD", cnt);
        if (!(xEventGroupGetBits(s_events) & EV_IP) && first_changed) {
            s_ap_idx = 0;
            s_fail_cycles = 0;
            wifi_do_switch_current();
        }
    } else if (s_ap_cnt == 0) {
        ESP_LOGW(TAG, "No Wi-Fi configured, please create /sdcard/wifi.txt");
    }
}

const char *wifi_switch_next(void)
{
    if (s_ap_cnt <= 0) {
        ESP_LOGW(TAG, "No Wi-Fi configured, please create /sdcard/wifi.txt");
        return "";
    }
    if (s_ap_cnt > 1) {
        s_ap_idx = (s_ap_idx + 1) % s_ap_cnt;
    }
    s_fail_cycles = 0;
    s_disconn_ticks = 0;
    wifi_do_switch_current();
    ESP_LOGI(TAG, "switching to Wi-Fi [%d/%d]: %s", s_ap_idx + 1, s_ap_cnt, s_aps[s_ap_idx].ssid);
    return s_aps[s_ap_idx].ssid;
}

void wifi_reconnect(void)
{
    if (s_ap_cnt <= 0) return;
    s_fail_cycles = 0;
    s_disconn_ticks = 0;
    wifi_do_switch_current();
}

static void wifi_start_cb(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (s_ap_cnt > 0) {
        esp_wifi_connect();
    }
}

static void ip_event_cb(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_netif_ip_info_t *info = (esp_netif_ip_info_t *)data;
    ESP_LOGI(TAG, "got ip " IPSTR, IP2STR(&info->ip));
    s_disconn_ticks = 0;
    s_fail_cycles = 0;
    xEventGroupSetBits(s_events, EV_CONNECTED | EV_IP);
    ui_set_wifi(true);

    /* 缓存网络信息（快捷面板显示用） */
    snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&info->ip));
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        strlcpy(s_ssid, (char *)ap.ssid, sizeof(s_ssid));
        s_rssi = ap.rssi;
    }
}

static void disconnect_cb(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;
    const char *cur = (s_ap_cnt > 0 && s_ap_idx < s_ap_cnt) ? s_aps[s_ap_idx].ssid : "";
    ESP_LOGW(TAG, "disconnected (%s) reason=%d", cur, ev ? ev->reason : -1);
    xEventGroupClearBits(s_events, EV_CONNECTED | EV_IP);
    ui_set_wifi(false);
}

static volatile bool s_rtc_need_sync = false;
static bool s_ps_enabled = false;

void wifi_set_power_save(bool enable)
{
    if (s_ps_enabled == enable) return;
    s_ps_enabled = enable;
    esp_wifi_set_ps(enable ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);
    ESP_LOGI(TAG, "Wi-Fi power save: %s", enable ? "MIN_MODEM" : "NONE");
}

static void time_sync_cb(struct timeval *tv)
{
    (void)tv;
    /* SNTP 首次同步成功：通知 clock_task 写入 PCF85063 RTC */
    s_rtc_need_sync = true;
    ui_set_time(NULL, true);
}

static void clock_task(void *arg)
{
    (void)arg;
    char buf[8];
    time_t now;
    struct tm t;
    while (1) {
        time(&now);
        localtime_r(&now, &t);
        if (t.tm_year + 1900 >= 2024) {
            bool sntp_ok = (esp_sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED);
            if (s_rtc_need_sync) {
                s_rtc_need_sync = false;
                if (rtc_write_time(&t)) {
                    ESP_LOGI(TAG, "PCF85063 synced from SNTP: %04d-%02d-%02d %02d:%02d:%02d",
                             t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                             t.tm_hour, t.tm_min, t.tm_sec);
                }
            }
            snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
            ui_set_time(buf, sntp_ok);
        }

        /* 在 clock_task (3KB 栈) 中安全执行切网与断线重连，绝不占用 sys_evt 小栈 */
        if (s_ap_cnt > 0) {
            if (s_need_apply) {
                s_need_apply = false;
                s_disconn_ticks = 0;
                wifi_apply_current();
                esp_wifi_connect();
            } else if (!(xEventGroupGetBits(s_events) & EV_IP)) {
                if (++s_disconn_ticks >= 3) {
                    s_disconn_ticks = 0;
                    s_fail_cycles++;
                    if (s_ap_cnt > 1 && s_fail_cycles >= 4) {
                        s_fail_cycles = 0;
                        s_ap_idx = (s_ap_idx + 1) % s_ap_cnt;
                        ESP_LOGW(TAG, "auto-failover to Wi-Fi [%d/%d]: %s",
                                 s_ap_idx + 1, s_ap_cnt, s_aps[s_ap_idx].ssid);
                        wifi_apply_current();
                    }
                    esp_wifi_connect();
                }
            } else {
                s_disconn_ticks = 0;
                s_fail_cycles = 0;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void wifi_start(void)
{
    s_events = xEventGroupCreate();

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_START,
                                               &wifi_start_cb, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
                                               &disconnect_cb, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                               &ip_event_cb, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    /* 优先从 NVS 读取已保存配置（若无则等待 TF 卡 /sdcard/wifi.txt） */
    wifi_config_t saved_wc = { 0 };
    if (esp_wifi_get_config(WIFI_IF_STA, &saved_wc) == ESP_OK && saved_wc.sta.ssid[0] != '\0') {
        strlcpy(s_aps[0].ssid, (const char *)saved_wc.sta.ssid, sizeof(s_aps[0].ssid));
        strlcpy(s_aps[0].pass, (const char *)saved_wc.sta.password, sizeof(s_aps[0].pass));
        s_ap_cnt = 1;
        s_ap_idx = 0;
        wifi_apply_current();
    } else {
        ESP_LOGW(TAG, "No Wi-Fi configured, please create /sdcard/wifi.txt");
    }

    ESP_ERROR_CHECK(esp_wifi_start());
    /* 关键：关闭 Wi-Fi PS，解决 DTIM 丢包断线问题 */
    esp_wifi_set_ps(WIFI_PS_NONE);

    /* 东八区 */
    setenv("TZ", "CST-8", 1);
    tzset();

    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "cn.pool.ntp.org");
    sntp_set_time_sync_notification_cb(time_sync_cb);
    esp_sntp_init();

    xTaskCreate(clock_task, "clock", 3072, NULL, 4, NULL);
    if (s_ap_cnt > 0) {
        ESP_LOGI(TAG, "wifi started (PS_NONE), connecting to %s", s_aps[0].ssid);
    } else {
        ESP_LOGI(TAG, "wifi started in offline standby (waiting for /sdcard/wifi.txt)");
    }
}
