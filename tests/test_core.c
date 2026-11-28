/* Host tests for the BootBox core (tools/ci-core.sh):
 *   gcc -Ifirmware/components/core/include tests/test_core.c firmware/components/core/bb_core.c
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include "bb_core.h"

#include <stdio.h>
#include <string.h>

static int failures = 0, checks = 0;
#define CHECK(b)                                                               \
    do {                                                                       \
        checks++;                                                              \
        if (!(b)) {                                                            \
            failures++;                                                        \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #b);                \
        }                                                                      \
    } while (0)

static int wakes = 0, last_wake = -1, saves = 0;
static void wake(void *ctx, int pc) { (void)ctx; wakes++; last_wake = pc; }
static void pc_saved(void *ctx, int pc) { (void)ctx; (void)pc; saves++; }

static bb_t bb;
static uint32_t t;
#define P0 (bb.pc[0])
/* the system table of the 0.x firmware */
enum { W = 0, O = 1, B = 2 };

static void fresh(void)
{
    bb_settings_t s;
    bb_default_settings(&s);
    bb_hooks_t h = {0};
    h.wake = wake;
    h.save_pc = pc_saved;
    wakes = 0;
    last_wake = -1;
    saves = 0;
    t = 1000;
    bb_core_init(&bb, &s, &h, t);
    bb_pc_defaults(&bb.pc[0], "Gaming-PC", true);
    bb_pc_runtime_init(&bb, 0);
}

static void run(uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i += 100) {
        t += 100;
        bb_tick(&bb, t);
    }
}

static bb_os_t cfg_pc(int pc)
{
    char buf[256];
    bb_boot_cfg(&bb, pc, buf, sizeof buf);
    const char *p = strstr(buf, "set default=");
    if (!p) return BB_OS_NONE;
    char k[16] = {0};
    sscanf(p + 12, "%15s", k);
    return bb_os_from_id(&bb, pc < 0 ? 0 : pc, k);
}
static bb_os_t cfg_os(void) { return cfg_pc(0); }

static void test_button_without_queue_is_windows(void)
{
    fresh();
    bb_pc_seen(&bb, 0, false);
    CHECK(bb_next_os(&bb, 0) == W);
    CHECK(cfg_os() == W);
    CHECK(P0.phase == BB_PHASE_IDLE);
}

/* Queue Omarchy, Windows off, later someone else wakes the PC */
static void test_next_start_takes_position_1(void)
{
    fresh();
    bb_pc_seen(&bb, 0, true);
    P0.running = W;
    CHECK(bb_queue_append(&bb, 0, O));
    CHECK(bb_next_os(&bb, 0) == O);
    /* switch off: the box never wakes on its own */
    bb_pc_seen(&bb, 0, false);
    run(30u * 60u * 1000u);
    CHECK(wakes == 0);
    CHECK(P0.phase == BB_PHASE_IDLE);
    CHECK(P0.queue_n == 1);
    /* hours later: Wake-on-LAN from elsewhere or the button, GRUB fetches */
    CHECK(cfg_os() == O);
    CHECK(P0.phase == BB_PHASE_FETCHED);
    CHECK(P0.queue_n == 1); /* only the report consumes the position */
    bb_booted(&bb, 0, O);
    CHECK(P0.queue_n == 0);
    CHECK(P0.running == O);
    /* then Windows again */
    bb_pc_seen(&bb, 0, false);
    run(5000);
    CHECK(cfg_os() == W);
}

static void test_queue_in_order(void)
{
    fresh();
    bb_pc_seen(&bb, 0, false);
    bb_queue_append(&bb, 0, B);
    bb_queue_append(&bb, 0, O);
    CHECK(cfg_os() == B);
    bb_booted(&bb, 0, B);
    CHECK(P0.queue_n == 1 && P0.queue[0] == O);
    run(60000);
    CHECK(cfg_os() == O); /* restart */
    bb_booted(&bb, 0, O);
    CHECK(P0.queue_n == 0);
    CHECK(cfg_os() == W);
}

static void test_tap_countdown_wake(void)
{
    fresh();
    bb_pc_seen(&bb, 0, false);
    CHECK(bb_choose(&bb, 0, B, false) == BB_CHOICE_COUNTDOWN);
    CHECK(P0.phase == BB_PHASE_COUNTDOWN);
    CHECK(bb_countdown_left_s(&bb, 0) == 2);
    run(1500);
    CHECK(wakes == 0);
    run(600);
    CHECK(wakes == 1);
    CHECK(P0.phase == BB_PHASE_WAKING);
    CHECK(cfg_os() == B);
    CHECK(P0.phase == BB_PHASE_FETCHED);
    bb_booted(&bb, 0, B);
    CHECK(P0.phase == BB_PHASE_IDLE);
    CHECK(P0.running == B);
    CHECK(P0.power == BB_POWER_ON); /* the report counts as a sign of life */
    char s[64];
    bb_status_line(&bb, 0, s, sizeof s);
    CHECK(strcmp(s, "Läuft: Bazzite") == 0);
}

static void test_cancel(void)
{
    fresh();
    bb_pc_seen(&bb, 0, false);
    bb_choose(&bb, 0, O, false);
    run(1500);
    bb_cancel(&bb, 0);
    run(10000);
    CHECK(wakes == 0);
    CHECK(P0.phase == BB_PHASE_IDLE);
    CHECK(cfg_os() == W);
}

