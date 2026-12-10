#include "ble_hid.h"

#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_bt.h"
#include "esp_hid_common.h"
#include "esp_hidd.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/ble_store.h"
#include "services/gap/ble_svc_gap.h"
#include "services/bas/ble_svc_bas.h"
#include "ui.h"

void ble_store_config_init(void);

static const char *TAG = "ble_hid";

#define BLE_HID_DEVICE_NAME   "PhoneUI Key"
#define BLE_HID_NVS_NS        "ble_hid"
#define BLE_HID_NVS_KEY_PIN   "pin"
#define BLE_HID_PIN_MIN_LEN   4
#define BLE_HID_PIN_MAX_LEN   16
#define BLE_HID_RPT_ID_KBD    1
#define BLE_HID_KBD_RPT_LEN   8

#define NOTIFY_BIT_UNLOCK     (1UL << 0)
#define NOTIFY_BIT_WIN_L      (1UL << 1)
#define NOTIFY_BIT_SCREENSHOT (1UL << 2)

/* 标准 8 字节键盘报告描述符（Report ID 1: [modifier, reserved, key0..key5]） */
static const unsigned char s_kbd_report_map[] = {
    0x05, 0x01, /* Usage Page (Generic Desktop Ctrls) */
    0x09, 0x06, /* Usage (Keyboard) */
    0xA1, 0x01, /* Collection (Application) */
    0x85, 0x01, /*   Report ID (1) */
    0x05, 0x07, /*   Usage Page (Kbrd/Keypad) */
    0x19, 0xE0, /*   Usage Minimum (0xE0) */
    0x29, 0xE7, /*   Usage Maximum (0xE7) */
    0x15, 0x00, /*   Logical Minimum (0) */
    0x25, 0x01, /*   Logical Maximum (1) */
    0x75, 0x01, /*   Report Size (1) */
    0x95, 0x08, /*   Report Count (8) */
    0x81, 0x02, /*   Input (Data,Var,Abs) - Modifier */
    0x95, 0x01, /*   Report Count (1) */
    0x75, 0x08, /*   Report Size (8) */
    0x81, 0x03, /*   Input (Const,Var,Abs) - Reserved */
    0x95, 0x05, /*   Report Count (5) */
    0x75, 0x01, /*   Report Size (1) */
    0x05, 0x08, /*   Usage Page (LEDs) */
    0x19, 0x01, /*   Usage Minimum (Num Lock) */
    0x29, 0x05, /*   Usage Maximum (Kana) */
    0x91, 0x02, /*   Output (Data,Var,Abs) - LEDs */
    0x95, 0x01, /*   Report Count (1) */
    0x75, 0x03, /*   Report Size (3) */
    0x91, 0x03, /*   Output (Const,Var,Abs) - LED Padding */
    0x95, 0x06, /*   Report Count (6) */
    0x75, 0x08, /*   Report Size (8) */
    0x15, 0x00, /*   Logical Minimum (0) */
    0x25, 0x65, /*   Logical Maximum (101) */
    0x05, 0x07, /*   Usage Page (Kbrd/Keypad) */
    0x19, 0x00, /*   Usage Minimum (0x00) */
    0x29, 0x65, /*   Usage Maximum (0x65) */
    0x81, 0x00, /*   Input (Data,Array,Abs) - Keycodes */
    0xC0        /* End Collection */
};

static esp_hid_raw_report_map_t s_report_maps[] = {
    {
        .data = s_kbd_report_map,
        .len = sizeof(s_kbd_report_map),
    },
};

static esp_hid_device_config_t s_hid_config = {
    .vendor_id = 0x16C0,
    .product_id = 0x05DF,
    .version = 0x0100,
    .device_name = BLE_HID_DEVICE_NAME,
    .manufacturer_name = "Waveshare",
    .serial_number = "PUI-01",
    .report_maps = s_report_maps,
    .report_maps_len = 1,
};

