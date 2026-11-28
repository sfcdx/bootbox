/*
 * Wi-Fi (station, setup through its own access point), time over NTP, mDNS "bootbox.local",
 * Wake-on-LAN and the question "is the PC on?" over ARP, for every PC on the list.
 *
 * ARP instead of ping, because Windows usually blocks ICMP echo but always answers ARP.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include <string.h>
#include <sys/socket.h>
#include <time.h>

#include "bootbox.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "lwip/etharp.h"
#include "lwip/inet.h"
#include "mdns.h"

static const char *TAG = "net";

static esp_netif_t *s_sta, *s_ap;
static volatile bool s_connected = false;
static volatile bool s_setup = false;
static char s_ap_name[24];
static char s_ip[16] = "";
static int s_attempts = 0;
static volatile int64_t s_silent_until = 0; /* debug: do not connect until then */

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

/* Wi-Fi fields may lack the terminating zero (SSID 32, password 64 characters) */
static void set_field(uint8_t *dst, size_t n, const char *src)
{
    size_t l = strnlen(src, n);
    memset(dst, 0, n);
    memcpy(dst, src, l);
}

bool net_connected(void) { return s_connected; }
bool net_setup_active(void) { return s_setup; }
const char *net_ap_name(void) { return s_ap_name; }

void net_info(char *ssid, int n_ssid, char *ip, int n_ip, int *rssi)
{
    ssid[0] = 0;
    ip[0] = 0;
    *rssi = 0;
    if (!s_connected) return;
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        snprintf(ssid, (size_t)n_ssid, "%s", (const char *)ap.ssid);
        *rssi = ap.rssi;
    }
    snprintf(ip, (size_t)n_ip, "%s", s_ip);
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (g_device.ssid[0]) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_connected) {
            s_connected = false;
            if (bb_lock()) {
                bb_log(&g_core, bb_tx(&g_core, "WLAN getrennt", "Wi-Fi disconnected"));
                bb_unlock();
            }
        }
        s_attempts++;
        if (now_ms() < s_silent_until) return;
        if (g_device.ssid[0]) {
            vTaskDelay(pdMS_TO_TICKS(s_attempts < 5 ? 1000 : 5000));
            esp_wifi_connect();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof s_ip, IPSTR, IP2STR(&e->ip_info.ip));
        s_connected = true;
        s_attempts = 0;
        ESP_LOGI(TAG, "Connected, address %s", s_ip);
        if (bb_lock()) {
            bb_log(&g_core, bb_tx(&g_core, "WLAN verbunden, Adresse %s", "Wi-Fi connected, address %s"), s_ip);
            bb_unlock();
        }
    }
}

static void sntp_start(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    esp_sntp_config_t c = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2, ESP_SNTP_SERVER_LIST("fritz.box", "pool.ntp.org"));
    esp_netif_sntp_init(&c);
}

static void mdns_start(void)
{
    if (mdns_init() != ESP_OK) return;
    mdns_hostname_set("bootbox");
    mdns_instance_name_set("BootBox");
    mdns_service_add("BootBox", "_http", "_tcp", 80, NULL, 0);
}

void net_start(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_sta = esp_netif_create_default_wifi_sta();
    s_ap = esp_netif_create_default_wifi_ap();
    esp_netif_set_hostname(s_sta, "bootbox");

    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_ap_name, sizeof s_ap_name, "BootBox-%02X%02X", mac[4], mac[5]);

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);

    wifi_config_t w = {0};
    set_field(w.sta.ssid, sizeof w.sta.ssid, g_device.ssid);
    set_field(w.sta.password, sizeof w.sta.password, g_device.password);
    w.sta.threshold.authmode = g_device.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    w.sta.pmf_cfg.capable = true;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &w));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE); /* the box has a power supply; fast answers for GRUB */

    sntp_start();
    mdns_start();
    if (!g_device.ssid[0]) net_setup_start();
}

void net_setup_start(void)
{
    if (s_setup) return;
    wifi_config_t a = {0};
    snprintf((char *)a.ap.ssid, sizeof a.ap.ssid, "%s", s_ap_name);
    a.ap.ssid_len = (uint8_t)strlen(s_ap_name);
    a.ap.channel = 6;
    a.ap.max_connection = 4;
    a.ap.authmode = WIFI_AUTH_OPEN;
    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_wifi_set_config(WIFI_IF_AP, &a);
    /* DHCP of the access point names the box as DNS server, so the captive portal works */
    esp_netif_dhcps_stop(s_ap);
    esp_netif_dns_info_t dns = {0};
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    dns.ip.u_addr.ip4.addr = ESP_IP4TOADDR(192, 168, 4, 1);
    esp_netif_set_dns_info(s_ap, ESP_NETIF_DNS_MAIN, &dns);
    uint8_t offer = 1;
    esp_netif_dhcps_option(s_ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof offer);
    esp_netif_dhcps_start(s_ap);
    s_setup = true;
    setup_dns_start();
    if (bb_lock()) {
        bb_log(&g_core, bb_tx(&g_core, "Zugangspunkt %s an", "Access point %s on"), s_ap_name);
        bb_unlock();
    }
    ESP_LOGI(TAG, "Setup: access point %s, http://192.168.4.1", s_ap_name);
}

