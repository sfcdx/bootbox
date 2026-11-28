/*
 * HTTP on port 80: GRUB interface, web UI and a small API (docs/en/api.md). No login: the box belongs in the
 * home network, never on the internet. Every call for a PC takes "pc" (number from 0) in the JSON or as ?pc=,
 * without it the first PC.
 *
 *   GET  /boot.cfg[?mac=..]       GRUB fetches the choice; the box knows the PC by MAC (parameter or ARP) or IP
 *   GET  /gebootet/<os>[?mac=..]  GRUB reports what it starts
 *   GET  /grub.cfg?pc=0           ready grub.cfg for this PC (setup)
 *   GET  /api/status?pc=0         state (JSON): box, pcs, state (the chosen PC), systems
 *   GET  /api/log                 log (JSON, newest first)
 *   GET  /setup                   setup assistant; in the access point the probe addresses redirect here
 *   POST /api/setup/start         access point on (assistant again)
 *   POST /api/setup/done          access point off
 *   POST /api/factory-reset       factory state (settings, PCs, Wi-Fi), restart
 *   GET  /api/templates           built-in system templates
 *   GET  /api/logos               built-in and uploaded logos
 *   POST /api/logo                raw data: images 20/44/56 px RGB565A8, then PNG  ->  {"logo":"custom3"}
 *   GET  /logo/<name>.png         logo for the web UI
 *   POST /api/start               {"os":"bazzite","immediate":false,"pc":0}
 *   POST /api/cancel              {"pc":0}
 *   POST /api/queue               {"queue":["omarchy","bazzite"],"pc":0}
 *   POST /api/queue/insert        {"os":"windows","position":1,"pc":0}   (without position at the end)
 *   POST /api/systems             {"pc":0,"systems":[{"id","name","logo","color","efi"}],"default":"windows"}
 *   POST /api/pcs/add             {"name":"Workbench","hidden":false}  ->  {"pc":1}
 *   POST /api/pcs/remove          {"pc":1}
 *   POST /api/pcs/learn           {"pc":1}  (the next unknown GRUB gives its MAC; -1 stops)
 *   POST /api/pcs/update          {"name":"Gaming PC","mac":"aa:bb:..","ip":"192.168.1.20","hidden":false,"pc":0}
 *   POST /mcp                     MCP server (mcp.c)
 *   POST /api/settings            {"default":"windows","brightness":70,"language":"en",...,"pc":0}
 *   POST /api/wifi                {"ssid":"..","password":".."}
 *   GET  /api/wifi/networks
 *   POST /api/ota                 raw firmware image (.bin)
 *   POST /api/restart
 *   GET  /api/screen              screenshot (BMP)
 *   POST /api/debug/tap           {"x":80,"y":120,"ms":80} or with "x2","y2" to drag
 *   POST /api/debug/fault         {"kind":"silence|slow|error|off","seconds":60,"ms":3000}
 *
 * The 0.x (German) paths and request keys still work until 1.1 (legacy section below, bb_legacy_key).
 * Errors answer {"ok":false,"error":"..."}.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include <stdio.h>
#include <string.h>

#include "bootbox.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#if CONFIG_BOOTBOX_DISPLAY
#include "lvgl.h"
#endif
#include "esp_netif.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/sockets.h"
#include "lwip/tcp.h"
#include "lwip/ip4_addr.h"
#include <stdlib.h>

static const char *TAG = "web";

extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[] asm("_binary_index_html_end");
extern const uint8_t setup_html_start[] asm("_binary_setup_html_start");
extern const uint8_t setup_html_end[] asm("_binary_setup_html_end");
extern const uint8_t worksans_start[] asm("_binary_worksans_woff2_start");
extern const uint8_t worksans_end[] asm("_binary_worksans_woff2_end");

/* ------------------------------------------------------------ Legacy names from 0.x (read only) */

/* Paths of 0.x: registered as undocumented aliases of the new paths (same handler) until 1.1 */
static const char *const LEGACY_PATHS[][2] = {
    {"/api/start", "/api/starten"},
    {"/api/cancel", "/api/abbrechen"},
    {"/api/queue", "/api/warteschlange"},
    {"/api/queue/insert", "/api/warteschlange/neu"},
    {"/api/settings", "/api/einstellungen"},
    {"/api/systems", "/api/systeme"},
    {"/api/templates", "/api/vorlagen"},
    {"/api/pcs/update", "/api/geraet"},
    {"/api/pcs/add", "/api/pcs/neu"},
    {"/api/pcs/remove", "/api/pcs/entfernen"},
    {"/api/pcs/learn", "/api/pcs/lernen"},
    {"/setup", "/einrichtung"},
    {"/api/setup/start", "/api/einrichtung/starten"},
    {"/api/setup/done", "/api/einrichtung/fertig"},
    {"/api/factory-reset", "/api/zuruecksetzen"},
    {"/api/wifi", "/api/wlan"},
    {"/api/wifi/networks", "/api/wlan/netze"},
    {"/api/restart", "/api/neustart"},
    {"/api/screen", "/api/bildschirm"},
    {"/api/debug/tap", "/api/diagnose/tippen"},
    {"/api/debug/fault", "/api/diagnose/stoerung"},
};

/* Values of "kind" for /api/debug/fault: new, 0.x */
static const char *const LEGACY_FAULT_KINDS[][2] = {
    {"silence", "funkstille"},
    {"slow", "langsam"},
    {"error", "fehler"},
    {"off", "aus"},
};

/* Field of a request: the new key first, then its 0.x name */
static cJSON *req(const cJSON *j, const char *key)
{
    if (!j) return NULL;
    cJSON *v = cJSON_GetObjectItem(j, key);
    if (v) return v;
    const char *old = bb_legacy_key(key);
    return old ? cJSON_GetObjectItem(j, old) : NULL;
}

/* ------------------------------------------------------------ Helpers */

static void client_ip(httpd_req_t *r, char *buf, size_t n)
{
    buf[0] = 0;
    int fd = httpd_req_to_sockfd(r);
    struct sockaddr_in6 a;
    socklen_t l = sizeof a;
    if (getpeername(fd, (struct sockaddr *)&a, &l) == 0) {
        if (a.sin6_family == AF_INET) {
            inet_ntop(AF_INET, &((struct sockaddr_in *)&a)->sin_addr, buf, n);
        } else {
            /* IPv4 mapped as IPv6 */
            inet_ntop(AF_INET, &a.sin6_addr.un.u32_addr[3], buf, n);
        }
    }
}