static const ble_uuid16_t s_hid_uuid16[] = {
    BLE_UUID16_INIT(0x1812),
};

static esp_hidd_dev_t *s_hid_dev = NULL;
static TaskHandle_t s_worker_task = NULL;
static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static volatile bool s_connected = false;
static volatile bool s_busy = false;
static volatile bool s_nimble_ready = false;
static uint8_t s_battery_pct = 100;
static char s_pin[BLE_HID_PIN_MAX_LEN + 1] = {0};
static struct ble_hs_adv_fields s_adv_fields;

static esp_err_t ble_hid_adv_start(void);

static void load_pin_from_nvs(void)
{
    nvs_handle_t h;
    if (nvs_open(BLE_HID_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        s_pin[0] = '\0';
        return;
    }
    char buf[BLE_HID_PIN_MAX_LEN + 1] = {0};
    size_t len = sizeof(buf);
    esp_err_t err = nvs_get_str(h, BLE_HID_NVS_KEY_PIN, buf, &len);
    nvs_close(h);
    if (err == ESP_OK && strlen(buf) >= BLE_HID_PIN_MIN_LEN) {
        strlcpy(s_pin, buf, sizeof(s_pin));
        ESP_LOGI(TAG, "loaded unlock PIN from NVS (len=%u)", (unsigned)strlen(s_pin));
    } else {
        s_pin[0] = '\0';
    }
}

bool ble_hid_is_connected(void)
{
    return s_connected && (s_hid_dev != NULL);
}

bool ble_hid_is_busy(void)
{
    return s_busy;
}

bool ble_hid_has_pin(void)
{
    return strlen(s_pin) >= BLE_HID_PIN_MIN_LEN;
}

esp_err_t ble_hid_set_pin(const char *pin)
{
    nvs_handle_t h;
    if (pin == NULL || pin[0] == '\0') {
        s_pin[0] = '\0';
        if (nvs_open(BLE_HID_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
            nvs_erase_key(h, BLE_HID_NVS_KEY_PIN);
            nvs_commit(h);
            nvs_close(h);
        }
        ESP_LOGI(TAG, "unlock PIN cleared");
        return ESP_OK;
    }

    size_t len = strlen(pin);
    if (len < BLE_HID_PIN_MIN_LEN || len > BLE_HID_PIN_MAX_LEN) {
        return ESP_ERR_INVALID_ARG;
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)pin[i];
        if (c < 0x20 || c > 0x7E) {
            return ESP_ERR_INVALID_ARG;
        }
    }

    esp_err_t err = nvs_open(BLE_HID_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_str(h, BLE_HID_NVS_KEY_PIN, pin);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) {
        strlcpy(s_pin, pin, sizeof(s_pin));
        ESP_LOGI(TAG, "unlock PIN saved to NVS (len=%u)", (unsigned)len);
    }
    return err;
}

static bool ascii_to_hid(char ch, uint8_t *mod, uint8_t *keycode)
{
    *mod = 0;
    *keycode = 0;
    if (ch >= 'a' && ch <= 'z') {
        *keycode = (uint8_t)(0x04 + (ch - 'a'));
        return true;
    }
    if (ch >= 'A' && ch <= 'Z') {
        *mod = 0x02; /* Left Shift */
        *keycode = (uint8_t)(0x04 + (ch - 'A'));
        return true;
    }
    if (ch >= '1' && ch <= '9') {
        *keycode = (uint8_t)(0x1E + (ch - '1'));
        return true;
    }
    if (ch == '0') {
        *keycode = 0x27;
        return true;
    }
    switch (ch) {
    case ' ':  *keycode = 0x2C; return true;
    case '\n': *keycode = 0x28; return true;
    case '-':  *keycode = 0x2D; return true;
    case '_':  *mod = 0x02; *keycode = 0x2D; return true;
    case '=':  *keycode = 0x2E; return true;
    case '+':  *mod = 0x02; *keycode = 0x2E; return true;
    case '[':  *keycode = 0x2F; return true;
    case '{':  *mod = 0x02; *keycode = 0x2F; return true;
    case ']':  *keycode = 0x30; return true;
    case '}':  *mod = 0x02; *keycode = 0x30; return true;
    case '\\': *keycode = 0x31; return true;
    case '|':  *mod = 0x02; *keycode = 0x31; return true;
    case ';':  *keycode = 0x33; return true;
    case ':':  *mod = 0x02; *keycode = 0x33; return true;
    case '\'': *keycode = 0x34; return true;
    case '"':  *mod = 0x02; *keycode = 0x34; return true;
    case ',':  *keycode = 0x36; return true;
    case '<':  *mod = 0x02; *keycode = 0x36; return true;
    case '.':  *keycode = 0x37; return true;
    case '>':  *mod = 0x02; *keycode = 0x37; return true;
    case '/':  *keycode = 0x38; return true;
    case '?':  *mod = 0x02; *keycode = 0x38; return true;
    case '!':  *mod = 0x02; *keycode = 0x1E; return true;
    case '@':  *mod = 0x02; *keycode = 0x1F; return true;
    case '#':  *mod = 0x02; *keycode = 0x20; return true;
    case '$':  *mod = 0x02; *keycode = 0x21; return true;
    case '%':  *mod = 0x02; *keycode = 0x22; return true;
    case '^':  *mod = 0x02; *keycode = 0x23; return true;
    case '&':  *mod = 0x02; *keycode = 0x24; return true;
    case '*':  *mod = 0x02; *keycode = 0x25; return true;
    case '(':  *mod = 0x02; *keycode = 0x26; return true;
    case ')':  *mod = 0x02; *keycode = 0x27; return true;
    default:   return false;
    }
}

static void send_kbd_report(uint8_t mod, uint8_t keycode)
{
    if (!s_hid_dev || !s_connected) return;
    uint8_t rpt[BLE_HID_KBD_RPT_LEN] = { mod, 0x00, keycode, 0, 0, 0, 0, 0 };
    esp_hidd_dev_input_set(s_hid_dev, 0, BLE_HID_RPT_ID_KBD, rpt, sizeof(rpt));
}

static void send_key_tap(uint8_t mod, uint8_t keycode, uint32_t hold_ms, uint32_t gap_ms)
{
    send_kbd_report(mod, keycode);
    vTaskDelay(pdMS_TO_TICKS(hold_ms));
    send_kbd_report(0, 0);
    vTaskDelay(pdMS_TO_TICKS(gap_ms));
}

static void ble_hid_worker_task(void *arg)
{
    (void)arg;
    uint32_t bits = 0;
    while (1) {
        if (xTaskNotifyWait(0, UINT32_MAX, &bits, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (!ble_hid_is_connected()) {
            continue;
        }

        if (bits & NOTIFY_BIT_WIN_L) {
            s_busy = true;
            send_key_tap(0x08 /* Left GUI */, 0x0F /* 'l' */, 60, 40);
            s_busy = false;
        }

        if (bits & NOTIFY_BIT_SCREENSHOT) {
            s_busy = true;
            send_key_tap(0x0A /* Left GUI (0x08) | Left Shift (0x02) */, 0x16 /* 's' */, 40, 20);
            s_busy = false;
        }

        if (bits & NOTIFY_BIT_UNLOCK) {
            char pin_copy[BLE_HID_PIN_MAX_LEN + 1];
            strlcpy(pin_copy, s_pin, sizeof(pin_copy));
            size_t len = strlen(pin_copy);
            if (len >= BLE_HID_PIN_MIN_LEN) {
                s_busy = true;
                ESP_LOGI(TAG, "sending unlock sequence (len=%u)", (unsigned)len);
                /* 先发 Space 唤醒屏幕并收起锁屏壁纸，等待 PIN 输入框获得焦点 */
                send_key_tap(0, 0x2C, 50, 900);
                for (size_t i = 0; i < len && ble_hid_is_connected(); i++) {
                    uint8_t mod = 0, kc = 0;
                    if (ascii_to_hid(pin_copy[i], &mod, &kc)) {
                        send_key_tap(mod, kc, 45, 55);
                    }
                }
                s_busy = false;
            }
            memset(pin_copy, 0, sizeof(pin_copy));
        }
    }
}

bool ble_hid_trigger_unlock(void)
{
    if (!ble_hid_is_connected() || !ble_hid_has_pin() || s_busy || !s_worker_task) {
        return false;
    }
    xTaskNotify(s_worker_task, NOTIFY_BIT_UNLOCK, eSetBits);
    return true;
}

bool ble_hid_send_win_l(void)
{
    if (!ble_hid_is_connected() || s_busy || !s_worker_task) {
        return false;
    }
    xTaskNotify(s_worker_task, NOTIFY_BIT_WIN_L, eSetBits);
    return true;
}

void ble_hid_send_screenshot(void)
{
    if (!ble_hid_is_connected() || s_busy || !s_worker_task) {
        return;
    }
    xTaskNotify(s_worker_task, NOTIFY_BIT_SCREENSHOT, eSetBits);
}

static int nimble_hid_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    struct ble_gap_conn_desc desc;
    int rc;

    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        ESP_LOGI(TAG, "GAP connect status=%d", event->connect.status);
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
        } else {
            s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            s_connected = false;
            ble_hid_adv_start();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "GAP disconnect reason=%d", event->disconnect.reason);
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_connected = false;
        ui_set_ble_hid(false);
        ble_hid_adv_start();
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        ESP_LOGI(TAG, "GAP enc_change status=%d", event->enc_change.status);
        if (event->enc_change.status == 0) {
            s_connected = true;
            ble_svc_bas_battery_level_set(s_battery_pct);
            ui_set_ble_hid(true);
        }
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        ESP_LOGI(TAG, "GAP adv_complete reason=%d", event->adv_complete.reason);
        if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
            ble_hid_adv_start();
        }
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING:
        rc = ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc);
        if (rc == 0) {
            ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;

    default:
        return 0;
    }
}