/* From the display (page left): only switch off when the box is on Wi-Fi and nobody is connected to the access
   point any more. Otherwise an accidental "back" disturbs the assistant on the phone or locks out a new box. */
void net_setup_leave(void)
{
    wifi_sta_list_t l = {0};
    if (!s_setup || !s_connected) return;
    if (esp_wifi_ap_get_sta_list(&l) == ESP_OK && l.num > 0) return;
    net_setup_stop();
}

void net_setup_stop(void)
{
    if (!s_setup) return;
    s_setup = false;
    esp_wifi_set_mode(WIFI_MODE_STA);
    if (bb_lock()) {
        bb_log(&g_core, bb_tx(&g_core, "Zugangspunkt aus", "Access point off"));
        bb_unlock();
    }
}

void net_connect(const char *ssid, const char *password)
{
    snprintf(g_device.ssid, sizeof g_device.ssid, "%s", ssid);
    snprintf(g_device.password, sizeof g_device.password, "%s", password ? password : "");
    settings_save_wifi();
    wifi_config_t w = {0};
    set_field(w.sta.ssid, sizeof w.sta.ssid, g_device.ssid);
    set_field(w.sta.password, sizeof w.sta.password, g_device.password);
    w.sta.threshold.authmode = g_device.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    w.sta.pmf_cfg.capable = true;
    esp_wifi_disconnect();
    esp_wifi_set_config(WIFI_IF_STA, &w);
    s_attempts = 0;
    esp_wifi_connect();
    ESP_LOGI(TAG, "Connecting to %s", g_device.ssid);
}

int net_scan(void *list_v, int max)
{
    bb_ui_network_t *list = (bb_ui_network_t *)list_v;
    wifi_scan_config_t sc = {0};
    if (esp_wifi_scan_start(&sc, true) != ESP_OK) return 0;
    uint16_t n = 20;
    wifi_ap_record_t r[20];
    esp_wifi_scan_get_ap_records(&n, r);
    int k = 0;
    for (int i = 0; i < n && k < max; i++) {
        if (!r[i].ssid[0]) continue;
        bool twice = false;
        for (int j = 0; j < k; j++) twice |= strcmp(list[j].ssid, (const char *)r[i].ssid) == 0;
        if (twice) continue;
        snprintf(list[k].ssid, sizeof list[k].ssid, "%s", (const char *)r[i].ssid);
        list[k].rssi = r[i].rssi;
        list[k].open = r[i].authmode == WIFI_AUTH_OPEN;
        k++;
    }
    return k;
}

/* ------------------------------------------------------------ Wake-on-LAN */

void net_wake(int pc)
{
    if (pc < 0 || pc >= g_core.pc_n || !g_core.pc[pc].mac_set) {
        bb_log(&g_core, bb_tx(&g_core, "Keine MAC für Wake-on-LAN eingestellt", "No MAC set for Wake-on-LAN"));
        return;
    }
    uint8_t mac[6];
    memcpy(mac, g_core.pc[pc].mac, 6);
    uint8_t packet[102];
    memset(packet, 0xFF, 6);
    for (int i = 1; i <= 16; i++) memcpy(&packet[i * 6], mac, 6);
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) return;
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);
    struct sockaddr_in z = {.sin_family = AF_INET, .sin_port = htons(9)};
    /* broadcast to all and to the own subnet, three times each */
    esp_netif_ip_info_t ipi;
    uint32_t subnet_bc = 0;
    if (esp_netif_get_ip_info(s_sta, &ipi) == ESP_OK) subnet_bc = ipi.ip.addr | ~ipi.netmask.addr;
    for (int r = 0; r < 3; r++) {
        z.sin_addr.s_addr = htonl(INADDR_BROADCAST);
        sendto(s, packet, sizeof packet, 0, (struct sockaddr *)&z, sizeof z);
        if (subnet_bc) {
            z.sin_addr.s_addr = subnet_bc;
            sendto(s, packet, sizeof packet, 0, (struct sockaddr *)&z, sizeof z);
        }
    }
    close(s);
    char t[18];
    bb_mac_text(mac, t);
    ESP_LOGI(TAG, "Magic packet to %s", t);
}

/* ------------------------------------------------------------ PCs over ARP */

typedef struct {
    ip4_addr_t ip;
    bool request; /* true: send a request, false: read the answer */
    bool found;
    uint8_t mac[6];
} arp_job_t;