static void test_wake_timeout(void)
{
    fresh();
    bb_pc_seen(&bb, 0, false);
    bb_choose(&bb, 0, O, true);
    CHECK(wakes == 1);
    run(BB_WAKE_TIMEOUT_MS + 1000);
    CHECK(P0.phase == BB_PHASE_IDLE);
    CHECK(P0.result == BB_RESULT_NO_ANSWER);
    /* then the button means Windows again */
    CHECK(cfg_os() == W);
}

static void test_tile_while_pc_runs(void)
{
    fresh();
    bb_pc_seen(&bb, 0, true);
    bb_queue_append(&bb, 0, B);
    CHECK(bb_choose(&bb, 0, O, false) == BB_CHOICE_QUEUED);
    CHECK(wakes == 0);
    CHECK(P0.phase == BB_PHASE_IDLE);
    CHECK(P0.queue_n == 2 && P0.queue[0] == O && P0.queue[1] == B);
    /* the same again: no double entry */
    CHECK(bb_choose(&bb, 0, O, false) == BB_CHOICE_QUEUED);
    CHECK(P0.queue_n == 2);
    CHECK(strcmp(bb_choice_id(BB_CHOICE_QUEUED), "queued") == 0);
    CHECK(strcmp(bb_choice_id(BB_CHOICE_COUNTDOWN), "countdown") == 0);
    CHECK(strcmp(bb_choice_id(BB_CHOICE_BUSY), "busy") == 0);
    CHECK(strcmp(bb_choice_id(BB_CHOICE_FULL), "full") == 0);
    CHECK(strcmp(bb_choice_id(BB_CHOICE_INVALID), "invalid") == 0);
    /* full */
    while (P0.queue_n < BB_QUEUE_MAX) bb_queue_append(&bb, 0, W);
    CHECK(bb_choose(&bb, 0, B, false) == BB_CHOICE_FULL);
    CHECK(P0.queue_n == BB_QUEUE_MAX);
}

static void test_tile_while_off_keeps_queue(void)
{
    fresh();
    bb_pc_seen(&bb, 0, false);
    bb_queue_append(&bb, 0, O);
    CHECK(bb_choose(&bb, 0, B, true) == BB_CHOICE_COUNTDOWN);
    CHECK(wakes == 1);
    CHECK(cfg_os() == B);
    bb_booted(&bb, 0, B);
    CHECK(P0.queue_n == 1 && P0.queue[0] == O);
    /* a cancelled countdown consumes nothing either */
    bb_pc_seen(&bb, 0, false);
    bb_choose(&bb, 0, W, false);
    bb_cancel(&bb, 0);
    CHECK(P0.queue_n == 1);
    CHECK(cfg_os() == O);
}

static void test_insert(void)
{
    fresh();
    CHECK(!bb_queue_insert(&bb, 0, 0, BB_OS_NONE));
    CHECK(bb_queue_insert(&bb, 0, 0, W));
    CHECK(bb_queue_insert(&bb, 0, 0, B));
    CHECK(bb_queue_insert(&bb, 0, 1, O));
    CHECK(bb_queue_insert(&bb, 0, 99, W)); /* past the end: append */
    CHECK(P0.queue_n == 4);
    CHECK(P0.queue[0] == B && P0.queue[1] == O && P0.queue[2] == W && P0.queue[3] == W);
}

static void test_other_os_chosen_in_grub(void)
{
    fresh();
    bb_pc_seen(&bb, 0, false);
    bb_choose(&bb, 0, B, true);
    CHECK(cfg_os() == B);
    bb_booted(&bb, 0, W); /* someone picks another entry in the menu */
    CHECK(P0.running == W);
    CHECK(P0.phase == BB_PHASE_IDLE);
}

static void test_queue_move(void)
{
    fresh();
    bb_queue_append(&bb, 0, W);
    bb_queue_append(&bb, 0, O);
    bb_queue_append(&bb, 0, B);
    bb_queue_move(&bb, 0, 2, 0);
    CHECK(P0.queue[0] == B && P0.queue[1] == W && P0.queue[2] == O);
    bb_queue_move(&bb, 0, 0, 2);
    CHECK(P0.queue[0] == W && P0.queue[1] == O && P0.queue[2] == B);
    bb_queue_remove(&bb, 0, 1);
    CHECK(P0.queue_n == 2 && P0.queue[1] == B);
    for (int i = 0; i < 20; i++) bb_queue_append(&bb, 0, O);
    CHECK(P0.queue_n == BB_QUEUE_MAX);
}

static void test_default_os_bazzite(void)
{
    fresh();
    CHECK(bb_set_systems(&bb, 0, P0.sys, P0.sys_n, B) == BB_OK);
    bb_pc_seen(&bb, 0, false);
    CHECK(cfg_os() == B);
}

