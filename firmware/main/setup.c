/*
 * Setup without tools: while the box's own access point "BootBox-XXXX" runs, the box answers every DNS question
 * with its own address 192.168.4.1. Phones and laptops take that for a captive portal and open the setup
 * assistant on their own (/setup, web.c redirects the probe addresses).
 *
 * The DNS part is small on purpose: one question per packet, A questions get 192.168.4.1, everything else an
 * empty answer. It listens only on the address of the access point, never in the home network.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include <string.h>
#include <sys/socket.h>

#include "bootbox.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"

static const char *TAG = "setup";
static volatile bool s_dns_running = false;

static void dns_task(void *arg)
{
    (void)arg;
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(53)};
    a.sin_addr.s_addr = inet_addr("192.168.4.1");
    int attempts = 0;
    while (s >= 0 && bind(s, (struct sockaddr *)&a, sizeof a) != 0 && attempts++ < 20) vTaskDelay(pdMS_TO_TICKS(500));
    if (s < 0 || attempts > 20) {
        ESP_LOGE(TAG, "DNS does not start");
        if (s >= 0) close(s);
        s_dns_running = false;
        vTaskDelete(NULL);
        return;
    }
    struct timeval to = {.tv_sec = 1};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
    ESP_LOGI(TAG, "DNS for the captive portal running");
    uint8_t p[512];
    while (net_setup_active()) {
        struct sockaddr_in from;
        socklen_t l = sizeof from;
        int n = recvfrom(s, p, sizeof p - 16, 0, (struct sockaddr *)&from, &l);
        if (n < 12) continue;
        if ((p[2] & 0x80) || p[4] != 0 || p[5] != 1) continue; /* only queries with exactly one question */
        /* find the end of the question: name, then type and class */
        int i = 12;
        while (i < n && p[i] != 0) {
            if ((p[i] & 0xC0) != 0) break;
            i += p[i] + 1;
        }
        if (i + 5 > n || p[i] != 0) continue;
        int type = (p[i + 1] << 8) | p[i + 2];
        int end = i + 5;
        p[2] = 0x80 | (p[2] & 0x01); /* answer, RD as asked */
        p[3] = 0x80;                 /* RA, no error */
        p[6] = 0;
        p[7] = type == 1 ? 1 : 0;     /* an answer only for A */
        p[8] = p[9] = p[10] = p[11] = 0;
        n = end;
        if (type == 1) {
            static const uint8_t rr[] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4, 192, 168, 4, 1};
            memcpy(p + n, rr, sizeof rr);
            n += sizeof rr;
        }
        sendto(s, p, n, 0, (struct sockaddr *)&from, l);
    }
    close(s);
    ESP_LOGI(TAG, "DNS stopped");
    s_dns_running = false;
    vTaskDelete(NULL);
}

void setup_dns_start(void)
{
    if (s_dns_running) return;
    s_dns_running = true;
    if (xTaskCreate(dns_task, "dns", 3072, NULL, 3, NULL) != pdPASS) s_dns_running = false;
}
