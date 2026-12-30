// MuseNX2 — SPDX-License-Identifier: MIT
// The bridge of docs/BLUETOOTH.md in an ESP32-S3: Bluetooth LE for the phone, Wi-Fi to the console. It announces Muse Link
// setup's service with the console's name and passes the bytes of its two characteristics. The pairing runs in the
// console; the tokens go through here encrypted, and nothing is kept. Same messages as tools/ble_bridge.py.
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "bootloader_random.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "lwip/sockets.h"
#include "mbedtls/md.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "setup.h"

#define FIND 39521
#define BRIEF (30 * 60)  // seconds that a Wi-Fi that is not to be remembered may last
#define MOST 1024
static const char *TAG = "bridge";

// 7fdd3d1c-38ea-46cf-8b46-314ecf5f240c, and its RX and TX (muse-gadget-sdk, ble_server.py), the last byte first.
static const ble_uuid128_t SERVICE = BLE_UUID128_INIT(0x0c, 0x24, 0x5f, 0xcf, 0x4e, 0x31, 0x46, 0x8b, 0xcf, 0x46, 0xea, 0x38, 0x1c, 0x3d, 0xdd, 0x7f);
static const ble_uuid128_t RX = BLE_UUID128_INIT(0x01, 0x9b, 0x8f, 0x5e, 0x2d, 0x3c, 0xf0, 0xa1, 0x6e, 0x4a, 0xa2, 0x28, 0x29, 0x30, 0x59, 0x4d);
static const ble_uuid128_t TX = BLE_UUID128_INIT(0x6c, 0x5b, 0x4a, 0x3f, 0x2e, 0x1d, 0x0a, 0x8f, 0x9c, 0x4e, 0x2b, 0x7b, 0xca, 0xc4, 0x5d, 0xd7);

static EventGroupHandle_t s_ready;
#define WIFI BIT0
#define BLE BIT1
static SemaphoreHandle_t s_lock;
static int s_socket = -1;
static volatile uint16_t s_phone = BLE_HS_CONN_HANDLE_NONE;
static volatile bool s_announce;
static uint16_t s_tx;
static uint8_t s_address;
static char s_name[30];

static volatile bool s_done;    // the console has said that it is paired
static volatile bool s_proved;  // the console has shown that it has the code

static void announce(void);

// ---- To the console ----

static bool all(const uint8_t *data, size_t size) {
    while (size) {
        const int n = send(s_socket, data, size, 0);
        if (n <= 0) return false;
        data += n;
        size -= n;
    }
    return true;
}

static void put(char type, const void *data, uint16_t size) {
    const uint8_t head[3] = {type, size & 255, size >> 8};
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_socket >= 0 && !(all(head, 3) && all(data, size))) shutdown(s_socket, SHUT_RDWR);  // the reader sees it
    xSemaphoreGive(s_lock);
}

static void put_mtu(char type, uint16_t connection) {
    const uint16_t mtu = ble_att_mtu(connection);
    const uint8_t two[2] = {mtu & 255, mtu >> 8};
    put(type, two, 2);
}

// ---- The phone ----