static esp_err_t send_json(httpd_req_t *r, const char *j)
{
    httpd_resp_set_type(r, "application/json; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_sendstr(r, j);
}

static esp_err_t ok(httpd_req_t *r) { return send_json(r, "{\"ok\":true}"); }

static esp_err_t error(httpd_req_t *r, const char *t)
{
    httpd_resp_set_status(r, "400 Bad Request");
    char e[200], b[240];
    bb_json_text(e, sizeof e, t);
    snprintf(b, sizeof b, "{\"ok\":false,\"error\":\"%s\"}", e);
    return send_json(r, b);
}

static cJSON *body(httpd_req_t *r)
{
    if (r->content_len <= 0 || r->content_len > 4096) return NULL;
    char *b = calloc(1, (size_t)r->content_len + 1);
    if (!b) return NULL;
    int got = 0;
    while (got < r->content_len) {
        int k = httpd_req_recv(r, b + got, (size_t)(r->content_len - got));
        if (k <= 0) {
            free(b);
            return NULL;
        }
        got += k;
    }
    cJSON *j = cJSON_Parse(b);
    free(b);
    return j;
}

static bb_os_t os_of(const cJSON *j, int pc, const char *key)
{
    const cJSON *o = req(j, key);
    return cJSON_IsString(o) ? bb_os_from_id(&g_core, pc, o->valuestring) : BB_OS_NONE;
}

/* Value of a parameter from the URL (?pc=1&mac=..) */
static bool param(httpd_req_t *r, const char *name, char *val, size_t n)
{
    char q[160];
    val[0] = 0;
    if (httpd_req_get_url_query_str(r, q, sizeof q) != ESP_OK) return false;
    return httpd_query_key_value(q, name, val, n) == ESP_OK;
}

/* PC from the JSON field "pc" or ?pc=, otherwise the first. -1: does not exist. */
static int pc_of(httpd_req_t *r, const cJSON *j)
{
    int pc = 0;
    const cJSON *o = j ? cJSON_GetObjectItem(j, "pc") : NULL;
    char w[8];
    if (cJSON_IsNumber(o)) pc = o->valueint;
    else if (param(r, "pc", w, sizeof w)) pc = atoi(w);
    return pc >= 0 && pc < g_core.pc_n ? pc : -1;
}

/* GRUB: which PC is asking? MAC as parameter (grub.cfg of the box) or from the ARP table, plus the IP */
static int grub_pc(httpd_req_t *r)
{
    char ip[16], m[24];
    uint8_t mac[6];
    bool has_mac = false;
    client_ip(r, ip, sizeof ip);
    if (param(r, "mac", m, sizeof m)) {
        /* GRUB sends the colons unchanged, not as %3A */
        has_mac = bb_mac_parse(m, mac);
    }
    if (!has_mac) has_mac = net_mac_of(ip, mac);
    int pc = -1;
    if (bb_lock()) {
        pc = bb_pc_find(&g_core, has_mac ? mac : NULL, ip);
        bb_unlock();
    }
    return pc;
}

/* ------------------------------------------------------------ GRUB */

/* Debug faults for the tests with the VM */
static volatile int s_slow_ms = 0;
static volatile bool s_fail = false;
static volatile int64_t s_fault_until = 0;

static bool faulty(void) { return esp_timer_get_time() / 1000 < s_fault_until; }

/*
 * GRUB starts every boot with the same TCP ports and almost the same sequence numbers. If a boot ends with the
 * chainload right after /gebootet, the connection stays in LAST_ACK in the box (GRUB no longer acknowledges the
 * FIN), and the next warm start fails on exactly that port. When GRUB fetches boot.cfg a new boot begins: all
 * other leftover connections to this address are dropped.
 */
typedef struct {
    ip_addr_t ip;
    uint16_t port;
    int dropped;
} leftovers_t;

static esp_err_t drop_leftovers(void *arg)
{
    leftovers_t *r = (leftovers_t *)arg;
    struct tcp_pcb *lists[] = {tcp_active_pcbs, tcp_tw_pcbs};
    for (int l = 0; l < 2; l++) {
        struct tcp_pcb *p = lists[l];
        while (p) {
            struct tcp_pcb *next = p->next;
            if (p->local_port == 80 && p->remote_port != r->port && ip_addr_cmp(&p->remote_ip, &r->ip)) {
                tcp_abort(p);
                r->dropped++;
            }
            p = next;
        }
    }
    return ESP_OK;
}

static void drop_old_connections(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    struct sockaddr_in6 a;
    socklen_t l = sizeof a;
    if (getpeername(fd, (struct sockaddr *)&a, &l) != 0) return;
    leftovers_t r = {0};
    if (a.sin6_family == AF_INET) {
        struct sockaddr_in *a4 = (struct sockaddr_in *)&a;
        IP_ADDR4(&r.ip, 0, 0, 0, 0);
        ip_2_ip4(&r.ip)->addr = a4->sin_addr.s_addr;
        r.port = ntohs(a4->sin_port);
    } else {
        IP_ADDR4(&r.ip, 0, 0, 0, 0);
        ip_2_ip4(&r.ip)->addr = a.sin6_addr.un.u32_addr[3];
        r.port = ntohs(a.sin6_port);
    }
    esp_netif_tcpip_exec(drop_leftovers, &r);
    if (r.dropped) ESP_LOGI(TAG, "%d old connections to the PC dropped", r.dropped);
}

/* GET /boot.cfg: part of the GRUB interface, unchanged since 0.9 so installed boot loaders keep working */
static esp_err_t h_boot_cfg(httpd_req_t *r)
{
    drop_old_connections(r);
    if (faulty() && s_slow_ms > 0) vTaskDelay(pdMS_TO_TICKS(s_slow_ms));
    if (faulty() && s_fail) {
        httpd_resp_set_status(r, "500 Internal Server Error");
        return httpd_resp_sendstr(r, "fault (test)");
    }
    char ip[16];
    client_ip(r, ip, sizeof ip);
    int pc = grub_pc(r);
    char cfg[256];
    size_t n = 0;
    if (bb_lock()) {
        n = bb_boot_cfg(&g_core, pc, cfg, sizeof cfg);
        bb_unlock();
    }
    ESP_LOGI(TAG, "boot.cfg to %s (PC %d)", ip, pc);
    httpd_resp_set_type(r, "text/plain");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, cfg, (ssize_t)n);
}

