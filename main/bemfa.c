#include "bemfa.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include "mqtt_client.h"
#include "nvs.h"

#include "ble_hid.h"
#include "bridge_rx.h"
#include "ui.h"
#include "wifi.h"

static const char *TAG = "bemfa";

/* 巴法云 MQTT TLS 服务器与默认设备主题（可通过米家 App「其他平台设备 -> 巴法云」同步） */
#define BEMFA_BROKER_URI      "mqtts://bemfa.com:9503"
#define BEMFA_TOPIC_SCREEN    "amoled002"   /* 灯泡：开关=亮/息屏，亮度=屏幕亮度 */
#define BEMFA_TOPIC_LOCK      "pclock006"   /* 开关：on=锁定电脑，off=蓝牙解锁电脑 */
#define BEMFA_TOPIC_MODE      "pcmode006"   /* 开关：切换电脑电源模式 (next_mode) */
#define BEMFA_TOPIC_MUTE      "pcmute006"   /* 开关：电脑静音切换 (mute) */
#define BEMFA_TOPIC_MON       "pcmon006"    /* 开关：电脑显示器熄屏/唤醒 (mon) */
#define BEMFA_TOPIC_MEDIA     "pcmedia006"  /* 开关：控制电脑媒体播放/暂停 */
#define BEMFA_TOPIC_NOTE      "note006"     /* 远程消息推送 -> 灵动岛弹窗 */
#define BEMFA_TOPIC_BATTERY   "amobatt004"  /* 传感器：上报板载电池电量 */

#define BEMFA_NVS_NS          "bemfa"
#define BEMFA_NVS_KEY_UID     "uid"
#define BEMFA_SD_CFG_PATH     "/sdcard/bemfa.txt"

/* 可选编译期默认私钥（留空则从 NVS 或 /sdcard/bemfa.txt 读取） */
#ifndef BEMFA_DEFAULT_UID
#define BEMFA_DEFAULT_UID     ""
#endif

static SemaphoreHandle_t s_lock = NULL;
static esp_mqtt_client_handle_t s_client = NULL;
static char s_uid[64] = BEMFA_DEFAULT_UID;
static volatile bool s_connected = false;
static volatile bool s_reload_req = false;

static volatile int s_last_bat_pct = -1;
static int s_pub_bat_pct = -1;
static int64_t s_last_bat_pub_us = 0;
static volatile bool s_last_pc_locked = false;

static void trim_str(char *s)
{
    if (!s) return;
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\r' || s[len - 1] == '\n' ||
                       s[len - 1] == ' '  || s[len - 1] == '\t')) {
        s[--len] = '\0';
    }
    char *p = s;
    while (*p == ' ' || *p == '\t') p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
}

static bool load_uid_from_nvs(char *out, size_t out_sz)
{
    nvs_handle_t h;
    if (nvs_open(BEMFA_NVS_NS, NVS_READONLY, &h) != ESP_OK) return false;
    size_t len = out_sz;
    esp_err_t err = nvs_get_str(h, BEMFA_NVS_KEY_UID, out, &len);
    nvs_close(h);
    if (err != ESP_OK) return false;
    trim_str(out);
    return out[0] != '\0';
}

static bool load_uid_from_sd(char *out, size_t out_sz)
{
    if (!bridge_sd_is_mounted()) return false;
    FILE *f = fopen(BEMFA_SD_CFG_PATH, "r");
    if (!f) return false;
    char line[96] = {0};
    bool ok = false;
    while (fgets(line, sizeof(line), f)) {
        trim_str(line);
        if (line[0] == '\0' || line[0] == '#') continue;
        strlcpy(out, line, out_sz);
        ok = (out[0] != '\0');
        break;
    }
    fclose(f);
    return ok;
}

static void refresh_uid_locked(void)
{
    char buf[64] = {0};
    if (load_uid_from_nvs(buf, sizeof(buf))) {
        strlcpy(s_uid, buf, sizeof(s_uid));
        return;
    }
    if (load_uid_from_sd(buf, sizeof(buf))) {
        strlcpy(s_uid, buf, sizeof(s_uid));
        return;
    }
    strlcpy(s_uid, BEMFA_DEFAULT_UID, sizeof(s_uid));
    trim_str(s_uid);
}