static int access_chr(uint16_t connection, uint16_t attribute, struct ble_gatt_access_ctxt *c, void *arg) {
    if (c->op == BLE_GATT_ACCESS_OP_READ_CHR) return 0;  // TX is read empty, as Meta's server answers before it has said anything
    if (c->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    static uint8_t data[MOST];  // one phone, and NimBLE calls from one task
    uint16_t size = 0;
    if (ble_hs_mbuf_to_flat(c->om, data, sizeof data, &size)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    put('W', data, size);
    return 0;
}

static const struct ble_gatt_svc_def SERVICES[] = {
    {.type = BLE_GATT_SVC_TYPE_PRIMARY,
     .uuid = &SERVICE.u,
     .characteristics = (struct ble_gatt_chr_def[]){{.uuid = &RX.u, .access_cb = access_chr, .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP},
                                                    {.uuid = &TX.u, .access_cb = access_chr, .val_handle = &s_tx, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY},
                                                    {0}}},
    {0}};

static int on_gap(struct ble_gap_event *e, void *arg) {
    switch (e->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (e->connect.status) {
                announce();
                break;
            }
            s_phone = e->connect.conn_handle;
            put_mtu('C', s_phone);
            ESP_LOGI(TAG, "phone connected");
            break;
        case BLE_GAP_EVENT_MTU: put_mtu('M', e->mtu.conn_handle); break;
        case BLE_GAP_EVENT_DISCONNECT:
            s_phone = BLE_HS_CONN_HANDLE_NONE;
            put('D', NULL, 0);
            ESP_LOGI(TAG, "phone gone");
            announce();
            break;
        case BLE_GAP_EVENT_ADV_COMPLETE: announce(); break;
        default: break;
    }
    return 0;
}

static void announce(void) {
    if (!s_announce || ble_gap_adv_active() || s_phone != BLE_HS_CONN_HANDLE_NONE) return;
    struct ble_hs_adv_fields f = {.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP, .uuids128 = &SERVICE, .num_uuids128 = 1, .uuids128_is_complete = 1};
    struct ble_hs_adv_fields more = {.name = (const uint8_t *)s_name, .name_len = strlen(s_name), .name_is_complete = 1};
    struct ble_gap_adv_params p = {.conn_mode = BLE_GAP_CONN_MODE_UND, .disc_mode = BLE_GAP_DISC_MODE_GEN};
    int rc = ble_gap_adv_set_fields(&f);
    if (!rc) rc = ble_gap_adv_rsp_set_fields(&more);
    if (!rc) rc = ble_gap_adv_start(s_address, NULL, BLE_HS_FOREVER, &p, on_gap, NULL);
    if (rc) ESP_LOGE(TAG, "announcing: %d", rc);
}

static void on_sync(void) {
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_address);
    xEventGroupSetBits(s_ready, BLE);
}

static void host_task(void *arg) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void notify(const uint8_t *data, uint16_t size) {
    for (int i = 0; i < 100 && s_phone != BLE_HS_CONN_HANDLE_NONE; i++) {  // the queue of the radio may be full for a moment
        struct os_mbuf *m = ble_hs_mbuf_from_flat(data, size);
        if (m && ble_gatts_notify_custom(s_phone, s_tx, m) == 0) return;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

// ---- The console ----

static bool exactly(uint8_t *data, size_t size) {
    while (size) {
        const int n = recv(s_socket, data, size, 0);
        if (n <= 0) return false;
        data += n;
        size -= n;
    }
    return true;
}

// The console asks for whoever has its code, with a broadcast; see source/muse/setup_radio.h.
static void prove(const char *who, const uint8_t *a, size_t an, const uint8_t *b, size_t bn, uint8_t out[32]) {
    char seed[18 + CODE + 1];
    uint8_t key[32], m[64];
    const size_t w = strlen(who);
    snprintf(seed, sizeof seed, "MuseNX2 bridge v2|%s", g_code);
    const mbedtls_md_info_t *sha = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    mbedtls_md(sha, (uint8_t *)seed, strlen(seed), key);
    memcpy(m, who, w);
    memcpy(m + w, a, an);
    memcpy(m + w + an, b, bn);
    mbedtls_md_hmac(sha, key, 32, m, w + an + bn, out);
}

static bool same(const uint8_t *a, const uint8_t *b) {
    uint8_t d = 0;
    for (int i = 0; i < 32; i++) d |= a[i] ^ b[i];
    return !d;
}

static bool find(struct sockaddr_in *console, uint8_t theirs[16]) {
    static int u = -1;
    if (u < 0) {
        const struct sockaddr_in me = {.sin_family = AF_INET, .sin_port = htons(FIND)};
        const struct timeval wait = {.tv_sec = 1};
        u = socket(AF_INET, SOCK_DGRAM, 0);
        ESP_ERROR_CHECK(u >= 0 && bind(u, (const struct sockaddr *)&me, sizeof me) == 0 ? ESP_OK : ESP_FAIL);
        setsockopt(u, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    }
    uint8_t m[80], proof[32];
    socklen_t size = sizeof *console;
    if (recvfrom(u, m, sizeof m, 0, (struct sockaddr *)console, &size) != 59 || memcmp(m, "MNX2FIND2", 9)) return false;
    prove("find", m + 9, 16, m + 25, 2, proof);
    if (!same(proof, m + 27)) return false;
    memcpy(theirs, m + 9, 16);
    console->sin_port = htons(m[25] | m[26] << 8);
    return true;
}

static bool greet(const uint8_t theirs[16]) {
    uint8_t hello[11 + 16 + 32] = "MNX2BRIDGE2", head[3], got[32], proof[32];
    esp_fill_random(hello + 11, 16);
    prove("bridge", theirs, 16, hello + 11, 16, hello + 27);
    put('H', hello, sizeof hello);
    if (!exactly(head, 3) || head[0] != 'K' || head[1] != 32 || head[2] || !exactly(got, 32)) return false;
    prove("console", hello + 11, 16, theirs, 16, proof);
    return same(got, proof);
}

static void tell(void *arg) {
    int8_t signal = 0;
    char line[80];
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) signal = ap.rssi;
    snprintf(line, sizeof line, "%s|%d|%lld|%lu|%s", esp_app_get_description()->version, signal, esp_timer_get_time() / 1000000, (unsigned long)esp_get_free_heap_size(), setup_kept() ? "kept" : "brief");
    put('S', line, strlen(line));
}

static void serve(void) {
    static uint8_t data[MOST];
    uint8_t head[3];
    while (exactly(head, 3)) {
        const uint16_t size = head[1] | head[2] << 8;
        if (size > MOST || !exactly(data, size)) break;
        if (head[0] == 'A' && size && size < sizeof s_name) {
            memcpy(s_name, data, size);
            s_name[size] = 0;
            ble_svc_gap_device_name_set(s_name);
            s_announce = true;
            announce();
            ESP_LOGI(TAG, "announcing %s: in the Muse app, Settings > Devices", s_name);
        } else if (head[0] == 'N') {
            notify(data, size);
        } else if (head[0] == 'P') {  // paired: nobody needs this board now
            s_done = true;
            ESP_LOGI(TAG, "paired");
        } else if (head[0] == 'X' && s_phone != BLE_HS_CONN_HANDLE_NONE) {
            vTaskDelay(pdMS_TO_TICKS(300));  // what was sent gets there first
            ble_gap_terminate(s_phone, BLE_ERR_REM_USER_CONN_TERM);
        }
    }
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && (id == WIFI_EVENT_STA_START || id == WIFI_EVENT_STA_DISCONNECTED)) {
        xEventGroupClearBits(s_ready, WIFI);
        if (data && id == WIFI_EVENT_STA_DISCONNECTED) {
            ESP_LOGW(TAG, "no Wi-Fi, reason %d. Hold BOOT two seconds to choose another", ((wifi_event_sta_disconnected_t *)data)->reason);
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        esp_wifi_connect();
    }
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) xEventGroupSetBits(s_ready, WIFI);
}

static void status(void *arg) {
    int after = 0;
    for (;; vTaskDelay(pdMS_TO_TICKS(1000))) {
        const int64_t on = esp_timer_get_time() / 1000000;
        if (s_proved && on % 5 == 0) tell(NULL);
        if (s_done) after++;
        // Paired: the last words get to the phone first. Or half an hour with nobody: it was forgotten in the plug.
        if (!setup_kept() && (after >= 8 || (on > BRIEF && !s_proved))) setup_forget();
    }
}

void app_main(void) {
    s_ready = xEventGroupCreate();
    s_lock = xSemaphoreCreateMutex();
    esp_err_t opened = nvs_flash_init();
    if (opened == ESP_ERR_NVS_NO_FREE_PAGES || opened == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        opened = nvs_flash_init();
    }
    ESP_ERROR_CHECK(opened);
    bootloader_random_enable();  // the code is a secret: true randomness, before the radio gives it
    setup_load();
    bootloader_random_disable();
    setup_button();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = false;  // the driver writes nothing of its own in the flash
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    if (setup_wanted()) setup_page();  // it does not come back
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL));
    wifi_config_t wifi = {0};
    memcpy(wifi.sta.ssid, g_wifi, strlen(g_wifi));  // 32 bytes with no zero are right too
    memcpy(wifi.sta.password, g_password, strlen(g_password));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = on_sync;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ESP_ERROR_CHECK(ble_gatts_count_cfg(SERVICES));
    ESP_ERROR_CHECK(ble_gatts_add_svcs(SERVICES));
    nimble_port_freertos_init(host_task);
    xTaskCreate(status, "status", 4096, NULL, 2, NULL);

    for (;;) {
        struct sockaddr_in to;
        uint8_t theirs[16];
        xEventGroupWaitBits(s_ready, WIFI | BLE, pdFALSE, pdTRUE, portMAX_DELAY);
        if (!find(&to, theirs)) continue;
        const int s = socket(AF_INET, SOCK_STREAM, 0);
        if (s >= 0 && connect(s, (struct sockaddr *)&to, sizeof to) == 0) {
            const int on = 1;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
            setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on);  // a console that goes to sleep says nothing
            const int idle = 10, every = 5, times = 3;
            setsockopt(s, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle);
            setsockopt(s, IPPROTO_TCP, TCP_KEEPINTVL, &every, sizeof every);
            setsockopt(s, IPPROTO_TCP, TCP_KEEPCNT, &times, sizeof times);
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_socket = s;
            xSemaphoreGive(s_lock);
            if (greet(theirs)) {
                ESP_LOGI(TAG, "console connected");
                s_proved = true;
                tell(NULL);
                serve();
                s_proved = false;
                ESP_LOGI(TAG, "the console has closed the pairing");
            } else {
                ESP_LOGW(TAG, "it did not prove that it has the code");
            }
            s_announce = false;
            ble_gap_adv_stop();
            if (s_phone != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(s_phone, BLE_ERR_REM_USER_CONN_TERM);
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_socket = -1;
            xSemaphoreGive(s_lock);
        }
        if (s >= 0) close(s);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