static esp_err_t ble_hid_adv_start(void)
{
    if (ble_gap_adv_active()) {
        return ESP_OK;
    }
    uint8_t own_addr_type = BLE_OWN_ADDR_PUBLIC;
    int rc = ble_hs_id_infer_auto(0, &own_addr_type);
    if (rc != 0) {
        ESP_LOGW(TAG, "ble_hs_id_infer_auto rc=%d, fallback public", rc);
        own_addr_type = BLE_OWN_ADDR_PUBLIC;
    }
    rc = ble_gap_adv_set_fields(&s_adv_fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_set_fields failed: %d", rc);
        return ESP_FAIL;
    }
    struct ble_gap_adv_params adv_params = {0};
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(own_addr_type, NULL, BLE_HS_FOREVER,
                           &adv_params, nimble_hid_gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "ble_gap_adv_start failed: %d", rc);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "advertising as \"%s\"", BLE_HID_DEVICE_NAME);
    return ESP_OK;
}

static void ble_hidd_event_callback(void *handler_args, esp_event_base_t base, int32_t id, void *event_data)
{
    (void)handler_args;
    (void)base;
    esp_hidd_event_t event = (esp_hidd_event_t)id;
    esp_hidd_event_data_t *param = (esp_hidd_event_data_t *)event_data;

    switch (event) {
    case ESP_HIDD_START_EVENT:
        ESP_LOGI(TAG, "ESP_HIDD_START_EVENT");
        s_nimble_ready = true;
        ble_svc_bas_battery_level_set(s_battery_pct);
        ble_hid_adv_start();
        break;
    case ESP_HIDD_CONNECT_EVENT:
        ESP_LOGI(TAG, "ESP_HIDD_CONNECT_EVENT");
        ble_svc_bas_battery_level_set(s_battery_pct);
        break;
    case ESP_HIDD_DISCONNECT_EVENT:
        ESP_LOGI(TAG, "ESP_HIDD_DISCONNECT_EVENT: %s",
                 esp_hid_disconnect_reason_str(esp_hidd_dev_transport_get(param->disconnect.dev),
                                               param->disconnect.reason));
        s_connected = false;
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        ui_set_ble_hid(false);
        ble_hid_adv_start();
        break;
    default:
        break;
    }
}