static void publish_screen_state(bool on, int brightness_pct)
{
    if (!s_connected || !s_client) return;
    char msg[24];
    if (on) {
        if (brightness_pct < 5) brightness_pct = 5;
        if (brightness_pct > 100) brightness_pct = 100;
        snprintf(msg, sizeof(msg), "on#%d", brightness_pct);
    } else {
        strlcpy(msg, "off", sizeof(msg));
    }
    esp_mqtt_client_publish(s_client, BEMFA_TOPIC_SCREEN "/set", msg, 0, 0, 0);
}

static void publish_battery_if_due(bool force)
{
    if (!s_connected || !s_client) return;
    int pct = s_last_bat_pct;
    if (pct < 0 || pct > 100) return;

    int64_t now = esp_timer_get_time();
    bool changed = (s_pub_bat_pct < 0) || (abs(pct - s_pub_bat_pct) >= 2);
    bool timeout = (now - s_last_bat_pub_us) >= 60LL * 1000 * 1000;
    if (!force && !changed && !timeout) return;

    char msg[16];
    snprintf(msg, sizeof(msg), "#%d#", pct);
    if (esp_mqtt_client_publish(s_client, BEMFA_TOPIC_BATTERY, msg, 0, 0, 0) >= 0) {
        s_pub_bat_pct = pct;
        s_last_bat_pub_us = now;
    }
}

