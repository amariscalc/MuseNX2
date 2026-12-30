// MuseNX2 — SPDX-License-Identifier: MIT
//
// The settings: which Wi-Fi, and the code that the console knows the board by. They are asked in a page that the board
// serves in a network of its own, closed with a password that is different in each board and that only the USB port says,
// or over that same port.
#include "setup.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_attr.h"
#include "esp_rom_crc.h"
#include "esp_sleep.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

static const char *TAG = "setup";
char g_wifi[33], g_password[65], g_code[CODE + 1];
static char s_door[13], s_token[17], s_try[33], s_try_password[65], s_name[24];  // s_door: the password of the board's own Wi-Fi
static volatile enum { WAITING, TRYING, TAKEN, DONE, WRONG, MISSING } s_state;
static esp_timer_handle_t s_restart;

// The usual way: the Wi-Fi is never written in the flash. This memory lasts while the board restarts by itself, and is
// lost when it is unplugged. The flash spreads its writes, so what was once there is hard to be sure to delete.
#define MARK 0x4d4e5832
static RTC_NOINIT_ATTR struct {
    uint32_t mark;
    char wifi[33], password[65];
    uint32_t sum;
} s_brief;
static bool s_kept, s_try_keep;
static uint32_t brief_sum(void) { return esp_rom_crc32_le(MARK, (const uint8_t *)s_brief.wifi, sizeof s_brief.wifi + sizeof s_brief.password); }
static void wipe(void *p, size_t n) { for (volatile uint8_t *q = p; n--;) *q++ = 0; }

static void letters(char *out, int n) {
    uint8_t r[32];
    esp_fill_random(r, sizeof r);  // called with true randomness on: see app_main()
    for (int i = 0; i < n; i++) out[i] = LETTERS[r[i] & 31];
    out[n] = 0;
}

static void keep(const char *key, const char *value) {
    nvs_handle_t nvs;
    ESP_ERROR_CHECK(nvs_open("bridge", NVS_READWRITE, &nvs));
    ESP_ERROR_CHECK(value ? nvs_set_str(nvs, key, value) : nvs_set_u8(nvs, "page", 1));
    ESP_ERROR_CHECK(nvs_commit(nvs));
    nvs_close(nvs);
}

// The whole partition is erased, which a deleted key is not, and only the code goes back.
static void clean_flash(void) {
    ESP_ERROR_CHECK(nvs_flash_erase());
    ESP_ERROR_CHECK(nvs_flash_init());
    if (g_code[0]) keep("code", g_code);
}

static void remember(const char *wifi, const char *password, bool kept) {
    wipe(&s_brief, sizeof s_brief);
    clean_flash();
    if (kept) {
        keep("wifi", wifi);
        keep("password", password);
        keep("kept", "1");
        return;
    }
    strcpy(s_brief.wifi, wifi);
    strcpy(s_brief.password, password);
    s_brief.sum = brief_sum();
    s_brief.mark = MARK;
}

bool setup_kept(void) { return s_kept; }

void setup_forget(void) {
    wipe(&s_brief, sizeof s_brief);
    wipe(g_wifi, sizeof g_wifi);
    wipe(g_password, sizeof g_password);
    clean_flash();
    ESP_LOGI(TAG, "the Wi-Fi is forgotten. Press RESET to use the bridge again");
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_deep_sleep_start();  // with nothing to wake it but RESET or the plug
}

static void say(void) {
    printf("\n==== MuseNX2 bridge ====\nBridge code:  %.4s-%.4s-%.4s-%.4s   (type it once in MuseNX2: Muse > Bridge code)\n", g_code, g_code + 4, g_code + 8, g_code + 12);
    if (s_name[0]) printf("Setup Wi-Fi:  %s   password: %s   page: http://192.168.4.1\n", s_name, s_door);
    printf("Its Wi-Fi:    %s\n========================\n", g_wifi[0] ? g_wifi : "(none yet)");
    fflush(stdout);
}

// ---- Over USB ----

static bool ask(const char *what, char *out, size_t size, bool secret) {
    size_t n = 0;
    printf("%s: ", what);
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
    memcpy(out, typed, n);
    out[n] = 0;
    return n != 0;
}