static void test_json_and_log(void)
{
    fresh();
    bb_queue_append(&bb, 0, O);
    char j[1024];
    size_t n = bb_status_json(&bb, 0, j, sizeof j);
    CHECK(n > 50 && n < sizeof j);
    CHECK(strstr(j, "\"queue\":[\"omarchy\"]") != NULL);
    CHECK(strstr(j, "\"default\":\"windows\"") != NULL);
    CHECK(strstr(j, "\"next\":\"omarchy\"") != NULL);
    CHECK(strstr(j, "\"phase\":\"idle\"") != NULL && strstr(j, "\"power\":\"unknown\"") != NULL);
    CHECK(strstr(j, "\"result\":\"none\"") != NULL && strstr(j, "\"grub_ago_s\":null") != NULL);
    CHECK(strstr(j, "\"settings\":{\"default\":\"windows\",\"brightness\":70,\"screensaver_s\":60,\"countdown_s\":2,"
                    "\"grub_timeout_s\":1,\"language\":\"de\",\"screensaver_brightness\":10,"
                    "\"screen_off_s\":20}") != NULL);
    /* no 0.x fields any more */
    CHECK(strstr(j, "legion") == NULL && strstr(j, "warteschlange") == NULL && strstr(j, "zustand") == NULL);
    for (int i = 0; i < 100; i++) bb_log(&bb, "Line %d", i);
    CHECK(bb_log_count(&bb) == BB_LOG_MAX);
    CHECK(strcmp(bb_log_get(&bb, 0)->text, "Line 99") == 0);
    CHECK(bb_log_get(&bb, BB_LOG_MAX) == NULL);
    /* buffer too small: no overflow */
    char k[16];
    memset(k, 'x', sizeof k);
    bb_status_json(&bb, 0, k, 10);
    CHECK(k[9] == '\0' || memchr(k, 0, 10) != NULL);
    CHECK(k[10] == 'x');
}

static void test_status_json_values(void)
{
    fresh();
    bb_pc_seen(&bb, 0, false);
    bb_choose(&bb, 0, O, false);
    char j[1024];
    bb_status_json(&bb, 0, j, sizeof j);
    CHECK(strstr(j, "\"phase\":\"countdown\",\"target\":\"omarchy\",\"countdown\":2,\"power\":\"off\"") != NULL);
    run(3100);
    bb_status_json(&bb, 0, j, sizeof j);
    CHECK(strstr(j, "\"phase\":\"waking\"") != NULL);
    cfg_os();
    bb_status_json(&bb, 0, j, sizeof j);
    CHECK(strstr(j, "\"phase\":\"fetched\"") != NULL && strstr(j, "\"grub_ago_s\":0") != NULL);
    bb_booted(&bb, 0, O);
    bb_status_json(&bb, 0, j, sizeof j);
    CHECK(strstr(j, "\"power\":\"on\",\"running\":\"omarchy\"") != NULL);
    CHECK(strstr(j, "\"result\":\"started\",\"result_seq\":1") != NULL);
    bb_pc_seen(&bb, 0, false);
    bb_choose(&bb, 0, W, false);
    bb_cancel(&bb, 0);
    bb_status_json(&bb, 0, j, sizeof j);
    CHECK(strstr(j, "\"result\":\"cancelled\",\"result_seq\":2") != NULL);
}

static void test_started_by_itself_during_countdown(void)
{
    fresh();
    bb_pc_seen(&bb, 0, false);
    bb_choose(&bb, 0, O, false);
    run(1000);
    /* someone presses the button after all: GRUB fetches during the countdown */
    CHECK(cfg_os() == O);
    CHECK(P0.phase == BB_PHASE_FETCHED);
    run(10000);
    CHECK(wakes == 0);
}

static void test_short_dropout_keeps_system(void)
{
    fresh();
    bb_pc_seen(&bb, 0, false);
    bb_choose(&bb, 0, O, true);
    cfg_os();
    bb_booted(&bb, 0, O);
    run(3000);
    bb_pc_seen(&bb, 0, false); /* network card is restarted by the kernel */
    run(6000);
    bb_pc_seen(&bb, 0, true);
    CHECK(P0.running == O);
    char s[64];
    bb_status_line(&bb, 0, s, sizeof s);
    CHECK(strcmp(s, "Läuft: Omarchy") == 0);
    /* a new start through GRUB resets it */
    bb_pc_seen(&bb, 0, false);
    run(5000);
    cfg_os();
    CHECK(P0.running == BB_OS_NONE);
}

static void test_report_lost(void)
{
    fresh();
    bb_pc_seen(&bb, 0, true);
    bb_queue_append(&bb, 0, O);
    bb_queue_append(&bb, 0, B);
    bb_pc_seen(&bb, 0, false);
    run(5000);
    CHECK(cfg_os() == O);
    CHECK(P0.phase == BB_PHASE_FETCHED);
    run(BB_FETCHED_TIMEOUT_MS + 500); /* no report */
    CHECK(P0.phase == BB_PHASE_IDLE);
    CHECK(P0.running == O);
    CHECK(P0.queue_n == 1 && P0.queue[0] == B);
    /* also for the default start with the button */
    bb_queue_clear(&bb, 0);
    bb_pc_seen(&bb, 0, false);
    run(60000);
    CHECK(cfg_os() == W);
    run(BB_FETCHED_TIMEOUT_MS + 500);
    CHECK(P0.running == W);
}

/* ---------------------------------------------------------------- System table */

static void test_templates(void)
{
    CHECK(bb_template_count() >= 12);
    for (int i = 0; i < bb_template_count(); i++) {
        const bb_system_t *v = bb_template(i);
        CHECK(bb_id_valid(v->id));
        CHECK(v->name[0] && v->efi[0] == '/');
        CHECK(bb_template_find(v->id) == v);
    }
    CHECK(bb_template(-1) == NULL && bb_template(999) == NULL && bb_template_find("doesnotexist") == NULL);
    CHECK(!bb_id_valid("") && !bb_id_valid("Windows") && !bb_id_valid("a b") && !bb_id_valid("1234567890123456") &&
          bb_id_valid("win-11_pro"));
    /* new box without setup: one PC, only Windows */
    bb_t blank;
    bb_core_init(&blank, NULL, NULL, 0);
    CHECK(blank.pc_n == 1 && blank.pc[0].sys_n == 1 && strcmp(blank.pc[0].sys[0].id, "windows") == 0);
    CHECK(bb_next_os(&blank, 0) == 0);
}

