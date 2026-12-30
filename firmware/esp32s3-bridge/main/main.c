// MuseNX2 — SPDX-License-Identifier: MIT
// The bridge of docs/BLUETOOTH.md in an ESP32-S3: Bluetooth LE for the phone, Wi-Fi to the console. It announces Muse Link
// setup's service with the console's name and passes the bytes of its two characteristics. The pairing runs in the
// console; the tokens go through here encrypted, and nothing is kept. Same messages as tools/ble_bridge.py.
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "lwip/sockets.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#define PORT 39520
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

static char s_wifi[33], s_password[65], s_console[16];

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

static void serve(void) {
    static uint8_t data[MOST];
    uint8_t head[3];
    put('H', "MNX2BRIDGE1", 11);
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
        } else if (head[0] == 'X' && s_phone != BLE_HS_CONN_HANDLE_NONE) {
            vTaskDelay(pdMS_TO_TICKS(300));  // what was sent gets there first
            ble_gap_terminate(s_phone, BLE_ERR_REM_USER_CONN_TERM);
        }
    }
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && (id == WIFI_EVENT_STA_START || id == WIFI_EVENT_STA_DISCONNECTED)) {
        xEventGroupClearBits(s_ready, WIFI);
        esp_wifi_connect();
    }
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) xEventGroupSetBits(s_ready, WIFI);
}

// What it needs to know, kept in the board: asked over USB the first time, or when Enter is pressed as it starts.
static void ask(const char *what, char *out, size_t size, bool secret) {
    size_t n = 0;
    if (out[0]) printf("%s [%s]: ", what, secret ? "the same" : out);
    else printf("%s: ", what);
    fflush(stdout);
    char typed[65];
    for (;;) {
        char c;
        if (usb_serial_jtag_read_bytes(&c, 1, portMAX_DELAY) != 1) continue;
        if (c == '\r' || c == '\n') break;
        if ((c == 8 || c == 127) && n) n--, printf("\b \b");
        else if (c >= ' ' && n + 1 < size) typed[n++] = c, putchar(secret ? '*' : c);
        fflush(stdout);
    }
    printf("\n");
    if (n) memcpy(out, typed, n), out[n] = 0;
}

static void settings(void) {
    usb_serial_jtag_driver_config_t usb = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb));
    usb_serial_jtag_vfs_use_driver();
    strlcpy(s_wifi, CONFIG_BRIDGE_WIFI_SSID, sizeof s_wifi);
    strlcpy(s_password, CONFIG_BRIDGE_WIFI_PASSWORD, sizeof s_password);
    strlcpy(s_console, CONFIG_BRIDGE_CONSOLE, sizeof s_console);
    nvs_handle_t nvs;
    ESP_ERROR_CHECK(nvs_open("bridge", NVS_READWRITE, &nvs));
    size_t n = sizeof s_wifi;
    nvs_get_str(nvs, "wifi", s_wifi, &n);
    n = sizeof s_password;
    nvs_get_str(nvs, "password", s_password, &n);
    n = sizeof s_console;
    nvs_get_str(nvs, "console", s_console, &n);
    char c = 0;
    if (s_wifi[0] && s_console[0]) {
        printf("\nMuseNX2 bridge. Press Enter in 4 seconds to change the Wi-Fi or the console.\n");
        usb_serial_jtag_read_bytes(&c, 1, pdMS_TO_TICKS(4000));
        if (c != '\r' && c != '\n') return nvs_close(nvs);
    }
    printf("\nMuseNX2 bridge. Enter keeps what is in brackets.\n");
    do ask("Wi-Fi name (2.4 GHz)", s_wifi, sizeof s_wifi, false);
    while (!s_wifi[0]);
    ask("Wi-Fi password", s_password, sizeof s_password, true);
    do ask("The console's IP address, as MuseNX2 shows it", s_console, sizeof s_console, false);
    while (inet_addr(s_console) == INADDR_NONE);
    nvs_set_str(nvs, "wifi", s_wifi);
    nvs_set_str(nvs, "password", s_password);
    nvs_set_str(nvs, "console", s_console);
    ESP_ERROR_CHECK(nvs_commit(nvs));
    nvs_close(nvs);
}

void app_main(void) {
    s_ready = xEventGroupCreate();
    s_lock = xSemaphoreCreateMutex();
    if (nvs_flash_init() != ESP_OK) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }
    settings();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL));
    wifi_config_t wifi = {0};
    memcpy(wifi.sta.ssid, s_wifi, strlen(s_wifi));  // 32 bytes with no zero are right too
    memcpy(wifi.sta.password, s_password, strlen(s_password));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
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

    struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(PORT), .sin_addr.s_addr = inet_addr(s_console)};
    for (;;) {
        xEventGroupWaitBits(s_ready, WIFI | BLE, pdFALSE, pdTRUE, portMAX_DELAY);
        const int s = socket(AF_INET, SOCK_STREAM, 0);
        if (s >= 0 && connect(s, (struct sockaddr *)&to, sizeof to) == 0) {
            const int on = 1;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_socket = s;
            xSemaphoreGive(s_lock);
            ESP_LOGI(TAG, "console connected");
            serve();
            ESP_LOGI(TAG, "the console has closed the pairing");
            s_announce = false;
            ble_gap_adv_stop();
            if (s_phone != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(s_phone, BLE_ERR_REM_USER_CONN_TERM);
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_socket = -1;
            xSemaphoreGive(s_lock);
        } else {
            ESP_LOGI(TAG, "in MuseNX2: Muse > Pair");
        }
        if (s >= 0) close(s);
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}