static void ble_hid_host_task(void *param)
{
    (void)param;
    ESP_LOGI(TAG, "NimBLE host task started");
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_hid_clear_bonds(void)
{
    if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    ble_store_clear();
    s_connected = false;
    ui_set_ble_hid(false);
    ble_hid_adv_start();
    ESP_LOGI(TAG, "BLE bonds cleared");
}

void ble_hid_set_battery(int pct)
{
    uint8_t lv = (pct >= 0 && pct <= 100) ? (uint8_t)pct : 100;
    s_battery_pct = lv;
    if (s_nimble_ready) {
        ble_svc_bas_battery_level_set(lv);
    }
}

void ble_hid_start(void)
{
    load_pin_from_nvs();
    ESP_LOGI(TAG, "ble_hid init start, free internal=%u, largest=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));

    esp_err_t ret = esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "bt mem release: %s", esp_err_to_name(ret));
    }

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ret = esp_bt_controller_init(&bt_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "bt controller init failed: %s", esp_err_to_name(ret));
        return;
    }
    ret = esp_bt_controller_enable(ESP_BT_MODE_BLE);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "bt controller enable failed: %s", esp_err_to_name(ret));
        return;
    }
    ret = esp_nimble_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_nimble_init failed: %s", esp_err_to_name(ret));
        return;
    }
    ESP_LOGI(TAG, "after bt_ctrl+nimble_init, free internal=%u, largest=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));

    memset(&s_adv_fields, 0, sizeof(s_adv_fields));
    s_adv_fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    s_adv_fields.appearance = ESP_HID_APPEARANCE_KEYBOARD;
    s_adv_fields.appearance_is_present = 1;
    s_adv_fields.tx_pwr_lvl_is_present = 1;
    s_adv_fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    s_adv_fields.name = (uint8_t *)BLE_HID_DEVICE_NAME;
    s_adv_fields.name_len = strlen(BLE_HID_DEVICE_NAME);
    s_adv_fields.name_is_complete = 1;
    s_adv_fields.uuids16 = (ble_uuid16_t *)s_hid_uuid16;
    s_adv_fields.num_uuids16 = 1;
    s_adv_fields.uuids16_is_complete = 1;

    ble_svc_gap_device_name_set(BLE_HID_DEVICE_NAME);
    ble_svc_gap_device_appearance_set(ESP_HID_APPEARANCE_KEYBOARD);

    /* Just Works + Bonding（无需每次输配对码，Windows 点击配对即连） */
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ID | BLE_SM_PAIR_KEY_DIST_ENC;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ID | BLE_SM_PAIR_KEY_DIST_ENC;

    ret = esp_hidd_dev_init(&s_hid_config, ESP_HID_TRANSPORT_BLE, ble_hidd_event_callback, &s_hid_dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_hidd_dev_init failed: %s", esp_err_to_name(ret));
        return;
    }

    ble_store_config_init();
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    ret = esp_nimble_enable(ble_hid_host_task);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_nimble_enable failed: %s", esp_err_to_name(ret));
        return;
    }

    xTaskCreate(ble_hid_worker_task, "ble_hid_work", 2560, NULL, 4, &s_worker_task);
    ESP_LOGI(TAG, "ble_hid started, free internal=%u, largest=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}