static esp_err_t arp_in_stack(void *arg)
{
    arp_job_t *a = (arp_job_t *)arg;
    struct netif *nif = (struct netif *)esp_netif_get_netif_impl(s_sta);
    if (!nif) return ESP_FAIL;
    if (a->request) {
        /* forget only the old entry of this PC, so only a fresh answer counts: take it over as a static entry
           and delete it again right away (lwIP cannot delete single dynamic entries) */
        struct eth_addr placeholder = {{0x02, 0, 0, 0, 0, 0}};
        if (etharp_add_static_entry(&a->ip, &placeholder) == ERR_OK) etharp_remove_static_entry(&a->ip);
        etharp_request(nif, &a->ip);
    } else {
        struct eth_addr *eth = NULL;
        const ip4_addr_t *ipr = NULL;
        a->found = etharp_find_addr(nif, &a->ip, &eth, &ipr) >= 0;
        if (a->found && eth) memcpy(a->mac, eth->addr, 6);
    }
    return ESP_OK;
}

bool net_mac_of(const char *ip, uint8_t mac[6])
{
    arp_job_t a = {0};
    if (!s_connected || !ip || !ip[0] || !ip4addr_aton(ip, &a.ip)) return false;
    esp_netif_tcpip_exec(arp_in_stack, &a);
    if (!a.found) return false;
    memcpy(mac, a.mac, 6);
    return true;
}

static void arp_task(void *arg)
{
    (void)arg;
    int misses[BB_PC_MAX] = {0};
    bb_power_t last[BB_PC_MAX] = {0};
    char ip_before[BB_PC_MAX][16] = {{0}};
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(3000));
        if (!s_connected) continue;
        /* read the list of PCs to probe with the lock held */
        arp_job_t a[BB_PC_MAX];
        bool probe[BB_PC_MAX] = {0};
        int n = 0;
        if (!bb_lock()) continue;
        n = g_core.pc_n;
        for (int i = 0; i < n; i++) {
            const bb_pc_t *p = &g_core.pc[i];
            memset(&a[i], 0, sizeof a[i]);
            if (strcmp(ip_before[i], p->ip) != 0) {
                /* new address or PCs moved: count from scratch */
                snprintf(ip_before[i], sizeof ip_before[i], "%s", p->ip);
                misses[i] = 0;
                last[i] = BB_POWER_UNKNOWN;
            }
            /* while waking and fetching, GRUB itself talks to the box: do not interfere */
            probe[i] = p->ip[0] && p->phase != BB_PHASE_WAKING && p->phase != BB_PHASE_FETCHED &&
                       ip4addr_aton(p->ip, &a[i].ip);
        }
        bb_unlock();
        bool any = false;
        for (int i = 0; i < n; i++) {
            if (!probe[i]) continue;
            a[i].request = true;
            esp_netif_tcpip_exec(arp_in_stack, &a[i]);
            any = true;
        }
        if (!any) continue;
        vTaskDelay(pdMS_TO_TICKS(800));
        for (int i = 0; i < n; i++) {
            if (!probe[i]) continue;
            a[i].request = false;
            esp_netif_tcpip_exec(arp_in_stack, &a[i]);
        }
        if (!bb_lock()) continue;
        for (int i = 0; i < n && i < g_core.pc_n; i++) {
            if (!probe[i] || strcmp(ip_before[i], g_core.pc[i].ip) != 0) continue;
            bb_power_t now = g_core.pc[i].power;
            /* off after three misses (Wi-Fi sometimes loses a packet, network cards restart).
               If GRUB has reported the PC as on meanwhile, the probe counts from scratch. */
            if (a[i].found || (now == BB_POWER_ON && last[i] != BB_POWER_ON)) misses[i] = 0;
            if (!a[i].found) misses[i]++;
            bool on = a[i].found || (misses[i] < 3 && now == BB_POWER_ON);
            bb_pc_seen(&g_core, i, on);
            last[i] = on ? BB_POWER_ON : BB_POWER_OFF;
        }
        bb_unlock();
    }
}

static void silence_end(void *arg)
{
    (void)arg;
    s_silent_until = 0;
    esp_wifi_connect();
}

static void silence_start(void *arg)
{
    (void)arg;
    esp_wifi_disconnect();
}

void net_silence(int seconds)
{
    s_silent_until = now_ms() + (int64_t)seconds * 1000;
    static esp_timer_handle_t t_on, t_off;
    if (!t_on) {
        const esp_timer_create_args_t a = {.callback = silence_end, .name = "silence_end"};
        const esp_timer_create_args_t b = {.callback = silence_start, .name = "silence_start"};
        esp_timer_create(&a, &t_on);
        esp_timer_create(&b, &t_off);
    }
    esp_timer_stop(t_on);
    esp_timer_stop(t_off);
    esp_timer_start_once(t_off, 300 * 1000); /* let the HTTP answer go out first */
    esp_timer_start_once(t_on, (uint64_t)seconds * 1000000ULL);
}

void net_tasks_start(void) { xTaskCreate(arp_task, "arp", 4096, NULL, 3, NULL); }