/* GET /gebootet/<id>: part of the GRUB interface, unchanged since 0.9 so installed boot loaders keep working */
static esp_err_t h_booted(httpd_req_t *r)
{
    const char *k = r->uri + strlen("/gebootet/");
    char os[BB_ID_LEN] = {0};
    for (int i = 0; i < BB_ID_LEN - 1 && k[i] && k[i] != '?' && k[i] != '/'; i++) os[i] = k[i];
    int pc = grub_pc(r);
    if (pc >= 0 && bb_lock()) {
        bb_os_t o = bb_os_from_id(&g_core, pc, os);
        if (o != BB_OS_NONE) bb_booted(&g_core, pc, o);
        bb_unlock();
    }
    httpd_resp_set_type(r, "text/plain");
    return httpd_resp_send(r, "# ok\n", 5);
}

/* ------------------------------------------------------------ Pages */

/* Does the request come in over the box's own access point (192.168.4.x)? */
static bool from_access_point(httpd_req_t *r)
{
    char ip[16];
    client_ip(r, ip, sizeof ip);
    return strncmp(ip, "192.168.4.", 10) == 0;
}

static esp_err_t redirect(httpd_req_t *r)
{
    httpd_resp_set_status(r, "302 Found");
    httpd_resp_set_hdr(r, "Location", "http://192.168.4.1/setup");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, NULL, 0);
}

/* Captive portal: probe addresses of Android, Apple, Windows and Firefox, every unknown page and every foreign
   host lead to the assistant during setup. There is no such redirect in the home network. */
static bool captive(httpd_req_t *r)
{
    if (!net_setup_active() || !from_access_point(r)) return false;
    char host[64] = "";
    httpd_req_get_hdr_value_str(r, "Host", host, sizeof host);
    return strcmp(host, "192.168.4.1") != 0;
}

static esp_err_t h_setup(httpd_req_t *r)
{
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, (const char *)setup_html_start, setup_html_end - setup_html_start);
}

static esp_err_t h_probe(httpd_req_t *r)
{
    if (net_setup_active() && from_access_point(r)) return redirect(r);
    return httpd_resp_send_404(r);
}

static esp_err_t not_found(httpd_req_t *r, httpd_err_code_t e)
{
    (void)e;
    if (net_setup_active() && from_access_point(r)) return redirect(r);
    httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "not found");
    return ESP_FAIL;
}

static esp_err_t h_index(httpd_req_t *r)
{
    if (captive(r)) return redirect(r);
    /* new box in the access point: the assistant right away */
    if (net_setup_active() && from_access_point(r) && !net_connected()) return h_setup(r);
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    return httpd_resp_send(r, (const char *)index_html_start, index_html_end - index_html_start);
}

static void setup_off(void *arg)
{
    (void)arg;
    net_setup_stop();
    if (bb_lock()) {
        bb_log(&g_core, bb_tx(&g_core, "Einrichtung beendet", "Setup finished"));
#if CONFIG_BOOTBOX_DISPLAY
        bb_ui_page(BB_UI_PAGE_HOME);
#endif
        bb_unlock();
    }
}

static esp_err_t h_setup_start(httpd_req_t *r)
{
    ok(r);
    if (bb_lock()) {
#if CONFIG_BOOTBOX_DISPLAY
        bb_ui_show_setup(); /* access point on, the display shows the QR code */
#else
        net_setup_start();
#endif
        bb_unlock();
    }
    return ESP_OK;
}

static esp_err_t h_setup_done(httpd_req_t *r)
{
    ok(r);
    /* answer first, then switch the access point off */
    const esp_timer_create_args_t a = {.callback = setup_off, .name = "setup_off"};
    esp_timer_handle_t t;
    if (esp_timer_create(&a, &t) == ESP_OK) esp_timer_start_once(t, 3000 * 1000);
    return ESP_OK;
}

static void restart_later(void);

/* Factory state: all settings, PCs and the Wi-Fi gone, restart into the assistant. Uploaded logos stay in flash
   but belong to no system any more and are handed out again. */