static void test_set_systems_follows_id(void)
{
    fresh();
    bb_queue_append(&bb, 0, O);
    bb_queue_append(&bb, 0, B);
    bb_queue_append(&bb, 0, O);
    bb_pc_seen(&bb, 0, true);
    bb_boot_cfg(&bb, 0, (char[256]){0}, 256);
    bb_booted(&bb, 0, O); /* Omarchy running, position 1 consumed */
    CHECK(P0.queue_n == 2 && P0.queue[0] == B && P0.running == O);
    /* new table: Bazzite out, Fedora in, different order, default Fedora */
    bb_system_t sys[4] = {*bb_template_find("fedora"), *bb_template_find("omarchy"), *bb_template_find("windows"),
                          *bb_template_find("ubuntu")};
    CHECK(bb_set_systems(&bb, 0, sys, 4, 0) == BB_OK);
    CHECK(P0.sys_n == 4 && P0.default_os == 0);
    CHECK(P0.queue_n == 1 && P0.queue[0] == 1); /* Omarchy is now at index 1 of the table */
    CHECK(P0.running == 1);
    CHECK(strcmp(bb_os_id(&bb, 0, P0.queue[0]), "omarchy") == 0);
    bb_queue_clear(&bb, 0);
    bb_pc_seen(&bb, 0, false);
    run(5000);
    CHECK(cfg_os() == 0); /* Fedora is the default */
    /* errors: id twice, invalid id, too many, default outside, empty table */
    bb_system_t d[2] = {*bb_template_find("fedora"), *bb_template_find("fedora")};
    CHECK(bb_set_systems(&bb, 0, d, 2, 0) == BB_ERR_ID);
    strcpy(d[1].id, "Fe dora");
    CHECK(bb_set_systems(&bb, 0, d, 2, 0) == BB_ERR_ID);
    bb_system_t v[7];
    for (int i = 0; i < 7; i++) v[i] = *bb_template(i);
    CHECK(bb_set_systems(&bb, 0, v, 7, 0) == BB_ERR_FULL);
    CHECK(bb_set_systems(&bb, 0, v, 6, 6) == BB_ERR_INVALID);
    CHECK(bb_set_systems(&bb, 0, v, 0, 0) == BB_ERR_INVALID);
    CHECK(bb_set_systems(&bb, 0, v, 6, 5) == BB_OK && P0.sys_n == 6);
    CHECK(P0.running == BB_OS_NONE || strcmp(bb_os_id(&bb, 0, P0.running), "omarchy") == 0);
}

static void test_systems_locked_while_starting(void)
{
    fresh();
    bb_pc_seen(&bb, 0, false);
    bb_choose(&bb, 0, B, true);
    CHECK(bb_set_systems(&bb, 0, P0.sys, 2, 0) == BB_ERR_BUSY);
    cfg_os();
    CHECK(bb_set_systems(&bb, 0, P0.sys, 2, 0) == BB_ERR_BUSY);
    bb_booted(&bb, 0, B);
    /* countdown for a system that drops out: the countdown ends */
    bb_pc_seen(&bb, 0, false);
    bb_choose(&bb, 0, B, false);
    CHECK(P0.phase == BB_PHASE_COUNTDOWN);
    CHECK(bb_set_systems(&bb, 0, P0.sys, 2, 0) == BB_OK);
    CHECK(P0.phase == BB_PHASE_IDLE);
    run(10000);
    CHECK(wakes == 1);
}

static void test_load_checks_values(void)
{
    fresh();
    P0.sys_n = 3;
    P0.default_os = 7;
    P0.queue_n = 3;
    P0.queue[0] = 2;
    P0.queue[1] = 5; /* no longer exists */
    P0.queue[2] = 0;
    bb_pc_runtime_init(&bb, 0);
    CHECK(P0.default_os == 0);
    CHECK(P0.queue_n == 2 && P0.queue[0] == 2 && P0.queue[1] == 0);
    P0.sys_n = 0;
    bb_pc_runtime_init(&bb, 0);
    CHECK(P0.sys_n == 1 && strcmp(P0.sys[0].id, "windows") == 0);
}

/* ---------------------------------------------------------------- Several PCs */