static void handle_mqtt_message(const char *topic, int topic_len, const char *data, int data_len)
{
    char tbuf[48] = {0};
    char dbuf[160] = {0};
    int tl = topic_len < (int)sizeof(tbuf) - 1 ? topic_len : (int)sizeof(tbuf) - 1;
    int dl = data_len  < (int)sizeof(dbuf) - 1 ? data_len  : (int)sizeof(dbuf) - 1;
    memcpy(tbuf, topic, tl);
    memcpy(dbuf, data, dl);
    trim_str(dbuf);

    ESP_LOGI(TAG, "RX [%s] -> %s", tbuf, dbuf);

    if (strcmp(tbuf, BEMFA_TOPIC_SCREEN) == 0) {
        if (strncmp(dbuf, "on#", 3) == 0) {
            int bri = atoi(dbuf + 3);
            if (bri < 5) bri = 5;
            if (bri > 100) bri = 100;
            ui_remote_set_screen(true, bri);
        } else if (strcmp(dbuf, "on") == 0) {
            ui_remote_set_screen(true, -1);
        } else if (strcmp(dbuf, "off") == 0) {
            ui_remote_set_screen(false, -1);
        }
        return;
    }

    if (strcmp(tbuf, BEMFA_TOPIC_LOCK) == 0) {
        if (strcmp(dbuf, "on") == 0) {
            if (bridge_last_rx_age_ms() < 15000U) {
                bridge_send_cmd("lock");
            } else {
                ble_hid_send_win_l();
            }
        } else if (strcmp(dbuf, "off") == 0) {
            if (!ble_hid_trigger_unlock()) {
                ESP_LOGW(TAG, "Unlock skipped: BLE not connected, no PIN, or busy");
                /* 解锁未执行时将米家开关状态维持为锁定状态 */
                if (s_connected && s_client && s_last_pc_locked) {
                    esp_mqtt_client_publish(s_client, BEMFA_TOPIC_LOCK "/set", "on", 0, 0, 0);
                }
            }
        }
        return;
    }

    if (strcmp(tbuf, BEMFA_TOPIC_MODE) == 0) {
        if (strcmp(dbuf, "on") == 0 || strcmp(dbuf, "off") == 0) {
            bridge_send_cmd("next_mode");
        }
        return;
    }

    if (strcmp(tbuf, BEMFA_TOPIC_MUTE) == 0) {
        if (strcmp(dbuf, "on") == 0 || strcmp(dbuf, "off") == 0) {
            bridge_send_cmd("mute");
        }
        return;
    }

    if (strcmp(tbuf, BEMFA_TOPIC_MON) == 0) {
        if (strcmp(dbuf, "on") == 0 || strcmp(dbuf, "off") == 0) {
            bridge_send_cmd("mon");
        }
        return;
    }

    if (strcmp(tbuf, BEMFA_TOPIC_MEDIA) == 0) {
        if (strcmp(dbuf, "on") == 0 || strcmp(dbuf, "off") == 0) {
            bridge_send_cmd("media_toggle");
        }
        return;
    }

    if (strcmp(tbuf, BEMFA_TOPIC_NOTE) == 0) {
        if (dbuf[0] == '\0') return;
        ui_note_t n = { .level = 0 };
        strlcpy(n.title, "远程推送", sizeof(n.title));

        if (dbuf[0] == '{') {
            cJSON *root = cJSON_Parse(dbuf);
            if (root) {
                const cJSON *ti = cJSON_GetObjectItem(root, "ti");
                if (!ti || !cJSON_IsString(ti)) ti = cJSON_GetObjectItem(root, "title");
                const cJSON *tx = cJSON_GetObjectItem(root, "tx");
                if (!tx || !cJSON_IsString(tx)) tx = cJSON_GetObjectItem(root, "text");
                const cJSON *lv = cJSON_GetObjectItem(root, "lv");
                if (!lv || !cJSON_IsString(lv)) lv = cJSON_GetObjectItem(root, "level");
                if (ti && cJSON_IsString(ti) && ti->valuestring[0]) {
                    strlcpy(n.title, ti->valuestring, sizeof(n.title));
                }
                if (tx && cJSON_IsString(tx)) {
                    strlcpy(n.text, tx->valuestring, sizeof(n.text));
                }
                if (lv && cJSON_IsString(lv)) {
                    if (strcmp(lv->valuestring, "ok") == 0) n.level = 1;
                    else if (strcmp(lv->valuestring, "err") == 0) n.level = 2;
                }
                cJSON_Delete(root);
            }
            if (n.text[0] == '\0') strlcpy(n.text, dbuf, sizeof(n.text));
        } else {
            char *sep = strchr(dbuf, '|');
            if (sep && sep != dbuf) {
                *sep = '\0';
                strlcpy(n.title, dbuf, sizeof(n.title));
                strlcpy(n.text, sep + 1, sizeof(n.text));
            } else {
                strlcpy(n.text, dbuf, sizeof(n.text));
            }
        }
        ui_remote_push_note(&n);
        return;
    }
}

static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t ev = (esp_mqtt_event_handle_t)event_data;
    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED: {
        s_connected = true;
        ESP_LOGI(TAG, "Connected to Bemfa MQTT");
        esp_mqtt_client_subscribe(s_client, BEMFA_TOPIC_SCREEN, 0);
        esp_mqtt_client_subscribe(s_client, BEMFA_TOPIC_LOCK, 0);
        esp_mqtt_client_subscribe(s_client, BEMFA_TOPIC_MODE, 0);
        esp_mqtt_client_subscribe(s_client, BEMFA_TOPIC_MUTE, 0);
        esp_mqtt_client_subscribe(s_client, BEMFA_TOPIC_MON, 0);
        esp_mqtt_client_subscribe(s_client, BEMFA_TOPIC_MEDIA, 0);
        esp_mqtt_client_subscribe(s_client, BEMFA_TOPIC_NOTE, 0);

        bool on = true;
        int bri = 100;
        ui_remote_get_screen_state(&on, &bri);
        publish_screen_state(on, bri);
        esp_mqtt_client_publish(s_client, BEMFA_TOPIC_LOCK "/set",
                                s_last_pc_locked ? "on" : "off", 0, 0, 0);
        publish_battery_if_due(true);
        break;
    }
    case MQTT_EVENT_SUBSCRIBED:
        ESP_LOGI(TAG, "Subscribed msg_id=%d", ev->msg_id);
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_connected = false;
        ESP_LOGW(TAG, "Disconnected from Bemfa MQTT");
        break;
    case MQTT_EVENT_DATA:
        if (ev->topic && ev->data) {
            handle_mqtt_message(ev->topic, ev->topic_len, ev->data, ev->data_len);
        }
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGW(TAG, "MQTT error");
        break;
    default:
        break;
    }
}

