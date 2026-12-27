#include "screen_shot.h"
#include "ui.h"
#include "bsp/esp-bsp.h"
#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

#define SHOT_W 480
#define SHOT_H 480
#define SHOT_BYTES (SHOT_W * SHOT_H * 2)

static const char *TAG = "screen_shot";
static lv_display_flush_cb_t s_orig_flush_cb = NULL;
static uint8_t *s_shot_fb = NULL;
static volatile bool s_capturing = false;

static void shot_flush_cb(lv_display_t *d, const lv_area_t *area, uint8_t *px_map)
{
    if (s_capturing && s_shot_fb && area) {
        int32_t w = area->x2 - area->x1 + 1;
        if (w > 0) {
            int32_t cx1 = area->x1 < 0 ? 0 : area->x1;
            int32_t cx2 = area->x2 >= SHOT_W ? (SHOT_W - 1) : area->x2;
            int32_t cy1 = area->y1 < 0 ? 0 : area->y1;
            int32_t cy2 = area->y2 >= SHOT_H ? (SHOT_H - 1) : area->y2;
            if (cx1 <= cx2 && cy1 <= cy2) {
                size_t copy_bytes = (size_t)(cx2 - cx1 + 1) * 2;
                int32_t x_skip = cx1 - area->x1;
                for (int32_t y = cy1; y <= cy2; y++) {
                    const uint8_t *src = px_map + (((size_t)(y - area->y1) * (size_t)w) + (size_t)x_skip) * 2;
                    uint8_t *dst = s_shot_fb + ((size_t)y * SHOT_W + (size_t)cx1) * 2;
                    memcpy(dst, src, copy_bytes);
                }
            }
        }
    }
    if (s_orig_flush_cb) {
        s_orig_flush_cb(d, area, px_map);
    }
}

static esp_err_t shot_raw_handler(httpd_req_t *req)
{
    if (!s_shot_fb) {
        s_shot_fb = (uint8_t *)heap_caps_malloc(SHOT_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_shot_fb) {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "PSRAM alloc failed");
            return ESP_FAIL;
        }
    }

    char view[32] = "";
    size_t qlen = httpd_req_get_url_query_len(req);
    if (qlen > 0 && qlen < 128) {
        char qbuf[128];
        if (httpd_req_get_url_query_str(req, qbuf, sizeof(qbuf)) == ESP_OK) {
            httpd_query_key_value(qbuf, "view", view, sizeof(view));
        }
    }

    if (view[0]) {
        bsp_display_lock(-1);
        ui_shot_select_view(view);
        bsp_display_unlock();
        vTaskDelay(pdMS_TO_TICKS(80));
    }

    memset(s_shot_fb, 0, SHOT_BYTES);
    s_capturing = true;
    bsp_display_lock(-1);
    lv_obj_t *scr = lv_screen_active();
    if (scr) lv_obj_invalidate(scr);
    bsp_display_unlock();
    vTaskDelay(pdMS_TO_TICKS(220));
    s_capturing = false;

    httpd_resp_set_type(req, "application/octet-stream");
    const size_t chunk = 16384;
    for (size_t off = 0; off < SHOT_BYTES; off += chunk) {
        size_t len = SHOT_BYTES - off;
        if (len > chunk) len = chunk;
        if (httpd_resp_send_chunk(req, (const char *)(s_shot_fb + off), len) != ESP_OK) {
            httpd_resp_send_chunk(req, NULL, 0);
            return ESP_FAIL;
        }
    }
    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}

void screen_shot_init(lv_display_t *disp)
{
    if (!disp) return;
    s_orig_flush_cb = lv_display_get_flush_cb(disp);
    lv_display_set_flush_cb(disp, shot_flush_cb);

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 6144;
    httpd_handle_t srv = NULL;
    if (httpd_start(&srv, &cfg) == ESP_OK) {
        httpd_uri_t uri = {
            .uri = "/shot.raw",
            .method = HTTP_GET,
            .handler = shot_raw_handler,
            .user_ctx = NULL,
        };
        httpd_register_uri_handler(srv, &uri);
        ESP_LOGI(TAG, "Screenshot HTTP endpoint /shot.raw ready on port 80");
    } else {
        ESP_LOGW(TAG, "httpd_start failed");
    }
}