static void usb(void *arg) {
    for (;;) {
        char name[33], password[65];
        say();
        if (!ask("Wi-Fi name, 2.4 GHz (or Enter to see this again)", name, sizeof name, false)) continue;
        ask("Wi-Fi password", password, sizeof password, true);
        char kept[4] = "";
        ask("Remember it in the board after pairing? y/N", kept, sizeof kept, false);
        remember(name, password, kept[0] == 'y' || kept[0] == 'Y' || kept[0] == 's' || kept[0] == 'S');
        wipe(password, sizeof password);
        printf("Done. Restarting.\n");
        vTaskDelay(pdMS_TO_TICKS(300));
        esp_restart();
    }
}

// ---- The page ----

static const char HEAD[] =
    "<!doctype html><html><meta charset=utf-8><meta name=viewport content='width=device-width'><title>MuseNX2</title><style>"
    "body{font:17px system-ui;background:#0a1020;color:#eaf1ff;max-width:26em;margin:2em auto;padding:0 1em}input,select,button{width:100%;box-sizing:border-box;"
    "font:inherit;padding:.7em;margin:.4em 0 1em;border-radius:.8em;border:1px solid #35507c;background:#141d33;color:inherit}button{background:#6ee7c8;color:#04121a;"
    "font-weight:700;border:0}small{color:#9fb0cc}b.c{font-size:1.4em;letter-spacing:.06em}</style><h2>MuseNX2 Bridge</h2>";

static void put(httpd_req_t *r, const char *s) { httpd_resp_send_chunk(r, s, HTTPD_RESP_USE_STRLEN); }
static void put_safe(httpd_req_t *r, const char *s) {  // a network may be called anything
    for (; *s; s++) {
        char t[8];
        snprintf(t, sizeof t, strchr("<>&\"'", *s) ? "&#%d;" : "%c", *s);
        put(r, t);
    }
}

// Only this page and by this address: another page open in the phone cannot talk to the board.
static bool ours(httpd_req_t *r) {
    char host[32] = "";
    httpd_req_get_hdr_value_str(r, "Host", host, sizeof host);
    if (!strcmp(host, "192.168.4.1")) {
        httpd_resp_set_type(r, "text/html; charset=utf-8");
        httpd_resp_set_hdr(r, "Cache-Control", "no-store");
        httpd_resp_set_hdr(r, "Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'");
        return true;
    }
    httpd_resp_set_status(r, "302 Found");  // what a phone asks to know whether there is a page to sign in
    httpd_resp_set_hdr(r, "Location", "http://192.168.4.1/");
    httpd_resp_send(r, NULL, 0);
    return false;
}

static esp_err_t page(httpd_req_t *r) {
    if (!ours(r)) return ESP_OK;
    const bool busy = s_state == TRYING || s_state == TAKEN;
    if (busy) httpd_resp_set_hdr(r, "Refresh", "3");
    put(r, HEAD);
    if (busy) {
        put(r, "<p>Conectando… / Connecting…</p><small>Si el teléfono pierde esta red, vuelve a entrar en ella. / If the phone leaves this network, join it again.</small>");
        return httpd_resp_send_chunk(r, NULL, 0);
    }
    if (s_state == DONE) {
        char code[24];
        snprintf(code, sizeof code, "%.4s-%.4s-%.4s-%.4s", g_code, g_code + 4, g_code + 8, g_code + 12);
        put(r, "<p>Conectado. / Connected.</p><p>Código del puente / Bridge code:<br><b class=c>");
        put(r, code);
        put(r, "</b></p><p>Escríbelo una vez en MuseNX2: Muse › Código del puente.<br>Type it once in MuseNX2: Muse › Bridge code.</p><small>La placa se reinicia en un minuto. / The board restarts in a minute.</small>");
        return httpd_resp_send_chunk(r, NULL, 0);
    }
    if (s_state == WRONG) put(r, "<p>La red ha rechazado la contraseña. / The network refused the password.</p>");
    if (s_state == MISSING) put(r, "<p>No se encuentra esa red (¿es de 2,4 GHz?). / That network is not there (is it 2.4 GHz?).</p>");
    put(r, "<form method=post action=/save><label>Wi-Fi (2,4 GHz)<input name=wifi maxlength=32 required list=l autocapitalize=off autocomplete=off></label><datalist id=l>");
    static wifi_ap_record_t found[16];
    uint16_t n = 16;
    if (esp_wifi_scan_start(NULL, true) != ESP_OK || esp_wifi_scan_get_ap_records(&n, found) != ESP_OK) n = 0;
    for (int i = 0; i < n; i++)
        if (found[i].ssid[0]) put(r, "<option value=\""), put_safe(r, (char *)found[i].ssid), put(r, "\">");
    put(r, "</datalist><label>Contraseña / Password<input name=password type=password maxlength=63></label><label style='display:flex;gap:.6em;align-items:start'><input type=checkbox name=keep value=1 style='width:auto;margin:.3em 0'><small>Recordar esta red en la placa. Sin marcar, la olvida al emparejar o al desenchufarla. / Remember this network in the board. If not, it forgets it once paired or unplugged.</small></label><input type=hidden name=t value=");
    put(r, s_token);
    put(r, "><button>Guardar / Save</button></form>");
    return httpd_resp_send_chunk(r, NULL, 0);
}