static void stop_client(void)
{
    s_connected = false;
    if (s_client) {
        esp_mqtt_client_stop(s_client);
        esp_mqtt_client_destroy(s_client);
        s_client = NULL;
    }
}

static void start_client_if_configured(void)
{
    if (s_uid[0] == '\0') {
        ESP_LOGI(TAG, "No Bemfa UID configured; waiting for set_bemfa or /sdcard/bemfa.txt");
        return;
    }
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = BEMFA_BROKER_URI,
        .broker.verification.crt_bundle_attach = esp_crt_bundle_attach,
        .credentials.client_id = s_uid,
        .session.keepalive = 60,
        .network.reconnect_timeout_ms = 5000,
    };
    s_client = esp_mqtt_client_init(&cfg);
    if (!s_client) {
        ESP_LOGE(TAG, "esp_mqtt_client_init failed");
        return;
    }
    esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(s_client);
}

static void bemfa_task(void *arg)
{
    EventGroupHandle_t wev = wifi_get_events();
    if (wev) {
        xEventGroupWaitBits(wev, BIT1, pdFALSE, pdTRUE, portMAX_DELAY);
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    refresh_uid_locked();
    start_client_if_configured();
    xSemaphoreGive(s_lock);

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(2000));

        if (s_reload_req) {
            s_reload_req = false;
            xSemaphoreTake(s_lock, portMAX_DELAY);
            stop_client();
            refresh_uid_locked();
            start_client_if_configured();
            xSemaphoreGive(s_lock);
        } else if (!s_client && s_uid[0] == '\0' && bridge_sd_is_mounted()) {
            /* 若 TF 卡稍后挂载成功，自动尝试读取一次 /sdcard/bemfa.txt */
            char sd_uid[64] = {0};
            if (load_uid_from_sd(sd_uid, sizeof(sd_uid))) {
                xSemaphoreTake(s_lock, portMAX_DELAY);
                strlcpy(s_uid, sd_uid, sizeof(s_uid));
                start_client_if_configured();
                xSemaphoreGive(s_lock);
            }
        }

        publish_battery_if_due(false);
    }
}

void bemfa_start(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    xTaskCreate(bemfa_task, "bemfa_mqtt", 4096, NULL, 4, NULL);
}

esp_err_t bemfa_set_uid(const char *uid)
{
    char clean[64] = {0};
    if (uid) {
        strlcpy(clean, uid, sizeof(clean));
        trim_str(clean);
    }
    if (clean[0] != '\0' && strlen(clean) < 16) {
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t h;
    esp_err_t err = nvs_open(BEMFA_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    if (clean[0] == '\0') {
        err = nvs_erase_key(h, BEMFA_NVS_KEY_UID);
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    } else {
        err = nvs_set_str(h, BEMFA_NVS_KEY_UID, clean);
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);

    if (err == ESP_OK) {
        s_reload_req = true;
    }
    return err;
}

bool bemfa_has_uid(void)
{
    return s_uid[0] != '\0';
}

bool bemfa_is_connected(void)
{
    return s_connected;
}

void bemfa_notify_screen_changed(bool on, int brightness_pct)
{
    publish_screen_state(on, brightness_pct);
}

void bemfa_notify_battery(int pct)
{
    s_last_bat_pct = pct;
}

void bemfa_notify_pc_locked(bool locked)
{
    s_last_pc_locked = locked;
    if (s_connected && s_client) {
        esp_mqtt_client_publish(s_client, BEMFA_TOPIC_LOCK "/set",
                                locked ? "on" : "off", 0, 0, 0);
    }
}