static const uint8_t MAC_A[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
static const uint8_t MAC_B[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x02};
static const uint8_t MAC_X[6] = {0x02, 0x99, 0x99, 0x99, 0x99, 0x99};

static void two_pcs(void)
{
    fresh();
    bb_pc_set_data(&bb, 0, NULL, MAC_A, "192.168.1.200");
    CHECK(bb_pc_add(&bb, "Workbench") == 1);
    bb_pc_set_data(&bb, 1, NULL, MAC_B, "192.168.1.201");
    bb_system_t s[2] = {*bb_template_find("debian"), *bb_template_find("windows")};
    CHECK(bb_set_systems(&bb, 1, s, 2, 0) == BB_OK);
}

static void test_several_pcs_separate(void)
{
    two_pcs();
    CHECK(bb.pc_n == 2);
    bb_pc_seen(&bb, 0, false);
    bb_pc_seen(&bb, 1, false);
    bb_queue_append(&bb, 0, O);
    bb_queue_append(&bb, 1, 1);
    /* PC 2 is woken: only its wake call, only its queue */
    CHECK(bb_choose(&bb, 1, 0, true) == BB_CHOICE_COUNTDOWN);
    CHECK(wakes == 1 && last_wake == 1);
    CHECK(bb.pc[0].phase == BB_PHASE_IDLE && bb.pc[1].phase == BB_PHASE_WAKING);
    /* meanwhile PC 1 starts with the button: gets its own queue */
    CHECK(bb_pc_find(&bb, MAC_A, "192.168.1.200") == 0);
    CHECK(cfg_pc(0) == O);
    CHECK(bb_pc_find(&bb, MAC_B, "") == 1);
    char buf[256];
    bb_boot_cfg(&bb, 1, buf, sizeof buf);
    CHECK(strstr(buf, "set default=debian") != NULL);
    bb_booted(&bb, 1, 0);
    bb_booted(&bb, 0, O);
    CHECK(bb.pc[0].queue_n == 0);
    CHECK(bb.pc[1].queue_n == 1); /* waking by the box consumes no position */
    CHECK(bb.pc[1].running == 0 && bb.pc[0].running == O);
    /* ids are per PC: "debian" exists only on PC 2 */
    CHECK(bb_os_from_id(&bb, 0, "debian") == BB_OS_NONE && bb_os_from_id(&bb, 1, "debian") == 0);
}

static void test_pc_find(void)
{
    two_pcs();
    CHECK(bb_pc_find(&bb, MAC_X, "192.168.1.201") == 1); /* MAC unknown, IP matches */
    CHECK(bb_pc_find(&bb, NULL, "192.168.1.200") == 0);
    CHECK(bb_pc_find(&bb, MAC_X, "192.168.1.77") == -1); /* foreign */
    CHECK(bb_pc_find(&bb, NULL, "") == -1);
    /* a foreign device gets the default and consumes nothing */
    bb_queue_append(&bb, 0, B);
    char buf[256];
    bb_boot_cfg(&bb, -1, buf, sizeof buf);
    CHECK(strstr(buf, "set default=windows") != NULL);
    CHECK(bb.pc[0].queue_n == 1 && bb.pc[0].phase == BB_PHASE_IDLE && !bb.pc[0].fetched_pending);
    /* a single PC answers for everyone (behaviour before 1.0, an old grub.cfg sends no MAC) */
    fresh();
    CHECK(bb_pc_find(&bb, MAC_X, "10.0.0.1") == 0);
    /* two PCs, only one without a MAC: that one takes unknown devices */
    two_pcs();
    bb.pc[1].mac_set = false;
    bb.pc[1].ip[0] = 0;
    CHECK(bb_pc_find(&bb, MAC_X, "10.0.0.1") == 1);
}

static void test_learn(void)
{
    two_pcs();
    int n = bb_pc_add(&bb, "New");
    CHECK(n == 2);
    bb_learn(&bb, 2);
    CHECK(bb.learning == 2);
    CHECK(bb_pc_find(&bb, MAC_A, "192.168.1.200") == 0); /* a known MAC learns nothing */
    CHECK(bb.learning == 2);
    CHECK(bb_pc_find(&bb, MAC_X, "192.168.1.88") == 2);
    CHECK(bb.learning == -1);
    CHECK(bb.pc[2].mac_set && memcmp(bb.pc[2].mac, MAC_X, 6) == 0);
    CHECK(strcmp(bb.pc[2].ip, "192.168.1.88") == 0);
    CHECK(bb_pc_find(&bb, MAC_X, "") == 2);
    /* the same MAC on another PC: the old one loses it */
    bb_pc_set_data(&bb, 1, NULL, MAC_X, NULL);
    CHECK(!bb.pc[2].mac_set && bb_pc_find(&bb, MAC_X, "") == 1);
}

static void test_pc_limits_and_remove(void)
{
    two_pcs();
    CHECK(bb_pc_add(&bb, "C") == 2 && bb_pc_add(&bb, "D") == 3);
    CHECK(bb_pc_add(&bb, "E") == -1);
    bb_queue_append(&bb, 3, 0);
    CHECK(bb_pc_remove(&bb, 1) == BB_OK);
    CHECK(bb.pc_n == 3 && strcmp(bb.pc[1].name, "C") == 0 && strcmp(bb.pc[2].name, "D") == 0);
    CHECK(bb.pc[2].queue_n == 1);
    CHECK(bb_pc_remove(&bb, 5) == BB_ERR_INVALID);
    bb_pc_seen(&bb, 0, false);
    bb_choose(&bb, 0, 0, true);
    CHECK(bb_pc_remove(&bb, 0) == BB_ERR_BUSY);
    bb_cancel(&bb, 0);
    CHECK(bb_pc_remove(&bb, 0) == BB_OK && bb_pc_remove(&bb, 0) == BB_OK);
    CHECK(bb.pc_n == 1 && bb_pc_remove(&bb, 0) == BB_ERR_INVALID); /* the last one stays */
    CHECK(bb_pc_set_data(&bb, 0, "", NULL, NULL) == BB_ERR_INVALID);
    CHECK(bb_pc_set_data(&bb, 0, "A very, very long name for a PC", NULL, NULL) == BB_OK);
    CHECK(strlen(bb.pc[0].name) < BB_NAME_LEN);
    /* do not cut UTF-8 in the middle of a character */
    CHECK(bb_pc_set_data(&bb, 0, "\xc3\x84\xc3\x84\xc3\x84\xc3\x84\xc3\x84\xc3\x84\xc3\x84\xc3\x84\xc3\x84\xc3\x84"
                                 "\xc3\x84\xc3\x84\xc3\x84\xc3\x84",
                         NULL, NULL) == BB_OK);
    CHECK(strlen(bb.pc[0].name) % 2 == 0);
}

static void test_grub_cfg(void)
{
    fresh();
    static char cfg[8192];
    size_t n = bb_grub_cfg(&bb, 0, "192.168.1.39", cfg, sizeof cfg);
    CHECK(n > 500 && n < sizeof cfg);
    CHECK(strstr(cfg, "set bootbox=192.168.1.39") != NULL);
    CHECK(strstr(cfg, "set default=windows") != NULL);
    CHECK(strstr(cfg, "menuentry \"Omarchy\" --id omarchy") != NULL);
    CHECK(strstr(cfg, "chainloader /EFI/limine/limine_x64.efi") != NULL);
    CHECK(strstr(cfg, "chainloader /EFI/fedora/shimx64.efi") != NULL);
    CHECK(strstr(cfg, "boot.cfg?mac=${net_default_mac}") != NULL);
    /* theme, splash, hidden timeout, icons, menu time without the box */
    CHECK(strlen(cfg) < 8192 - 2000); /* room for 6 systems in the buffer of the web UI */
    CHECK(strstr(cfg, "if [ -f ${bootbox_thema}/theme-de.txt ]; then") != NULL);
    CHECK(strstr(cfg, "background_image -m center ${bootbox_thema}/splash.png") != NULL);
    CHECK(strstr(cfg, "set timeout_style=hidden") != NULL);
    CHECK(strstr(cfg, "set theme=${bootbox_thema}/keine-antwort-de.txt") != NULL);
    CHECK(strstr(cfg, "set timeout=5\n") != NULL);
    CHECK(strstr(cfg, "menuentry \"Windows\" --id windows --class windows --class buchstabe_w {") != NULL);
    CHECK(strstr(cfg, "menuentry \"UEFI\" --id firmware --class uefi {") != NULL);
    CHECK(strstr(cfg, "    if search --no-floppy --file --set=root /EFI/fedora/shimx64.efi; then") != NULL);
    CHECK(strstr(cfg, "set bootbox_stumm=1") != NULL);
    CHECK(strstr(cfg, "set gfxterm_font=\"DejaVu Sans Mono Regular 18\"") != NULL);
    CHECK(strstr(cfg, "sleep") == NULL); /* GRUB waits by itself on errors */
    /* the test VM reads these lines on the serial console */
    CHECK(strstr(cfg, "echo \"BootBox: asking ${bootbox} ...\"") != NULL);
    CHECK(strstr(cfg, "echo \"BootBox: choice ${bootbox_os}\"") != NULL);
    CHECK(strstr(cfg, "echo \"BootBox: no answer, default ${default}\"") != NULL);
    CHECK(strstr(cfg, "Guide: docs/en/grub.md") != NULL);
    /* six systems with long names fit into the buffer of the web UI */
    {
        bb_system_t v[BB_SYSTEMS_MAX];
        const char *k[BB_SYSTEMS_MAX] = {"windows", "ubuntu", "fedora", "omarchy", "bazzite", "endeavouros"};
        for (int i = 0; i < BB_SYSTEMS_MAX; i++) {
            v[i] = *bb_template_find(k[i]);
            memset(v[i].name, 'N', BB_NAME_LEN - 1);
            v[i].name[BB_NAME_LEN - 1] = 0;
            memset(v[i].efi, 'e', BB_EFI_LEN - 1);
            v[i].efi[0] = '/';
            v[i].efi[BB_EFI_LEN - 1] = 0;
        }
        CHECK(bb_set_systems(&bb, 0, v, BB_SYSTEMS_MAX, 0) == BB_OK);
        static char big[8192];
        size_t g = bb_grub_cfg(&bb, 0, "192.168.100.255", big, sizeof big);
        CHECK(g < sizeof big - 1 && strstr(big, "menuentry \"UEFI\"") != NULL);
        CHECK(strstr(big, "--class buchstabe_n {") != NULL);
        fresh();
    }
    /* custom logo and a name without ASCII letters: no class the theme does not have */
    {
        bb_system_t v[2] = {*bb_template_find("windows"), *bb_template_find("linux")};
        strcpy(v[1].logo, "custom3");
        strcpy(v[1].name, "\xc3\x84\xc3\x96");
        CHECK(bb_set_systems(&bb, 0, v, 2, 0) == BB_OK);
        bb_grub_cfg(&bb, 0, "10.0.0.2", cfg, sizeof cfg);
        CHECK(strstr(cfg, "--id linux {") != NULL);
        CHECK(strstr(cfg, "custom3") == NULL && strstr(cfg, "eigen3") == NULL);
        /* the same with the 0.x id */
        strcpy(v[1].logo, "eigen3");
        CHECK(bb_set_systems(&bb, 0, v, 2, 0) == BB_OK);
        bb_grub_cfg(&bb, 0, "10.0.0.2", cfg, sizeof cfg);
        CHECK(strstr(cfg, "--id linux {") != NULL);
        CHECK(strstr(cfg, "custom3") == NULL && strstr(cfg, "eigen3") == NULL);
        fresh();
    }
    /* dangerous characters in the name, a path with spaces is not used */
    bb_system_t s[2] = {*bb_template_find("windows"), *bb_template_find("linux")};
    strcpy(s[1].name, "My \"Linux\" $x");
    strcpy(s[1].efi, "/EFI/a b/x.efi; reboot");
    bb_set_systems(&bb, 0, s, 2, 1);
    bb_grub_cfg(&bb, 0, "10.0.0.2", cfg, sizeof cfg);
    CHECK(strstr(cfg, "menuentry \"My Linux x\" --id linux") != NULL);
    CHECK(strstr(cfg, "reboot") == NULL);
    CHECK(strstr(cfg, "set default=linux") != NULL);
    /* buffer too small */
    char k[32];
    memset(k, 'x', sizeof k);
    bb_grub_cfg(&bb, 0, "x", k, 20);
    CHECK(memchr(k, 0, 20) != NULL && k[20] == 'x');
}

static void test_english(void)
{
    fresh();
    bb_settings_t s = bb.settings;
    s.language = BB_LANG_EN;
    bb_set_settings(&bb, &s);
    bb_pc_seen(&bb, 0, true);
    bb_pc_seen(&bb, 0, false);
    char line[64];
    bb_status_line(&bb, 0, line, sizeof line);
    CHECK(strcmp(line, "Gaming-PC is off") == 0);
    CHECK(strcmp(bb_log_get(&bb, 0)->text, "Gaming-PC is off") == 0);
    char j[1024];
    bb_status_json(&bb, 0, j, sizeof j);
    CHECK(strstr(j, "\"language\":\"en\"") != NULL);
    static char cfg[8192];
    bb_grub_cfg(&bb, 0, "10.0.0.2", cfg, sizeof cfg);
    CHECK(strstr(cfg, "theme-en.txt") != NULL && strstr(cfg, "keine-antwort-en.txt") != NULL);
    s.language = 9;
    bb_set_settings(&bb, &s);
    CHECK(bb.settings.language == BB_LANG_DE);
}

static void test_json_more(void)
{
    two_pcs();
    strcpy(bb.pc[1].name, "Bad \"PC\"");
    char j[2048];
    size_t n = bb_pcs_json(&bb, j, sizeof j);
    CHECK(n > 100 && n < sizeof j);
    CHECK(strstr(j, "\"name\":\"Bad \\\"PC\\\"\"") != NULL);
    CHECK(strstr(j, "\"mac\":\"02:00:00:00:00:01\"") != NULL);
    CHECK(strstr(j, "\"power\":\"unknown\",\"phase\":\"idle\",\"running\":null,\"next\":\"windows\",\"learning\":false,"
                    "\"hidden\":false}") != NULL);
    n = bb_systems_json(&bb, 1, j, sizeof j);
    CHECK(strstr(j, "{\"id\":\"debian\",\"name\":\"Debian\",\"logo\":\"debian\",\"color\":\"#d70a53\","
                    "\"efi\":\"/EFI/debian/shimx64.efi\"}") != NULL);
    n = bb_status_json(&bb, 7, j, sizeof j);
    CHECK(strcmp(j, "null") == 0);
    uint8_t m[6];
    CHECK(bb_mac_parse("02:00:00:0A:0b:01", m) && m[0] == 0x02 && m[3] == 0x0a && m[4] == 0x0b && m[5] == 0x01);
    CHECK(bb_mac_parse("02-b0-07-b0-c5-01", m));
    CHECK(!bb_mac_parse("02:00:00:00:00", m) && !bb_mac_parse("02:00:00:00:00:01:ff", m) && !bb_mac_parse("zz", m));
}

/* A test PC is hidden on the display, GRUB and the run keep working for it */
static void test_hide(void)
{
    two_pcs();
    CHECK(bb_pcs_visible(&bb) == 2 && bb_pc_visible(&bb, 1));
    CHECK(bb_pc_hide(&bb, 1, true) == BB_OK);
    CHECK(bb.pc[1].hidden && !bb_pc_visible(&bb, 1) && bb_pc_visible(&bb, 0));
    CHECK(bb_pcs_visible(&bb) == 1 && bb_first_visible(&bb) == 0);
    /* the last visible one stays */
    CHECK(bb_pc_hide(&bb, 0, true) == BB_ERR_INVALID && !bb.pc[0].hidden);
    CHECK(bb_pc_hide(&bb, 9, true) == BB_ERR_INVALID);
    /* the hidden PC works like any other: GRUB recognises it, the run goes on */
    CHECK(bb_pc_find(&bb, MAC_B, "") == 1);
    bb_pc_seen(&bb, 1, false);
    CHECK(bb_choose(&bb, 1, 0, false) == BB_CHOICE_COUNTDOWN);
    run(3100);
    CHECK(bb.pc[1].phase == BB_PHASE_WAKING && last_wake == 1);
    bb_cancel(&bb, 1);
    char j[2048];
    bb_pcs_json(&bb, j, sizeof j);
    CHECK(strstr(j, "\"pc\":1,") && strstr(j, "\"hidden\":true") && strstr(j, "\"hidden\":false"));
    bb_status_json(&bb, 1, j, sizeof j);
    CHECK(strstr(j, "\"hidden\":true}") != NULL && strstr(j, "\"screensaver_brightness\":10") != NULL);
    /* removing the visible PC: then the hidden one counts as visible */
    CHECK(bb_pc_remove(&bb, 0) == BB_OK);
    CHECK(bb.pc_n == 1 && bb.pc[0].hidden && bb_pc_visible(&bb, 0) && bb_pcs_visible(&bb) == 1);
    CHECK(bb_pc_hide(&bb, 0, false) == BB_OK && !bb.pc[0].hidden);
    /* new PCs are visible */
    CHECK(bb_pc_add(&bb, "New") == 1 && !bb.pc[1].hidden);
}

/* Defaults: countdown 2 s, dimmed screensaver, display off 20 s after it */
static void test_defaults(void)
{
    bb_settings_t s;
    bb_default_settings(&s);
    CHECK(s.countdown_s == 2 && s.screensaver_brightness == 10 && s.screensaver_s == 60 && s.screen_off_s == 20);
    fresh();
    bb_pc_seen(&bb, 0, false);
    CHECK(bb_choose(&bb, 0, O, false) == BB_CHOICE_COUNTDOWN && bb_countdown_left_s(&bb, 0) == 2);
    run(1900);
    CHECK(P0.phase == BB_PHASE_COUNTDOWN && wakes == 0);
    run(200);
    CHECK(P0.phase == BB_PHASE_WAKING && wakes == 1);
    s.screensaver_brightness = 250;
    s.screen_off_s = 9999;
    bb_set_settings(&bb, &s);
    CHECK(bb.settings.screensaver_brightness == 100 && bb.settings.screen_off_s == 3600);
}

/* ---------------------------------------------------------------- Legacy names from 0.x */

/* Custom logo ids: "custom<N>", the 0.x form "eigen<N>" is accepted and mapped */
static void test_custom_logo_ids(void)
{
    CHECK(bb_logo_custom_slot("custom3") == 3 && bb_logo_custom_slot("eigen3") == 3);
    CHECK(bb_logo_custom_slot("custom23") == 23 && bb_logo_custom_slot("eigen0") == 0);
    CHECK(bb_logo_custom_slot("custom") == -1 && bb_logo_custom_slot("eigen") == -1);
    CHECK(bb_logo_custom_slot("custom3x") == -1 && bb_logo_custom_slot("windows") == -1);
    CHECK(bb_logo_custom_slot("") == -1 && bb_logo_custom_slot(NULL) == -1);
    CHECK(bb_logo_is_custom("custom3") && bb_logo_is_custom("eigen12") && !bb_logo_is_custom("windows") &&
          !bb_logo_is_custom("") && !bb_logo_is_custom(NULL));
    char l[BB_LOGO_LEN] = "eigen12";
    bb_logo_normalize(l, sizeof l);
    CHECK(strcmp(l, "custom12") == 0);
    bb_logo_normalize(l, sizeof l);
    CHECK(strcmp(l, "custom12") == 0);
    strcpy(l, "windows");
    bb_logo_normalize(l, sizeof l);
    CHECK(strcmp(l, "windows") == 0);
    strcpy(l, "eigenart");
    bb_logo_normalize(l, sizeof l);
    CHECK(strcmp(l, "eigenart") == 0);
    /* input through the API */
    fresh();
    bb_system_t v[2] = {*bb_template_find("windows"), *bb_template_find("linux")};
    strcpy(v[1].logo, "eigen5");
    CHECK(bb_set_systems(&bb, 0, v, 2, 0) == BB_OK);
    CHECK(strcmp(P0.sys[1].logo, "custom5") == 0);
    char j[1024];
    bb_systems_json(&bb, 0, j, sizeof j);
    CHECK(strstr(j, "\"logo\":\"custom5\"") != NULL && strstr(j, "eigen") == NULL);
    /* a stored table of 0.x (loaded into the PC, then checked) */
    strcpy(P0.sys[0].logo, "eigen7");
    bb_pc_runtime_init(&bb, 0);
    CHECK(strcmp(P0.sys[0].logo, "custom7") == 0 && strcmp(P0.sys[1].logo, "custom5") == 0);
}

/* Request keys: new key first, then the 0.x key */
static void test_legacy_keys(void)
{
    static const char *const PAIRS[][2] = {
        {"immediate", "sofort"},        {"queue", "liste"},
        {"position", "platz"},          {"systems", "systeme"},
        {"id", "kennung"},              {"color", "farbe"},
        {"default", "standard"},        {"hidden", "ausgeblendet"},
        {"brightness", "helligkeit"},   {"screensaver_s", "display_aus_s"},
        {"screensaver_brightness", "schoner_hell"}, {"countdown_s", "wartezeit_s"},
        {"language", "sprache"},        {"password", "passwort"},
        {"kind", "art"},                {"seconds", "sekunden"},
        {"from", "von"},                {"to", "nach"},
    };
    for (size_t i = 0; i < sizeof PAIRS / sizeof PAIRS[0]; i++) {
        const char *old = bb_legacy_key(PAIRS[i][0]);
        CHECK(old && strcmp(old, PAIRS[i][1]) == 0);
    }
    /* unchanged keys have no old name */
    const char *same[] = {"pc", "os", "name", "logo", "mac", "ip", "efi", "ssid", "x", "y", "ms", "grub_timeout_s"};
    for (size_t i = 0; i < sizeof same / sizeof same[0]; i++) CHECK(bb_legacy_key(same[i]) == NULL);
    CHECK(bb_legacy_key(NULL) == NULL && bb_legacy_key("sofort") == NULL);
}

int main(void)
{
    test_button_without_queue_is_windows();
    test_next_start_takes_position_1();
    test_queue_in_order();
    test_tap_countdown_wake();
    test_cancel();
    test_wake_timeout();
    test_tile_while_pc_runs();
    test_tile_while_off_keeps_queue();
    test_insert();
    test_other_os_chosen_in_grub();
    test_queue_move();
    test_default_os_bazzite();
    test_json_and_log();
    test_status_json_values();
    test_started_by_itself_during_countdown();
    test_short_dropout_keeps_system();
    test_report_lost();
    test_templates();
    test_set_systems_follows_id();
    test_systems_locked_while_starting();
    test_load_checks_values();
    test_several_pcs_separate();
    test_pc_find();
    test_learn();
    test_pc_limits_and_remove();
    test_grub_cfg();
    test_english();
    test_json_more();
    test_hide();
    test_defaults();
    test_custom_logo_ids();
    test_legacy_keys();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