static bool field(const char *body, const char *name, char *out, size_t size) {
    char raw[200];
    if (httpd_query_key_value(body, name, raw, sizeof raw) != ESP_OK) return false;
    size_t n = 0;
    for (const char *p = raw; *p; p++) {
        char c = *p == '+' ? ' ' : *p;
        if (c == '%' && isxdigit((int)p[1]) && isxdigit((int)p[2])) {
            const char two[3] = {p[1], p[2], 0};
            c = (char)strtol(two, NULL, 16);
            p += 2;
        }
        if (!c || n + 1 >= size) return false;
        out[n++] = c;
    }
    out[n] = 0;
    return true;
}

static esp_err_t save(httpd_req_t *r) {
    if (!ours(r)) return ESP_OK;
    char body[512], token[20] = "";
    size_t n = 0;
    while (n < r->content_len && r->content_len < sizeof body) {
        const int got = httpd_req_recv(r, body + n, r->content_len - n);
        if (got <= 0) return ESP_FAIL;
        n += got;
    }
    body[n] = 0;
    char name[33] = "", password[65] = "";
    if (s_state == TRYING || s_state == TAKEN || s_state == DONE || !n || !field(body, "t", token, sizeof token) || strcmp(token, s_token) || !field(body, "wifi", name, sizeof name) || !name[0] ||
        !field(body, "password", password, sizeof password))
        return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "?");
    char kept[4] = "";
    s_try_keep = field(body, "keep", kept, sizeof kept) && kept[0] == '1';
    strcpy(s_try, name);
    strcpy(s_try_password, password);
    wipe(body, sizeof body);
    wipe(password, sizeof password);
    wifi_config_t c = {0};
    memcpy(c.sta.ssid, s_try, strlen(s_try));
    memcpy(c.sta.password, s_try_password, strlen(s_try_password));
    s_state = TRYING;
    esp_wifi_disconnect();
    if (esp_wifi_set_config(WIFI_IF_STA, &c) != ESP_OK || esp_wifi_connect() != ESP_OK) s_state = MISSING;
    httpd_resp_set_status(r, "303 See Other");
    httpd_resp_set_hdr(r, "Location", "/");
    return httpd_resp_send(r, NULL, 0);
}

static void restart(void *arg) { esp_restart(); }

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED && s_state == TRYING) {
        const uint8_t why = ((wifi_event_sta_disconnected_t *)data)->reason;
        if (why == WIFI_REASON_ASSOC_LEAVE) return;  // our own, before trying
        s_state = why == WIFI_REASON_NO_AP_FOUND ? MISSING : WRONG;
        ESP_LOGW(TAG, "that network did not take us: reason %d", why);
    }
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP && s_state == TRYING) {
        s_state = TAKEN;  // setup_page() keeps it: this task has little stack
    }
}

