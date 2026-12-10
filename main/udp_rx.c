/* WiFi UDP 数据通道：监听 0.0.0.0:3333，接收电脑桥的局域网广播/单播
 * 同时支持双向无线通信：定期向 3334 广播包供电脑自动锁定板子 IP，
 * 并在板子遥控按钮按下时通过 UDP 3334 把命令无线发回电脑（与 USB 串口双通道并存）
 */
#include "bridge_rx.h"
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <fcntl.h>
#include <errno.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "esp_wifi.h"
#include "esp_mac.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include "ui.h"

#define UDP_RX_PORT 3333
#define UDP_TX_PORT 3334
#define MQTT_DEFAULT_HOST   "broker.emqx.io"
#define MQTT_DEFAULT_PORT   "1883"
#define MQTT_DEFAULT_PREFIX "phoneui"

static const char *TAG = "udp_rx";

static char s_mqtt_host[64]        = MQTT_DEFAULT_HOST;
static char s_mqtt_port[8]         = MQTT_DEFAULT_PORT;
static char s_mqtt_prefix[48]      = MQTT_DEFAULT_PREFIX;
static char s_mqtt_client_id[32]   = "";
static char s_mqtt_topic_state[96] = "";
static char s_mqtt_topic_cmd[96]   = "";
static bool s_mqtt_cfg_loaded      = false;

static void mqtt_trim(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    size_t start = 0;
    while (s[start] && isspace((unsigned char)s[start])) start++;
    if (start > 0) memmove(s, s + start, len - start + 1);
}