static esp_err_t h_factory_reset(httpd_req_t *r)
{
    nvs_handle_t h;
    if (nvs_open("bootbox", NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
    ok(r);
    restart_later();
    return ESP_OK;
}

static esp_err_t h_font(httpd_req_t *r)
{
    httpd_resp_set_type(r, "font/woff2");
    httpd_resp_set_hdr(r, "Cache-Control", "max-age=31536000");
    return httpd_resp_send(r, (const char *)worksans_start, worksans_end - worksans_start);
}

static esp_err_t h_logo(httpd_req_t *r)
{
    char name[BB_LOGO_LEN] = {0};
    const char *k = r->uri + strlen("/logo/");
    for (int i = 0; i < BB_LOGO_LEN - 1 && k[i] && k[i] != '.' && k[i] != '?'; i++) name[i] = k[i];
    size_t n = 0;
    const uint8_t *d = web_logo(name, &n);
    bool custom = false;
    if (!d) {
        d = logos_png(name, &n);
        custom = d != NULL;
    }
    if (!d) return httpd_resp_send_404(r);
    httpd_resp_set_type(r, "image/png");
    /* custom slots are reused: do not cache for long */
    httpd_resp_set_hdr(r, "Cache-Control", custom ? "no-cache" : "max-age=86400");
    return httpd_resp_send(r, (const char *)d, (ssize_t)n);
}

/* Raw data: images 20, 44, 56 px (RGB565A8) followed by the PNG for the web UI */
static esp_err_t h_logo_upload(httpd_req_t *r)
{
    if (r->content_len <= 0 || r->content_len > LOGO_SLOT_SIZE)
        return error(r, bb_tx(&g_core, "Größe passt nicht", "wrong size"));
    uint8_t *b = malloc((size_t)r->content_len);
    if (!b) return httpd_resp_send_500(r);
    int got = 0;
    while (got < r->content_len) {
        int k = httpd_req_recv(r, (char *)b + got, (size_t)(r->content_len - got));
        if (k == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (k <= 0) {
            free(b);
            return ESP_FAIL;
        }
        got += k;
    }
    const char *e = NULL;
    int slot = logos_write(b, (size_t)got, &e);
    free(b);
    if (slot < 0) return error(r, e ? e : "error");
    char a[48];
    snprintf(a, sizeof a, "{\"ok\":true,\"logo\":\"" BB_LOGO_CUSTOM "%d\"}", slot);
    return send_json(r, a);
}

static esp_err_t h_logos(httpd_req_t *r)
{
    const size_t N = 1400;
    char *a = malloc(N);
    if (!a) return httpd_resp_send_500(r);
    size_t p = (size_t)snprintf(a, N, "{\"builtin\":[");
    for (int i = 0; i < web_logo_count() && p < N; i++)
        p += (size_t)snprintf(a + p, N - p, "%s\"%s\"", i ? "," : "", web_logo_name(i));
    if (p < N) p += (size_t)snprintf(a + p, N - p, "],\"custom\":[");
    if (p < N) {
        logos_list(a + p, N - p);
        p += strlen(a + p);
    }
    if (p < N)
        snprintf(a + p, N - p, "],\"image_bytes\":%u,\"max_bytes\":%u,\"ready\":%s}", (unsigned)logos_image_bytes(),
                 (unsigned)LOGO_SLOT_SIZE - 32u, logos_ready() ? "true" : "false");
    esp_err_t e = send_json(r, a);
    free(a);
    return e;
}

static esp_err_t h_status(httpd_req_t *r)
{
    char ssid[33], ip[16], clock[8], ssid_j[70];
    int rssi;
    net_info(ssid, sizeof ssid, ip, sizeof ip, &rssi);
    bb_json_text(ssid_j, sizeof ssid_j, ssid);
    bb_clock(clock, sizeof clock);
    const size_t N = 6144;
    char *out = malloc(N);
    if (!out) return httpd_resp_send_500(r);
    size_t p = (size_t)snprintf(out, N,
                                "{\"box\":{\"version\":\"%s\",\"ip\":\"%s\",\"wifi\":\"%s\",\"rssi\":%d,\"clock\":\"%s\","
                                "\"sd\":%s,\"setup\":%s,\"uptime_s\":%lu,\"ap\":\"%s\"",
                                esp_app_get_description()->version, ip, ssid_j, rssi, clock,
                                sdlog_ready() ? "true" : "false", net_setup_active() ? "true" : "false",
                                (unsigned long)(bb_ms() / 1000), net_ap_name());
    if (bb_lock()) {
        int pc = pc_of(r, NULL);
        if (pc < 0) pc = 0;
        uint32_t tn = 0, tms = 0;
        int tx = -1, ty = -1;
        bool saver = false, dark = false;
#if CONFIG_BOOTBOX_DISPLAY
        display_touches(&tn, &tx, &ty, &tms);
        saver = bb_ui_screensaver() != NULL;
        dark = bb_ui_screen_dark();
#endif
        p += (size_t)snprintf(out + p, N - p, ",\"display\":%s,\"screensaver\":%s,\"screen_dark\":%s",
                              BB_HAS_DISPLAY ? "true" : "false", saver ? "true" : "false", dark ? "true" : "false");
        p += (size_t)snprintf(out + p, N - p, ",\"touches\":{\"n\":%lu,\"x\":%d,\"y\":%d,\"ago_s\":%ld}},\"pcs\":",
                              (unsigned long)tn, tx, ty, tn ? (long)((bb_ms() - tms) / 1000) : -1L);
        p += bb_pcs_json(&g_core, out + p, N - p);
        p += (size_t)snprintf(out + p, N - p, ",\"state\":");
        p += bb_status_json(&g_core, pc, out + p, N - p);
        p += (size_t)snprintf(out + p, N - p, ",\"systems\":");
        p += bb_systems_json(&g_core, pc, out + p, N - p);
        bb_unlock();
    } else {
        p += (size_t)snprintf(out + p, N - p, "}");
    }
    if (p < N - 2) {
        out[p++] = '}';
        out[p] = 0;
    }
    esp_err_t e = send_json(r, out);
    free(out);
    return e;
}

static esp_err_t h_templates(httpd_req_t *r)
{
    const size_t N = 4096;
    char *out = malloc(N);
    if (!out) return httpd_resp_send_500(r);
    size_t p = (size_t)snprintf(out, N, "[");
    for (int i = 0; i < bb_template_count() && p < N - 200; i++) {
        const bb_system_t *v = bb_template(i);
        p += (size_t)snprintf(out + p, N - p, "%s{\"id\":\"%s\",\"name\":\"%s\",\"logo\":\"%s\",\"color\":\"#%06lx\",\"efi\":\"%s\"}",
                              i ? "," : "", v->id, v->name, v->logo, (unsigned long)v->color, v->efi);
    }
    snprintf(out + p, N - p, "]");
    esp_err_t e = send_json(r, out);
    free(out);
    return e;
}

/* GET /grub.cfg: the generated grub.cfg (part of the GRUB interface, see bb_grub_cfg) */
static esp_err_t h_grub_cfg(httpd_req_t *r)
{
    char ip[16] = "", ssid[33];
    int rssi;
    net_info(ssid, sizeof ssid, ip, sizeof ip, &rssi);
    const size_t N = 8192;
    char *out = malloc(N);
    if (!out) return httpd_resp_send_500(r);
    size_t n = 0;
    if (bb_lock()) {
        int pc = pc_of(r, NULL);
        n = bb_grub_cfg(&g_core, pc < 0 ? 0 : pc, ip, out, N);
        bb_unlock();
    }
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(r, "Content-Disposition", "attachment; filename=\"grub.cfg\"");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    esp_err_t e = httpd_resp_send(r, out, (ssize_t)n);
    free(out);
    return e;
}

static esp_err_t h_log(httpd_req_t *r)
{
    char *out = malloc(BB_LOG_MAX * 140 + 16);
    if (!out) return ESP_FAIL;
    size_t p = 0;
    p += (size_t)sprintf(out, "[");
    if (bb_lock()) {
        int n = bb_log_count(&g_core);
        for (int i = 0; i < n; i++) {
            const bb_log_entry_t *e = bb_log_get(&g_core, i);
            char t[BB_LOG_TEXT * 2];
            bb_json_text(t, sizeof t, e->text);
            char z[24];
            if (e->unix_s > 0) {
                int64_t s = e->unix_s;
                snprintf(z, sizeof z, "%02d:%02d:%02d", (int)((s / 3600) % 24), (int)((s / 60) % 60), (int)(s % 60));
            } else {
                snprintf(z, sizeof z, "+%lus", (unsigned long)(e->time_ms / 1000));
            }
            p += (size_t)sprintf(out + p, "%s{\"time\":\"%s\",\"text\":\"%s\"}", i ? "," : "", z, t);
        }
        bb_unlock();
    }
    sprintf(out + p, "]");
    esp_err_t e = send_json(r, out);
    free(out);
    return e;
}

#define ERR_PC() error(r, bb_tx(&g_core, "Diesen PC gibt es nicht", "No such PC"))
#define ERR_OS() error(r, bb_tx(&g_core, "unbekanntes System", "unknown system"))

static esp_err_t h_start(httpd_req_t *r)
{
    cJSON *j = body(r);
    if (!j) return error(r, "JSON expected");
    int pc = pc_of(r, j);
    if (pc < 0) {
        cJSON_Delete(j);
        return ERR_PC();
    }
    bb_os_t os = os_of(j, pc, "os");
    bool immediate = cJSON_IsTrue(req(j, "immediate"));
    cJSON_Delete(j);
    if (os == BB_OS_NONE) return ERR_OS();
    bb_choice_t c = BB_CHOICE_INVALID;
    if (bb_lock()) {
        c = bb_choose(&g_core, pc, os, immediate);
        bb_unlock();
    }
    char b[64];
    snprintf(b, sizeof b, "{\"ok\":true,\"result\":\"%s\"}", bb_choice_id(c));
    return send_json(r, b);
}

static esp_err_t h_cancel(httpd_req_t *r)
{
    cJSON *j = body(r);
    int pc = pc_of(r, j);
    cJSON_Delete(j);
    if (pc >= 0 && bb_lock()) {
        bb_cancel(&g_core, pc);
        bb_unlock();
    }
    return ok(r);
}

static esp_err_t h_queue(httpd_req_t *r)
{
    cJSON *j = body(r);
    cJSON *l = req(j, "queue");
    int pc = pc_of(r, j);
    if (!cJSON_IsArray(l) || pc < 0) {
        cJSON_Delete(j);
        return error(r, "queue expected");
    }
    if (bb_lock()) {
        bb_os_t list[BB_QUEUE_MAX];
        int n = 0;
        cJSON *e;
        cJSON_ArrayForEach(e, l)
        {
            if (n < BB_QUEUE_MAX && cJSON_IsString(e)) {
                bb_os_t o = bb_os_from_id(&g_core, pc, e->valuestring);
                if (o != BB_OS_NONE) list[n++] = o;
            }
        }
        bb_queue_set(&g_core, pc, list, n);
        bb_unlock();
    }
    cJSON_Delete(j);
    return ok(r);
}

static esp_err_t h_queue_insert(httpd_req_t *r)
{
    cJSON *j = body(r);
    int pc = pc_of(r, j);
    bb_os_t os = j && pc >= 0 ? os_of(j, pc, "os") : BB_OS_NONE;
    cJSON *pos = req(j, "position");
    int position = cJSON_IsNumber(pos) ? pos->valueint : 0;
    cJSON_Delete(j);
    if (os == BB_OS_NONE) return ERR_OS();
    bool done = false;
    if (bb_lock()) {
        done = bb_queue_insert(&g_core, pc, position > 0 ? position - 1 : BB_QUEUE_MAX, os);
        bb_unlock();
    }
    return done ? ok(r) : error(r, bb_tx(&g_core, "Warteschlange voll", "Queue full"));
}

static esp_err_t h_settings(httpd_req_t *r)
{
    cJSON *j = body(r);
    if (!j) return error(r, "JSON expected");
    int pc = pc_of(r, j);
    if (bb_lock()) {
        bb_settings_t s = g_core.settings;
        if (pc >= 0) {
            bb_os_t d = os_of(j, pc, "default");
            if (d != BB_OS_NONE) bb_set_systems(&g_core, pc, g_core.pc[pc].sys, g_core.pc[pc].sys_n, d);
        }
        cJSON *v;
        if (cJSON_IsNumber(v = req(j, "brightness"))) s.brightness = (uint8_t)v->valueint;
        if (cJSON_IsNumber(v = req(j, "screensaver_s"))) s.screensaver_s = (uint16_t)v->valueint;
        if (cJSON_IsNumber(v = req(j, "countdown_s"))) s.countdown_s = (uint8_t)v->valueint;
        if (cJSON_IsNumber(v = req(j, "grub_timeout_s"))) s.grub_timeout_s = (uint8_t)v->valueint;
        if (cJSON_IsNumber(v = req(j, "screensaver_brightness")))
            s.screensaver_brightness = (uint8_t)(v->valueint < 0 ? 0 : v->valueint > 100 ? 100 : v->valueint);
        if (cJSON_IsNumber(v = req(j, "screen_off_s")))
            s.screen_off_s = (uint16_t)(v->valueint < 0 ? 0 : v->valueint > 3600 ? 3600 : v->valueint);
        if (cJSON_IsString(v = req(j, "language")))
            s.language = strcmp(v->valuestring, "en") == 0 ? BB_LANG_EN : BB_LANG_DE;
        bool language_changed = s.language != g_core.settings.language;
        bb_set_settings(&g_core, &s);
#if CONFIG_BOOTBOX_DISPLAY
        bb_ui_brightness_changed(); /* with the screensaver running its brightness */
        if (language_changed) bb_ui_language_changed();
#else
        (void)language_changed;
#endif
        bb_unlock();
    }
    cJSON_Delete(j);
    return ok(r);
}

static esp_err_t h_pc_update(httpd_req_t *r)
{
    cJSON *j = body(r);
    if (!j) return error(r, "JSON expected");
    int pc = pc_of(r, j);
    cJSON *m = req(j, "mac"), *i = req(j, "ip"), *nm = req(j, "name");
    cJSON *hid = req(j, "hidden");
    uint8_t mac[6] = {0};
    if (pc < 0) {
        cJSON_Delete(j);
        return ERR_PC();
    }
    if (cJSON_IsString(m) && m->valuestring[0] && !bb_mac_parse(m->valuestring, mac)) {
        cJSON_Delete(j);
        return error(r, bb_tx(&g_core, "MAC unlesbar", "MAC unreadable"));
    }
    char ip[16] = "";
    if (cJSON_IsString(i)) {
        ip4_addr_t t;
        if (i->valuestring[0] && !ip4addr_aton(i->valuestring, &t)) {
            cJSON_Delete(j);
            return error(r, bb_tx(&g_core, "IP unlesbar", "IP unreadable"));
        }
        snprintf(ip, sizeof ip, "%s", i->valuestring);
    }
    bb_err_t e = BB_ERR_INVALID;
    if (bb_lock()) {
        e = BB_OK;
        if (cJSON_IsBool(hid)) e = bb_pc_hide(&g_core, pc, cJSON_IsTrue(hid));
        bool data = cJSON_IsString(nm) || cJSON_IsString(m) || cJSON_IsString(i);
        if (e == BB_OK && data)
            e = bb_pc_set_data(&g_core, pc, cJSON_IsString(nm) ? nm->valuestring : NULL, cJSON_IsString(m) ? mac : NULL,
                               cJSON_IsString(i) ? ip : NULL);
        if (e == BB_OK && data) {
            char t[18] = "-";
            if (g_core.pc[pc].mac_set) bb_mac_text(g_core.pc[pc].mac, t);
            bb_log(&g_core, "%s: %s, %s", g_core.pc[pc].name, t, g_core.pc[pc].ip);
        }
        bb_unlock();
    }
    cJSON_Delete(j);
    return e == BB_OK ? ok(r) : error(r, bb_err_text(&g_core, e));
}

/* {"pc":0,"systems":[{"id":"windows","name":"Windows","logo":"windows","color":"#0078d4","efi":"/EFI/.."}],
    "default":"windows"} */
static esp_err_t h_systems(httpd_req_t *r)
{
    cJSON *j = body(r);
    cJSON *l = req(j, "systems");
    int pc = pc_of(r, j);
    if (!cJSON_IsArray(l) || pc < 0) {
        cJSON_Delete(j);
        return error(r, "systems expected");
    }
    bb_system_t sys[BB_SYSTEMS_MAX + 1];
    int n = 0;
    bb_os_t def = 0;
    cJSON *d = req(j, "default");
    cJSON *e;
    cJSON_ArrayForEach(e, l)
    {
        if (n > BB_SYSTEMS_MAX) break;
        bb_system_t *s = &sys[n];
        memset(s, 0, sizeof *s);
        cJSON *v;
        if (cJSON_IsString(v = req(e, "id"))) snprintf(s->id, sizeof s->id, "%s", v->valuestring);
        if (cJSON_IsString(v = req(e, "name"))) snprintf(s->name, sizeof s->name, "%s", v->valuestring);
        if (cJSON_IsString(v = req(e, "logo"))) snprintf(s->logo, sizeof s->logo, "%s", v->valuestring);
        if (cJSON_IsString(v = req(e, "efi"))) snprintf(s->efi, sizeof s->efi, "%s", v->valuestring);
        v = req(e, "color");
        if (cJSON_IsString(v)) s->color = (uint32_t)strtoul(v->valuestring[0] == '#' ? v->valuestring + 1 : v->valuestring, NULL, 16);
        else if (cJSON_IsNumber(v)) s->color = (uint32_t)v->valuedouble;
        if (cJSON_IsString(d) && strcmp(d->valuestring, s->id) == 0) def = n;
        n++;
    }
    cJSON_Delete(j);
    bb_err_t f = BB_ERR_INVALID;
    if (bb_lock()) {
        f = bb_set_systems(&g_core, pc, sys, n, def); /* also maps "eigen<N>" logos to "custom<N>" */
        bb_unlock();
    }
    return f == BB_OK ? ok(r) : error(r, bb_err_text(&g_core, f));
}

static esp_err_t h_pc_add(httpd_req_t *r)
{
    cJSON *j = body(r);
    cJSON *nm = req(j, "name");
    char name[BB_NAME_LEN] = "PC";
    if (cJSON_IsString(nm) && nm->valuestring[0]) snprintf(name, sizeof name, "%s", nm->valuestring);
    bool hidden = cJSON_IsTrue(req(j, "hidden"));
    cJSON_Delete(j);
    int pc = -1;
    if (bb_lock()) {
        pc = bb_pc_add(&g_core, name);
        if (pc >= 0 && hidden) bb_pc_hide(&g_core, pc, true); /* a test PC never shows up */
        bb_unlock();
    }
    if (pc < 0) return error(r, bb_tx(&g_core, "Höchstens 4 PCs", "At most 4 PCs"));
    char b[48];
    snprintf(b, sizeof b, "{\"ok\":true,\"pc\":%d}", pc);
    return send_json(r, b);
}

static esp_err_t h_pc_remove(httpd_req_t *r)
{
    cJSON *j = body(r);
    int pc = pc_of(r, j);
    cJSON_Delete(j);
    bb_err_t e = BB_ERR_INVALID;
    if (pc >= 0 && bb_lock()) {
        e = bb_pc_remove(&g_core, pc);
        bb_unlock();
    }
    return e == BB_OK ? ok(r) : error(r, bb_err_text(&g_core, e));
}

static esp_err_t h_pc_learn(httpd_req_t *r)
{
    cJSON *j = body(r);
    cJSON *o = j ? cJSON_GetObjectItem(j, "pc") : NULL;
    int pc = cJSON_IsNumber(o) ? o->valueint : -1;
    cJSON_Delete(j);
    if (bb_lock()) {
        bb_learn(&g_core, pc);
        bb_unlock();
    }
    return ok(r);
}

static esp_err_t h_wifi(httpd_req_t *r)
{
    cJSON *j = body(r);
    cJSON *s = req(j, "ssid"), *p = req(j, "password");
    if (!cJSON_IsString(s) || !s->valuestring[0]) {
        cJSON_Delete(j);
        return error(r, "ssid missing");
    }
    char ssid[33], pw[65];
    snprintf(ssid, sizeof ssid, "%s", s->valuestring);
    snprintf(pw, sizeof pw, "%s", cJSON_IsString(p) ? p->valuestring : "");
    cJSON_Delete(j);
    ok(r);
    net_connect(ssid, pw);
    return ESP_OK;
}

static esp_err_t h_networks(httpd_req_t *r)
{
    bb_ui_network_t l[12];
    int n = net_scan(l, 12);
    char out[12 * 80 + 8];
    size_t p = (size_t)sprintf(out, "[");
    for (int i = 0; i < n; i++) {
        char s[70];
        bb_json_text(s, sizeof s, l[i].ssid);
        p += (size_t)sprintf(out + p, "%s{\"ssid\":\"%s\",\"rssi\":%d}", i ? "," : "", s, l[i].rssi);
    }
    sprintf(out + p, "]");
    return send_json(r, out);
}

static void restart_cb(void *arg)
{
    (void)arg;
    esp_restart();
}

static void restart_later(void)
{
    const esp_timer_create_args_t a = {.callback = restart_cb, .name = "restart"};
    esp_timer_handle_t t;
    if (esp_timer_create(&a, &t) == ESP_OK) esp_timer_start_once(t, 1500 * 1000);
}

static esp_err_t h_ota(httpd_req_t *r)
{
    const esp_partition_t *target = esp_ota_get_next_update_partition(NULL);
    if (!target || r->content_len <= 0 || (size_t)r->content_len > target->size)
        return error(r, bb_tx(&g_core, "Größe passt nicht", "wrong size"));
    esp_ota_handle_t h;
    if (esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &h) != ESP_OK)
        return error(r, bb_tx(&g_core, "OTA-Start fehlgeschlagen", "OTA start failed"));
    char *b = malloc(4096);
    int left = r->content_len;
    esp_err_t e = ESP_OK;
    while (left > 0 && b) {
        int k = httpd_req_recv(r, b, left < 4096 ? (size_t)left : 4096);
        if (k == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (k <= 0) {
            e = ESP_FAIL;
            break;
        }
        if ((e = esp_ota_write(h, b, (size_t)k)) != ESP_OK) break;
        left -= k;
    }
    free(b);
    if (e != ESP_OK || left > 0) {
        esp_ota_abort(h);
        return error(r, bb_tx(&g_core, "Übertragung fehlgeschlagen", "transfer failed"));
    }
    if (esp_ota_end(h) != ESP_OK || esp_ota_set_boot_partition(target) != ESP_OK)
        return error(r, bb_tx(&g_core, "Abbild ungültig", "image invalid"));
    if (bb_lock()) {
        bb_log(&g_core, bb_tx(&g_core, "Firmware-Update nach %s, starte neu", "Firmware update to %s, restarting"),
               target->label);
        bb_unlock();
    }
    ok(r);
    restart_later();
    return ESP_OK;
}

#if CONFIG_BOOTBOX_DISPLAY
/* Screenshot as BMP (24 bit, top to bottom), for checks without a camera */
static esp_err_t h_screen(httpd_req_t *r)
{
    lv_draw_buf_t *b = NULL;
    if (bb_lock()) {
        /* while the screensaver runs (top layer), take it instead of the page below */
        lv_obj_t *top = bb_ui_screensaver();
        b = lv_snapshot_take(top ? top : lv_screen_active(), LV_COLOR_FORMAT_RGB565);
        bb_unlock();
    }
    if (!b) {
        httpd_resp_set_status(r, "503 Service Unavailable");
        return httpd_resp_sendstr(r, "out of memory");
    }
    int w = b->header.w, h = b->header.h;
    uint32_t row = (uint32_t)((w * 3 + 3) & ~3);
    uint8_t head[54] = {'B', 'M'};
    uint32_t size = 54 + row * (uint32_t)h;
    memcpy(&head[2], &size, 4);
    head[10] = 54;
    head[14] = 40;
    memcpy(&head[18], &w, 4);
    int32_t hn = -h;
    memcpy(&head[22], &hn, 4);
    head[26] = 1;
    head[28] = 24;
    httpd_resp_set_type(r, "image/bmp");
    httpd_resp_send_chunk(r, (const char *)head, sizeof head);
    uint8_t *z = malloc(row);
    for (int y = 0; z && y < h; y++) {
        const uint16_t *q = (const uint16_t *)(b->data + y * b->header.stride);
        memset(z, 0, row);
        for (int x = 0; x < w; x++) {
            uint16_t c = q[x];
            z[x * 3 + 0] = (uint8_t)((c & 0x1F) * 255 / 31);
            z[x * 3 + 1] = (uint8_t)(((c >> 5) & 0x3F) * 255 / 63);
            z[x * 3 + 2] = (uint8_t)(((c >> 11) & 0x1F) * 255 / 31);
        }
        httpd_resp_send_chunk(r, (const char *)z, row);
    }
    free(z);
    lv_draw_buf_destroy(b);
    return httpd_resp_send_chunk(r, NULL, 0);
}

/* Debug: trigger a touch (x, y, ms pressed) */
static esp_err_t h_tap(httpd_req_t *r)
{
    cJSON *j = body(r);
    if (!j) return error(r, "JSON expected");
    cJSON *x = cJSON_GetObjectItem(j, "x"), *y = cJSON_GetObjectItem(j, "y"), *ms = cJSON_GetObjectItem(j, "ms");
    cJSON *x2 = cJSON_GetObjectItem(j, "x2"), *y2 = cJSON_GetObjectItem(j, "y2");
    if (!cJSON_IsNumber(x) || !cJSON_IsNumber(y)) {
        cJSON_Delete(j);
        return error(r, "x and y missing");
    }
    display_tap(x->valueint, y->valueint, cJSON_IsNumber(x2) ? x2->valueint : x->valueint,
                cJSON_IsNumber(y2) ? y2->valueint : y->valueint, cJSON_IsNumber(ms) ? ms->valueint : 80);
    cJSON_Delete(j);
    return ok(r);
}
#else
/* Without a display: no screen to capture or tap */
static esp_err_t no_display(httpd_req_t *r)
{
    httpd_resp_set_status(r, "404 Not Found");
    return httpd_resp_sendstr(r, "no display");
}
#define h_screen no_display
#define h_tap no_display
#endif

/* {"kind":"silence|slow|error|off","seconds":60,"ms":3000} */
static esp_err_t h_fault(httpd_req_t *r)
{
    cJSON *j = body(r);
    cJSON *a = req(j, "kind"), *sec = req(j, "seconds");
    cJSON *ms = j ? cJSON_GetObjectItem(j, "ms") : NULL;
    if (!cJSON_IsString(a)) {
        cJSON_Delete(j);
        return error(r, "kind missing");
    }
    int s = cJSON_IsNumber(sec) ? sec->valueint : 60;
    char kind[16];
    snprintf(kind, sizeof kind, "%s", a->valuestring);
    int m = cJSON_IsNumber(ms) ? ms->valueint : 3000;
    cJSON_Delete(j);
    for (size_t i = 0; i < sizeof LEGACY_FAULT_KINDS / sizeof LEGACY_FAULT_KINDS[0]; i++)
        if (strcmp(kind, LEGACY_FAULT_KINDS[i][1]) == 0) snprintf(kind, sizeof kind, "%s", LEGACY_FAULT_KINDS[i][0]);
    s_slow_ms = 0;
    s_fail = false;
    s_fault_until = esp_timer_get_time() / 1000 + (int64_t)s * 1000;
    if (strcmp(kind, "slow") == 0) s_slow_ms = m;
    else if (strcmp(kind, "error") == 0) s_fail = true;
    else if (strcmp(kind, "off") == 0) s_fault_until = 0;
    if (bb_lock()) {
        bb_log(&g_core, bb_tx(&g_core, "Test-Störung: %s für %d s", "Test fault: %s for %d s"), kind, s);
        bb_unlock();
    }
    ok(r);
    if (strcmp(kind, "silence") == 0) net_silence(s);
    return ESP_OK;
}

static esp_err_t h_restart(httpd_req_t *r)
{
    ok(r);
    restart_later();
    return ESP_OK;
}

void web_start(void)
{
    const httpd_uri_t list[] = {
        /* GRUB interface: unchanged since 0.9 so installed boot loaders keep working */
        {.uri = "/boot.cfg", .method = HTTP_GET, .handler = h_boot_cfg},
        {.uri = "/gebootet/*", .method = HTTP_GET, .handler = h_booted},
        {.uri = "/grub.cfg", .method = HTTP_GET, .handler = h_grub_cfg},
        /* API */
        {.uri = "/api/status", .method = HTTP_GET, .handler = h_status},
        {.uri = "/api/log", .method = HTTP_GET, .handler = h_log},
        {.uri = "/api/start", .method = HTTP_POST, .handler = h_start},
        {.uri = "/api/cancel", .method = HTTP_POST, .handler = h_cancel},
        {.uri = "/api/queue", .method = HTTP_POST, .handler = h_queue},
        {.uri = "/api/queue/insert", .method = HTTP_POST, .handler = h_queue_insert},
        {.uri = "/api/settings", .method = HTTP_POST, .handler = h_settings},
        {.uri = "/api/pcs/update", .method = HTTP_POST, .handler = h_pc_update},
        {.uri = "/api/systems", .method = HTTP_POST, .handler = h_systems},
        {.uri = "/api/templates", .method = HTTP_GET, .handler = h_templates},
        {.uri = "/api/pcs/add", .method = HTTP_POST, .handler = h_pc_add},
        {.uri = "/api/pcs/remove", .method = HTTP_POST, .handler = h_pc_remove},
        {.uri = "/api/pcs/learn", .method = HTTP_POST, .handler = h_pc_learn},
        {.uri = "/api/logo", .method = HTTP_POST, .handler = h_logo_upload},
        {.uri = "/api/logos", .method = HTTP_GET, .handler = h_logos},
        {.uri = "/setup", .method = HTTP_GET, .handler = h_setup},
        {.uri = "/api/setup/done", .method = HTTP_POST, .handler = h_setup_done},
        {.uri = "/api/setup/start", .method = HTTP_POST, .handler = h_setup_start},
        {.uri = "/api/factory-reset", .method = HTTP_POST, .handler = h_factory_reset},
        {.uri = "/api/wifi", .method = HTTP_POST, .handler = h_wifi},
        {.uri = "/api/wifi/networks", .method = HTTP_GET, .handler = h_networks},
        {.uri = "/api/ota", .method = HTTP_POST, .handler = h_ota},
        {.uri = "/api/restart", .method = HTTP_POST, .handler = h_restart},
        {.uri = "/api/screen", .method = HTTP_GET, .handler = h_screen},
        {.uri = "/api/debug/tap", .method = HTTP_POST, .handler = h_tap},
        {.uri = "/api/debug/fault", .method = HTTP_POST, .handler = h_fault},
        {.uri = "/mcp", .method = HTTP_POST, .handler = mcp_post},
        {.uri = "/mcp", .method = HTTP_GET, .handler = mcp_get},
        {.uri = "/mcp", .method = HTTP_DELETE, .handler = mcp_get},
        /* captive portal probes */
        {.uri = "/generate_204", .method = HTTP_GET, .handler = h_probe},
        {.uri = "/gen_204", .method = HTTP_GET, .handler = h_probe},
        {.uri = "/hotspot-detect.html", .method = HTTP_GET, .handler = h_probe},
        {.uri = "/library/test/success.html", .method = HTTP_GET, .handler = h_probe},
        {.uri = "/connecttest.txt", .method = HTTP_GET, .handler = h_probe},
        {.uri = "/ncsi.txt", .method = HTTP_GET, .handler = h_probe},
        {.uri = "/redirect", .method = HTTP_GET, .handler = h_probe},
        {.uri = "/canonical.html", .method = HTTP_GET, .handler = h_probe},
        {.uri = "/success.txt", .method = HTTP_GET, .handler = h_probe},
        /* files */
        {.uri = "/worksans.woff2", .method = HTTP_GET, .handler = h_font},
        {.uri = "/logo/*", .method = HTTP_GET, .handler = h_logo},
        {.uri = "/", .method = HTTP_GET, .handler = h_index},
        {.uri = "/index.html", .method = HTTP_GET, .handler = h_index},
    };
    const size_t n_list = sizeof list / sizeof list[0];
    const size_t n_legacy = sizeof LEGACY_PATHS / sizeof LEGACY_PATHS[0];

    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    /* every handler costs one pointer in the table plus a small registration on the heap (well under 100 bytes) */
    c.max_uri_handlers = (uint16_t)(n_list + n_legacy + 4);
    c.max_open_sockets = 12; /* lwIP has 20 (sdkconfig), the rest for DNS, mDNS, SNTP and internal sockets */
    c.stack_size = 8192;
    c.lru_purge_enable = true;
    c.uri_match_fn = httpd_uri_match_wildcard;
    c.recv_wait_timeout = 10;
    c.send_wait_timeout = 10;
    httpd_handle_t s = NULL;
    if (httpd_start(&s, &c) != ESP_OK) {
        ESP_LOGE(TAG, "HTTP server does not start");
        return;
    }
    int registered = 0;
    for (size_t i = 0; i < n_list; i++) registered += httpd_register_uri_handler(s, &list[i]) == ESP_OK;
    /* 0.x paths: the same handler as the new path */
    for (size_t k = 0; k < n_legacy; k++) {
        for (size_t i = 0; i < n_list; i++) {
            if (strcmp(list[i].uri, LEGACY_PATHS[k][0]) != 0) continue;
            httpd_uri_t alias = list[i];
            alias.uri = LEGACY_PATHS[k][1];
            registered += httpd_register_uri_handler(s, &alias) == ESP_OK;
        }
    }
    httpd_register_err_handler(s, HTTPD_404_NOT_FOUND, not_found);
    ESP_LOGI(TAG, "HTTP ready, %d handlers", registered);
}