void setup_page(void) {
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP));
    snprintf(s_name, sizeof s_name, "MuseNX2-Bridge-%02X%02X", mac[4], mac[5]);
    esp_netif_create_default_wifi_ap();
    const esp_timer_create_args_t t = {.callback = restart, .name = "restart"};
    ESP_ERROR_CHECK(esp_timer_create(&t, &s_restart));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    wifi_config_t ap = {.ap = {.authmode = WIFI_AUTH_WPA2_PSK, .max_connection = 2, .channel = 1, .pmf_cfg = {.required = false}}};
    ap.ap.ssid_len = strlen(s_name);
    memcpy(ap.ap.ssid, s_name, ap.ap.ssid_len);
    memcpy(ap.ap.password, s_door, strlen(s_door));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    ESP_ERROR_CHECK(esp_wifi_start());
    httpd_config_t h = HTTPD_DEFAULT_CONFIG();
    h.uri_match_fn = httpd_uri_match_wildcard;
    h.stack_size = 8192;
    httpd_handle_t server;
    ESP_ERROR_CHECK(httpd_start(&server, &h));
    const httpd_uri_t post = {.uri = "/save", .method = HTTP_POST, .handler = save}, get = {.uri = "/*", .method = HTTP_GET, .handler = page};
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &post));
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &get));
    xTaskCreate(usb, "usb", 4096, NULL, 3, NULL);
    for (;; vTaskDelay(pdMS_TO_TICKS(100))) {
        if (s_state != TAKEN) continue;
        remember(s_try, s_try_password, s_try_keep);
        wipe(s_try_password, sizeof s_try_password);
        ESP_LOGI(TAG, "the Wi-Fi works%s", s_try_keep ? "" : ", and it is only in memory");
        esp_timer_start_once(s_restart, 60 * 1000000LL);  // time to read the code
        s_state = DONE;
    }
}

// ---- Kept in the board ----

static void button(void *arg) {
    for (int held = 0;; vTaskDelay(pdMS_TO_TICKS(100))) {
        if (gpio_get_level(GPIO_NUM_0) == 0) {
            if (++held == 80) {
                ESP_LOGW(TAG, "factory reset");
                wipe(&s_brief, sizeof s_brief);
                nvs_flash_erase();
                esp_restart();
            }
            if (held == 20) ESP_LOGW(TAG, "let go for the setup page, or go on to erase everything");
        } else {
            if (held >= 20) keep("page", NULL), esp_restart();
            held = 0;
        }
    }
}
void setup_button(void) {
    const gpio_config_t c = {.pin_bit_mask = 1, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    ESP_ERROR_CHECK(gpio_config(&c));
    xTaskCreate(button, "button", 3072, NULL, 2, NULL);
}

static bool s_wanted;
bool setup_wanted(void) { return s_wanted; }

void setup_load(void) {
    usb_serial_jtag_driver_config_t port = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&port));
    usb_serial_jtag_vfs_use_driver();
    letters(s_door, 12);
    letters(s_token, 16);
    nvs_handle_t nvs;
    ESP_ERROR_CHECK(nvs_open("bridge", NVS_READWRITE, &nvs));
    size_t n = sizeof g_wifi;
    nvs_get_str(nvs, "wifi", g_wifi, &n);
    n = sizeof g_password;
    nvs_get_str(nvs, "password", g_password, &n);
    char kept[4] = "";
    n = sizeof kept;
    s_kept = nvs_get_str(nvs, "kept", kept, &n) == ESP_OK;  // what 0.5.0 left has no such mark: it goes after pairing
    if (s_brief.mark == MARK && s_brief.sum == brief_sum() && s_brief.wifi[0]) {
        memcpy(g_wifi, s_brief.wifi, sizeof g_wifi);
        memcpy(g_password, s_brief.password, sizeof g_password);
        s_kept = false;
    } else {
        wipe(&s_brief, sizeof s_brief);
    }
    n = sizeof g_code;
    if (nvs_get_str(nvs, "code", g_code, &n) != ESP_OK || strlen(g_code) != CODE) {
        letters(g_code, CODE);
        ESP_ERROR_CHECK(nvs_set_str(nvs, "code", g_code));
    }
    uint8_t asked = 0;
    nvs_get_u8(nvs, "page", &asked);
    if (asked) nvs_erase_key(nvs, "page");
    ESP_ERROR_CHECK(nvs_commit(nvs));
    nvs_close(nvs);
    s_wanted = asked || !g_wifi[0];
    if (s_wanted) return;
    char c = 0;
    printf("\nMuseNX2 bridge. Press Enter in 4 seconds to see its code or change the Wi-Fi.\n");
    usb_serial_jtag_read_bytes(&c, 1, pdMS_TO_TICKS(4000));
    s_wanted = c == '\r' || c == '\n';
}