static void mqtt_init_identity(void)
{
    if (s_mqtt_cfg_loaded) return;

    uint8_t mac[6] = { 0 };
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char chip_id[13];
    snprintf(chip_id, sizeof(chip_id), "%02x%02x%02x%02x%02x%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    /* 支持从 /sdcard/mqtt.txt 覆盖自定义 Broker 与前缀：
     * 格式支持 key=value（host=..., port=..., prefix=...）或首行 host,port,prefix */
    FILE *fp = fopen("/sdcard/mqtt.txt", "r");
    if (fp) {
        char line[128];
        while (fgets(line, sizeof(line), fp)) {
            mqtt_trim(line);
            if (line[0] == '\0' || line[0] == '#') continue;
            char *eq = strchr(line, '=');
            if (eq) {
                *eq = '\0';
                char *val = eq + 1;
                mqtt_trim(line);
                mqtt_trim(val);
                if (val[0] == '\0') continue;
                if (strcmp(line, "host") == 0 || strcmp(line, "broker") == 0) {
                    strlcpy(s_mqtt_host, val, sizeof(s_mqtt_host));
                } else if (strcmp(line, "port") == 0) {
                    strlcpy(s_mqtt_port, val, sizeof(s_mqtt_port));
                } else if (strcmp(line, "prefix") == 0) {
                    strlcpy(s_mqtt_prefix, val, sizeof(s_mqtt_prefix));
                }
            } else {
                char *c1 = strchr(line, ',');
                if (c1) {
                    *c1 = '\0';
                    char *p2 = c1 + 1;
                    char *c2 = strchr(p2, ',');
                    if (c2) *c2 = '\0';
                    mqtt_trim(line);
                    mqtt_trim(p2);
                    if (line[0]) strlcpy(s_mqtt_host, line, sizeof(s_mqtt_host));
                    if (p2[0])   strlcpy(s_mqtt_port, p2, sizeof(s_mqtt_port));
                    if (c2) {
                        char *p3 = c2 + 1;
                        mqtt_trim(p3);
                        if (p3[0]) strlcpy(s_mqtt_prefix, p3, sizeof(s_mqtt_prefix));
                    }
                } else {
                    strlcpy(s_mqtt_host, line, sizeof(s_mqtt_host));
                }
                break;
            }
        }
        fclose(fp);
        ESP_LOGI(TAG, "loaded custom MQTT config from /sdcard/mqtt.txt");
    }

    snprintf(s_mqtt_client_id, sizeof(s_mqtt_client_id), "pui_%s", chip_id);
    snprintf(s_mqtt_topic_state, sizeof(s_mqtt_topic_state), "%s/%s/state", s_mqtt_prefix, chip_id);
    snprintf(s_mqtt_topic_cmd, sizeof(s_mqtt_topic_cmd), "%s/%s/cmd", s_mqtt_prefix, chip_id);
    s_mqtt_cfg_loaded = true;

    ESP_LOGI(TAG, "MQTT broker=%s:%s client_id=%s", s_mqtt_host, s_mqtt_port, s_mqtt_client_id);
    ESP_LOGI(TAG, "MQTT topics: state=%s cmd=%s", s_mqtt_topic_state, s_mqtt_topic_cmd);
}

extern EventGroupHandle_t wifi_get_events(void);
#define EV_IP BIT1

static int s_sock = -1;
static uint32_t s_pc_addr = 0;   /* 收到电脑 UDP 包的源 IP */
static TickType_t s_last_rx_tick = 0;
static SemaphoreHandle_t s_tx_mux = NULL;

/* ---- 轻量 MQTT 3.1.1 客户端（复用 udp_rx 任务，缓冲放 PSRAM 省内部 RAM） ---- */
static int s_mqtt_sock = -1;
static TickType_t s_mqtt_ping_tick = 0;
static TickType_t s_mqtt_retry_tick = 0;
static uint8_t *s_mqtt_rx = NULL;
static int s_mqtt_rx_len = 0;
static uint8_t *s_mqtt_tx = NULL;
static char *s_mqtt_jline = NULL;
static char *s_udp_line = NULL;
static uint8_t *s_udp_buf = NULL;

static void udp_alloc_buffers(void)
{
    if (!s_mqtt_rx)    s_mqtt_rx    = (uint8_t *)heap_caps_malloc(768, MALLOC_CAP_SPIRAM);
    if (!s_mqtt_tx)    s_mqtt_tx    = (uint8_t *)heap_caps_malloc(512, MALLOC_CAP_SPIRAM);
    if (!s_mqtt_jline) s_mqtt_jline = (char *)heap_caps_malloc(512, MALLOC_CAP_SPIRAM);
    if (!s_udp_line)   s_udp_line   = (char *)heap_caps_malloc(512, MALLOC_CAP_SPIRAM);
    if (!s_udp_buf)    s_udp_buf    = (uint8_t *)heap_caps_malloc(512, MALLOC_CAP_SPIRAM);
}

static int mqtt_encode_len(uint8_t *dst, int n)
{
    int i = 0;
    do {
        uint8_t b = (uint8_t)(n % 128);
        n /= 128;
        if (n > 0) b |= 0x80;
        dst[i++] = b;
    } while (n > 0);
    return i;
}

static void mqtt_close(void)
{
    if (s_mqtt_sock >= 0) {
        close(s_mqtt_sock);
        s_mqtt_sock = -1;
    }
    s_mqtt_rx_len = 0;
}

static void mqtt_connect_and_sub(void)
{
    if (!s_mqtt_tx || !s_mqtt_rx) return;
    mqtt_init_identity();
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM };
    struct addrinfo *res = NULL;
    if (getaddrinfo(s_mqtt_host, s_mqtt_port, &hints, &res) != 0 || !res) {
        return;
    }
    int ms = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (ms < 0) {
        freeaddrinfo(res);
        return;
    }
    struct timeval tv = { .tv_sec = 3, .tv_usec = 0 };
    setsockopt(ms, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(ms, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    if (connect(ms, res->ai_addr, res->ai_addrlen) != 0) {
        close(ms);
        freeaddrinfo(res);
        return;
    }
    freeaddrinfo(res);

    /* CONNECT: client_id="pui_<chip_id>"（使用局部缓冲，握手期间不占 s_tx_mux） */
    uint8_t tx[160];
    const char *cid = s_mqtt_client_id;
    int cid_len = (int)strlen(cid);
    int rem = 10 + 2 + cid_len;
    int pos = 0;
    tx[pos++] = 0x10;
    pos += mqtt_encode_len(tx + pos, rem);
    tx[pos++] = 0x00; tx[pos++] = 0x04;
    memcpy(tx + pos, "MQTT", 4); pos += 4;
    tx[pos++] = 0x04; /* v3.1.1 */
    tx[pos++] = 0x02; /* CleanSession */
    tx[pos++] = 0x00; tx[pos++] = 60; /* KeepAlive 60s */
    tx[pos++] = (uint8_t)(cid_len >> 8); tx[pos++] = (uint8_t)(cid_len & 0xFF);
    memcpy(tx + pos, cid, cid_len); pos += cid_len;

    if (send(ms, tx, pos, 0) != pos) {
        close(ms);
        return;
    }
    uint8_t ack[8];
    if (recv(ms, ack, sizeof(ack), 0) < 4 || ack[0] != 0x20 || ack[3] != 0) {
        close(ms);
        return;
    }

    /* SUBSCRIBE state topic */
    int tlen = (int)strlen(s_mqtt_topic_state);
    rem = 2 + 2 + tlen + 1;
    pos = 0;
    tx[pos++] = 0x82;
    pos += mqtt_encode_len(tx + pos, rem);
    tx[pos++] = 0x00; tx[pos++] = 0x01;
    tx[pos++] = (uint8_t)(tlen >> 8); tx[pos++] = (uint8_t)(tlen & 0xFF);
    memcpy(tx + pos, s_mqtt_topic_state, tlen); pos += tlen;
    tx[pos++] = 0x00;
    if (send(ms, tx, pos, 0) != pos) {
        close(ms);
        return;
    }

    int flags = fcntl(ms, F_GETFL, 0);
    fcntl(ms, F_SETFL, flags | O_NONBLOCK);
    if (!s_tx_mux || xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(200)) == pdTRUE) {
        s_mqtt_sock = ms;
        s_mqtt_rx_len = 0;
        s_mqtt_ping_tick = xTaskGetTickCount();
        if (s_tx_mux) xSemaphoreGive(s_tx_mux);
        ESP_LOGI(TAG, "MQTT connected to %s:%s (%s)", s_mqtt_host, s_mqtt_port, s_mqtt_topic_state);
    } else {
        close(ms);
    }
}

static void mqtt_publish_cmd_locked(const char *payload, int len)
{
    if (s_mqtt_sock < 0 || !s_mqtt_tx || !payload || len <= 0) return;
    int tlen = (int)strlen(s_mqtt_topic_cmd);
    int rem = 2 + tlen + len;
    if (rem + 4 > 512) return;
    int pos = 0;
    s_mqtt_tx[pos++] = 0x30;
    pos += mqtt_encode_len(s_mqtt_tx + pos, rem);
    s_mqtt_tx[pos++] = (uint8_t)(tlen >> 8);
    s_mqtt_tx[pos++] = (uint8_t)(tlen & 0xFF);
    memcpy(s_mqtt_tx + pos, s_mqtt_topic_cmd, tlen);
    pos += tlen;
    memcpy(s_mqtt_tx + pos, payload, len);
    pos += len;
    if (send(s_mqtt_sock, s_mqtt_tx, pos, 0) < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        mqtt_close();
    }
}

static void mqtt_poll_rx(void)
{
    if (s_mqtt_sock < 0 || !s_mqtt_rx || !s_mqtt_jline) return;
    while (1) {
        int space = 768 - 1 - s_mqtt_rx_len;
        if (space <= 0) { s_mqtt_rx_len = 0; space = 768 - 1; }
        int r = recv(s_mqtt_sock, s_mqtt_rx + s_mqtt_rx_len, space, 0);
        if (r > 0) {
            s_mqtt_rx_len += r;
        } else if (r == 0 || (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
            mqtt_close();
            return;
        } else {
            break;
        }
    }

    int off = 0;
    while (s_mqtt_rx_len - off >= 2) {
        uint8_t hdr = s_mqtt_rx[off];
        int idx = off + 1;
        int rem = 0, mult = 1;
        bool ok = true;
        while (1) {
            if (idx >= s_mqtt_rx_len) { ok = false; break; }
            uint8_t b = s_mqtt_rx[idx++];
            rem += (b & 0x7F) * mult;
            if (!(b & 0x80)) break;
            mult *= 128;
            if (mult > 128 * 128 * 128) { mqtt_close(); return; }
        }
        if (!ok || (s_mqtt_rx_len - idx) < rem) break;
        if ((hdr & 0xF0) == 0x30 && rem >= 2) {
            int tlen = ((int)s_mqtt_rx[idx] << 8) | s_mqtt_rx[idx + 1];
            int pay_off = idx + 2 + tlen + ((hdr & 0x06) ? 2 : 0);
            int end = idx + rem;
            if (pay_off <= end) {
                int plen = end - pay_off;
                if (plen > 0 && plen < 512) {
                    memcpy(s_mqtt_jline, s_mqtt_rx + pay_off, plen);
                    s_mqtt_jline[plen] = '\0';
                    TickType_t now = xTaskGetTickCount();
                    bool lan_alive = (s_pc_addr != 0) && ((now - s_last_rx_tick) < pdMS_TO_TICKS(6000));
                    if (!lan_alive) {
                        bridge_handle_line(s_mqtt_jline);
                    }
                }
            }
        }
        off = idx + rem;
    }
    if (off > 0) {
        int left = s_mqtt_rx_len - off;
        if (left > 0) memmove(s_mqtt_rx, s_mqtt_rx + off, left);
        s_mqtt_rx_len = left;
    }
}

void udp_send_cmd(const char *payload, int len)
{
    if (payload == NULL || len <= 0) return;
    if (s_tx_mux && xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(50)) != pdTRUE) return;

    TickType_t now = xTaskGetTickCount();
    bool pc_alive = (s_pc_addr != 0) &&
                    (s_pc_addr != htonl(INADDR_BROADCAST)) &&
                    ((now - s_last_rx_tick) < pdMS_TO_TICKS(6000));

    if (s_sock >= 0) {
        struct sockaddr_in dest = { 0 };
        dest.sin_family = AF_INET;
        dest.sin_port = htons(UDP_TX_PORT);
        if (pc_alive) {
            dest.sin_addr.s_addr = s_pc_addr;
        } else {
            dest.sin_addr.s_addr = htonl(INADDR_BROADCAST);
        }
        sendto(s_sock, payload, len, 0, (struct sockaddr *)&dest, sizeof(dest));
    }

    if (!pc_alive && s_mqtt_sock >= 0) {
        mqtt_publish_cmd_locked(payload, len);
    }

    if (s_tx_mux) xSemaphoreGive(s_tx_mux);
}

static void udp_rx_task(void *arg)
{
    (void)arg;
    EventGroupHandle_t ev = wifi_get_events();

    /* 等 WiFi 首次拿到 IP */
    while (!(xEventGroupGetBits(ev) & EV_IP)) {
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "socket failed");
        vTaskDelete(NULL);
        return;
    }

    /* 发送广播配置 */
    int bc = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &bc, sizeof(bc));

    /* 设置 1 秒接收超时，定期发送无线探测包 */
    struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in addr = { 0 };
    addr.sin_family = AF_INET;
    addr.sin_port = htons(UDP_RX_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind failed");
        close(sock);
        vTaskDelete(NULL);
        return;
    }
    s_sock = sock;
    udp_alloc_buffers();
    mqtt_init_identity();
    ESP_LOGI(TAG, "listening on UDP %d (tx -> %d)", UDP_RX_PORT, UDP_TX_PORT);

    int idx = 0;
    uint32_t hb_cnt = 0;

    while (1) {
        struct sockaddr_in src_addr = { 0 };
        socklen_t socklen = sizeof(src_addr);
        int n = recvfrom(sock, s_udp_buf, 511, 0,
                         (struct sockaddr *)&src_addr, &socklen);

        if (n > 0) {
            if (src_addr.sin_addr.s_addr != 0) {
                s_pc_addr = src_addr.sin_addr.s_addr;
                s_last_rx_tick = xTaskGetTickCount();
            }
            s_udp_buf[n] = '\0';
            for (int i = 0; i < n; i++) {
                char c = (char)s_udp_buf[i];
                if (c == '\n' || c == '\r') {
                    if (idx > 0) {
                        s_udp_line[idx] = '\0';
                        bridge_handle_line(s_udp_line);
                        idx = 0;
                    }
                } else if (idx < 511) {
                    s_udp_line[idx++] = c;
                } else {
                    idx = 0;
                }
            }
        }

        /* 每隔 2 次接收循环，若 Wi-Fi 在线则发一次探测包，供电脑自动锁定板子 IP */
        if ((++hb_cnt % 2) == 0 && (xEventGroupGetBits(ev) & EV_IP)) {
            const char *hb = "{\"cmd\":\"hello\"}\n";
            udp_send_cmd(hb, (int)strlen(hb));
        }

        /* 离家走手机热点时自动切 MQTT 中转；在家收得到局域网 UDP 则断开 MQTT 省内存 */
        TickType_t now = xTaskGetTickCount();
        bool lan_alive = (s_pc_addr != 0) && ((now - s_last_rx_tick) < pdMS_TO_TICKS(8000));
        if ((xEventGroupGetBits(ev) & EV_IP) && !lan_alive) {
            if (s_mqtt_sock < 0 && (now - s_mqtt_retry_tick) >= pdMS_TO_TICKS(10000)) {
                s_mqtt_retry_tick = now;
                mqtt_connect_and_sub();
            }
            if (s_mqtt_sock >= 0) {
                mqtt_poll_rx();
                if (s_mqtt_sock >= 0 && (now - s_mqtt_ping_tick) >= pdMS_TO_TICKS(25000)) {
                    s_mqtt_ping_tick = now;
                    const uint8_t ping[2] = { 0xC0, 0x00 };
                    if (!s_tx_mux || xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(200)) == pdTRUE) {
                        if (s_mqtt_sock >= 0 && send(s_mqtt_sock, ping, 2, 0) < 0) mqtt_close();
                        if (s_tx_mux) xSemaphoreGive(s_tx_mux);
                    }
                }
            }
        } else if (s_mqtt_sock >= 0) {
            if (!s_tx_mux || xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(200)) == pdTRUE) {
                mqtt_close();
                if (s_tx_mux) xSemaphoreGive(s_tx_mux);
            }
        }
    }
}

void udp_rx_start(void)
{
    if (!s_tx_mux) s_tx_mux = xSemaphoreCreateMutex();
    xTaskCreate(udp_rx_task, "udp_rx", 6144, NULL, 5, NULL);
}
