/*
 * MCP server of the box (docs/en/mcp.md): Claude sessions and other MCP clients read the state and edit the queue.
 *
 * Transport "Streamable HTTP" (MCP 2025-06-18) in its smallest form: POST /mcp with exactly one JSON-RPC message,
 * answer as application/json (no SSE, no session id, stateless). GET and DELETE /mcp: 405.
 * Like the rest of the API without login (home network only); requests with a foreign Origin header are rejected
 * (protection against DNS rebinding from the browser).
 *
 * With several PCs every tool takes "pc" (name or number from 0), without it the first PC.
 * The allowed systems are an enum in the schema and come from the system tables of the PCs.
 * Tool and argument names of 0.x are still accepted in tools/call (legacy section below), but not listed.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Trap5
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "bootbox.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"

static const char *TAG = "mcp";

#define MCP_MAX_BODY 8192

static const char *const VERSIONS[] = {"2025-11-25", "2025-06-18", "2025-03-26"};
#define VERSION_DEFAULT "2025-06-18"

/* ------------------------------------------------------------ Legacy names from 0.x (read only) */

/* Tool names of 0.x: accepted in tools/call, not listed in tools/list */
static const char *const LEGACY_TOOLS[][2] = {
    {"queue_set", "warteschlange_setzen"},
    {"queue_insert", "warteschlange_einfuegen"},
    {"queue_remove", "warteschlange_entfernen"},
    {"queue_move", "warteschlange_verschieben"},
    {"start", "starten"},
    {"cancel", "abbrechen"},
};
/* Argument names of 0.x: bb_legacy_key ("queue" -> "liste", "position" -> "platz", "from" -> "von", "to" -> "nach",
   "immediate" -> "sofort") */

static const char *tool_name(const char *name)
{
    for (size_t i = 0; i < sizeof LEGACY_TOOLS / sizeof LEGACY_TOOLS[0]; i++)
        if (strcmp(name, LEGACY_TOOLS[i][1]) == 0) return LEGACY_TOOLS[i][0];
    return name;
}

/* Argument: new name first, then its 0.x name */
static const cJSON *arg(const cJSON *args, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(args, key);
    if (v || !args) return v;
    const char *old = bb_legacy_key(key);
    return old ? cJSON_GetObjectItemCaseSensitive(args, old) : NULL;
}

/* Instructions for the client, with the names of the PCs and their systems. Only with the lock held. */
static void instructions(char *buf, size_t n)
{
    const bb_t *k = &g_core;
    size_t p = (size_t)snprintf(buf, n, "BootBox chooses the operating system for ");
    for (int i = 0; i < k->pc_n && p < n; i++) {
        p += (size_t)snprintf(buf + p, n - p, "%s%s (", i ? (i + 1 == k->pc_n ? " and " : ", ") : "", k->pc[i].name);
        for (int s = 0; s < k->pc[i].sys_n && p < n; s++)
            p += (size_t)snprintf(buf + p, n - p, "%s%s", s ? ", " : "", k->pc[i].sys[s].name);
        if (p < n) p += (size_t)snprintf(buf + p, n - p, ")");
    }
    if (p < n)
        snprintf(buf + p, n - p,
                 ". Rule: every start of a PC (power button, restart, Wake-on-LAN from anyone) gets position 1 of its "
                 "queue, then the queue moves up. If it is empty, the PC starts its default system. The box never "
                 "wakes a PC on its own, only the start tool does. Whoever needs a PC for work under a certain system "
                 "calls start with that system: it wakes the PC and leaves the queue untouched. A raw Wake-on-LAN "
                 "instead consumes position 1. Every tool takes pc (name), without it %s. Read status first.",
                 k->pc[0].name);
}

/* ------------------------------------------------------------ Answers */

static esp_err_t send_answer(httpd_req_t *r, cJSON *answer)
{
    char *t = cJSON_PrintUnformatted(answer);
    cJSON_Delete(answer);
    if (!t) return httpd_resp_send_500(r);
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    esp_err_t e = httpd_resp_sendstr(r, t);
    cJSON_free(t);
    return e;
}

static cJSON *answer_new(const cJSON *id)
{
    cJSON *a = cJSON_CreateObject();
    cJSON_AddStringToObject(a, "jsonrpc", "2.0");
    cJSON_AddItemToObject(a, "id", id ? cJSON_Duplicate(id, true) : cJSON_CreateNull());
    return a;
}

static esp_err_t rpc_error(httpd_req_t *r, const cJSON *id, int code, const char *text)
{
    cJSON *a = answer_new(id);
    cJSON *f = cJSON_AddObjectToObject(a, "error");
    cJSON_AddNumberToObject(f, "code", code);
    cJSON_AddStringToObject(f, "message", text);
    return send_answer(r, a);
}

/* ------------------------------------------------------------ Tools */

typedef struct {
    const char *name;
    const char *title;
    const char *description;
    const char *schema; /* JSON, @OS@ = list of systems, @PC@ = field pc */
    bool read_only;
} tool_t;

#define PC_FIELD "\"pc\":{\"type\":\"string\",\"description\":\"Name of the PC (without it the first one)\"}"

static const tool_t TOOLS[] = {
    {"status", "Read state",
     "State of the box and the PCs: whether a PC is on, which system runs, what the next start gets, the queue and "
     "whether the box is waking a PC right now. Without pc for all PCs.",
     "{\"type\":\"object\",\"properties\":{@PC@}}", true},
    {"queue_set", "Replace queue",
     "Replaces the whole queue of a PC. The next start gets position 1. An empty list clears it, then the default "
     "system starts again. At most 8 entries.",
     "{\"type\":\"object\",\"properties\":{\"queue\":{\"type\":\"array\",\"maxItems\":8,\"items\":{\"type\":\"string\","
     "\"enum\":@OS@}},@PC@},\"required\":[\"queue\"]}",
     false},
    {"queue_insert", "Add to queue",
     "Inserts a system into the queue, without position at the end. Position 1 = at the next start.",
     "{\"type\":\"object\",\"properties\":{\"os\":{\"type\":\"string\",\"enum\":@OS@},\"position\":{\"type\":\"integer\","
     "\"minimum\":1,\"maximum\":8,\"description\":\"1 = next start; without it at the end\"},@PC@},\"required\":[\"os\"]}",
     false},
    {"queue_remove", "Remove from queue", "Removes the entry at this position (1 = next start).",
     "{\"type\":\"object\",\"properties\":{\"position\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":8},@PC@},"
     "\"required\":[\"position\"]}",
     false},
    {"queue_move", "Move within queue", "Moves an entry from one position to another (both from 1).",
     "{\"type\":\"object\",\"properties\":{\"from\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":8},\"to\":{"
     "\"type\":\"integer\",\"minimum\":1,\"maximum\":8},@PC@},\"required\":[\"from\",\"to\"]}",
     false},
    {"start", "Start system",
     "If the PC is off: wakes it over Wake-on-LAN and starts exactly this system; the queue stays untouched. If it "
     "is on: the system goes to position 1 and starts at the next start (the box cannot restart a running PC). "
     "immediate=false first runs the countdown on the display (can be cancelled).",
     "{\"type\":\"object\",\"properties\":{\"os\":{\"type\":\"string\",\"enum\":@OS@},\"immediate\":{\"type\":\"boolean\","
     "\"default\":true},@PC@},\"required\":[\"os\"]}",
     false},
    {"cancel", "Cancel countdown", "Cancels a running countdown of the box before it wakes the PC.",
     "{\"type\":\"object\",\"properties\":{@PC@}}", false},
};
#define N_TOOLS (sizeof TOOLS / sizeof TOOLS[0])

/* Ids of all systems of all PCs as a JSON list, without duplicates. Only with the lock held. */
static void os_list(char *buf, size_t n)
{
    size_t p = (size_t)snprintf(buf, n, "[");
    int k = 0;
    for (int i = 0; i < g_core.pc_n; i++)
        for (int s = 0; s < g_core.pc[i].sys_n; s++) {
            const char *id = g_core.pc[i].sys[s].id;
            bool twice = false;
            for (int i2 = 0; i2 <= i && !twice; i2++)
                for (int s2 = 0; s2 < (i2 == i ? s : g_core.pc[i2].sys_n); s2++)
                    if (strcmp(g_core.pc[i2].sys[s2].id, id) == 0) twice = true;
            if (!twice && p < n) p += (size_t)snprintf(buf + p, n - p, "%s\"%s\"", k++ ? "," : "", id);
        }
    if (p < n) snprintf(buf + p, n - p, "]");
}

/* Fill the schema: @OS@ (list of systems) and @PC@ (field pc) */
static void fill(char *out, size_t n, const char *tmpl, const char *os, const char *pc)
{
    size_t p = 0;
    for (const char *v = tmpl; *v && p + 1 < n;) {
        const char *ins = strncmp(v, "@OS@", 4) == 0 ? os : strncmp(v, "@PC@", 4) == 0 ? pc : NULL;
        if (ins) {
            size_t l = strlen(ins);
            if (p + l >= n) break;
            memcpy(out + p, ins, l);
            p += l;
            v += 4;
        } else {
            out[p++] = *v++;
        }
    }
    out[p] = 0;
}

static cJSON *tool_list(void)
{
    char list[BB_PC_MAX * BB_SYSTEMS_MAX * (BB_ID_LEN + 3) + 4] = "[]";
    if (bb_lock()) {
        os_list(list, sizeof list);
        bb_unlock();
    }
    cJSON *l = cJSON_CreateArray();
    char *schema = malloc(1400);
    for (size_t i = 0; schema && i < N_TOOLS; i++) {
        const tool_t *w = &TOOLS[i];
        fill(schema, 1400, w->schema, list, PC_FIELD);
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "name", w->name);
        cJSON_AddStringToObject(o, "title", w->title);
        cJSON_AddStringToObject(o, "description", w->description);
        cJSON *s = cJSON_Parse(schema);
        if (!s) {
            ESP_LOGE(TAG, "Schema of %s broken", w->name);
            s = cJSON_Parse("{\"type\":\"object\"}");
        }
        cJSON_AddItemToObject(o, "inputSchema", s);
        cJSON *an = cJSON_AddObjectToObject(o, "annotations");
        cJSON_AddBoolToObject(an, "readOnlyHint", w->read_only);
        cJSON_AddBoolToObject(an, "destructiveHint", false);
        cJSON_AddBoolToObject(an, "openWorldHint", false);
        cJSON_AddItemToArray(l, o);
    }
    free(schema);
    return l;
}

#define ADD(...)                                                                          \
    do {                                                                                  \
        if (p < n) {                                                                      \
            int z_ = snprintf(buf + p, n - p, __VA_ARGS__);                               \
            if (z_ > 0) p += (size_t)z_;                                                  \
        }                                                                                 \
    } while (0)

/* State of a PC as a short text. Only call with the lock held. */
static size_t pc_text(int pc, char *buf, size_t n)
{
    const bb_t *b = &g_core;
    const bb_pc_t *k = &b->pc[pc];
    size_t p = 0;
    if (k->power == BB_POWER_ON) {
        if (k->running != BB_OS_NONE) ADD("%s is on, running %s.", k->name, bb_os_name(b, pc, k->running));
        else ADD("%s is on.", k->name);
    } else if (k->power == BB_POWER_OFF) {
        ADD("%s is off.", k->name);
    } else {
        ADD("State of %s not known yet.", k->name);
    }
    switch (k->phase) {
    case BB_PHASE_COUNTDOWN:
        ADD(" Box: countdown %d s, then it wakes %s for %s.", bb_countdown_left_s(b, pc), k->name, bb_os_name(b, pc, k->target));
        break;
    case BB_PHASE_WAKING: ADD(" Box is waking %s for %s right now.", k->name, bb_os_name(b, pc, k->target)); break;
    case BB_PHASE_FETCHED: ADD(" GRUB has fetched %s, %s is starting.", bb_os_name(b, pc, k->target), k->name); break;
    default: break;
    }
    ADD(" Next start: %s.", bb_os_name(b, pc, bb_next_os(b, pc)));
    if (k->queue_n == 0) {
        ADD(" Queue empty (default: %s).", bb_os_name(b, pc, k->default_os));
    } else {
        ADD(" Queue:");
        for (int i = 0; i < k->queue_n; i++)
            ADD(" %d. %s%s", i + 1, bb_os_name(b, pc, k->queue[i]), i + 1 < k->queue_n ? "," : ".");
        ADD(" Then: %s.", bb_os_name(b, pc, k->default_os));
    }
    ADD(" Systems:");
    for (int i = 0; i < k->sys_n; i++) ADD(" %s (%s)%s", k->sys[i].name, k->sys[i].id, i + 1 < k->sys_n ? "," : ".");
    if (k->hidden) ADD(" Test PC, hidden on the display.");
    return p;
}

/* pc < 0: all PCs */
static void state_text(int pc, char *buf, size_t n)
{
    size_t p = 0;
    for (int i = 0; i < g_core.pc_n; i++) {
        if (pc >= 0 && i != pc) continue;
        if (p) ADD("\n");
        if (p < n) p += pc_text(i, buf + p, n - p);
    }
    ADD("\n\n");
    if (p < n) p += bb_status_json(&g_core, pc < 0 ? 0 : pc, buf + p, n - p);
}
#undef ADD

/* "pc": name or number; missing: the first PC (for status: all) */
static int pc_arg(const cJSON *args, int missing)
{
    const cJSON *o = cJSON_GetObjectItemCaseSensitive(args, "pc");
    if (cJSON_IsNumber(o)) return o->valueint >= 0 && o->valueint < g_core.pc_n ? o->valueint : -2;
    if (!cJSON_IsString(o) || !o->valuestring[0]) return missing;
    for (int i = 0; i < g_core.pc_n; i++)
        if (strcasecmp(g_core.pc[i].name, o->valuestring) == 0) return i;
    char *end = NULL;
    long z = strtol(o->valuestring, &end, 10);
    if (end && !*end && z >= 0 && z < g_core.pc_n) return (int)z;
    return -2;
}

static bb_os_t os_arg(int pc, const cJSON *args, const char *key)
{
    const cJSON *o = arg(args, key);
    return cJSON_IsString(o) ? bb_os_from_id(&g_core, pc, o->valuestring) : BB_OS_NONE;
}

static int int_arg(const cJSON *args, const char *key, int otherwise)
{
    const cJSON *o = arg(args, key);
    return cJSON_IsNumber(o) ? o->valueint : otherwise;
}

static const char *os_error(int pc, char *buffer, size_t n)
{
    size_t p = (size_t)snprintf(buffer, n, "os must be one of:");
    for (int i = 0; i < g_core.pc[pc].sys_n && p < n; i++)
        p += (size_t)snprintf(buffer + p, n - p, " %s", g_core.pc[pc].sys[i].id);
    return buffer;
}

/* Runs the tool (new name). Returns an error text or NULL; msg gets the sentence before the state. */
static const char *run_tool(const char *name, const cJSON *args, char *msg, size_t n, int *pc_out, char *ebuf, size_t en)
{
    bb_t *k = &g_core;
    msg[0] = 0;
    bool is_status = strcmp(name, "status") == 0;
    int pc = pc_arg(args, is_status ? -1 : 0);
    *pc_out = pc;
    if (pc == -2) return "No such PC";
    if (is_status) return NULL;
    const bb_pc_t *p = &k->pc[pc];

    if (strcmp(name, "queue_set") == 0) {
        const cJSON *l = arg(args, "queue");
        if (!cJSON_IsArray(l)) return "queue missing";
        if (cJSON_GetArraySize(l) > BB_QUEUE_MAX) return "at most 8 entries";
        bb_os_t list[BB_QUEUE_MAX];
        int m = 0;
        const cJSON *e;
        cJSON_ArrayForEach(e, l)
        {
            bb_os_t o = cJSON_IsString(e) ? bb_os_from_id(k, pc, e->valuestring) : BB_OS_NONE;
            if (o == BB_OS_NONE) return os_error(pc, ebuf, en);
            list[m++] = o;
        }
        bb_queue_set(k, pc, list, m);
        bb_log(k, bb_tx(k, "%s: Warteschlange per MCP gesetzt (%d)", "%s: queue set over MCP (%d)"), p->name, m);
        snprintf(msg, n, "Queue set.");
        return NULL;
    }
    if (strcmp(name, "queue_insert") == 0) {
        bb_os_t os = os_arg(pc, args, "os");
        if (os == BB_OS_NONE) return os_error(pc, ebuf, en);
        int position = int_arg(args, "position", 0);
        if (position < 0 || position > BB_QUEUE_MAX) return "position must be 1 to 8";
        if (!bb_queue_insert(k, pc, position ? position - 1 : BB_QUEUE_MAX, os)) return "Queue is full";
        snprintf(msg, n, "%s inserted.", bb_os_name(k, pc, os));
        return NULL;
    }
    if (strcmp(name, "queue_remove") == 0) {
        int position = int_arg(args, "position", 0);
        if (position < 1 || position > p->queue_n) return "No such position";
        bb_os_t os = p->queue[position - 1];
        bb_queue_remove(k, pc, position - 1);
        snprintf(msg, n, "%s removed from position %d.", bb_os_name(k, pc, os), position);
        return NULL;
    }
    if (strcmp(name, "queue_move") == 0) {
        int from = int_arg(args, "from", 0), to = int_arg(args, "to", 0);
        if (from < 1 || from > p->queue_n || to < 1 || to > p->queue_n) return "No such position";
        bb_queue_move(k, pc, from - 1, to - 1);
        snprintf(msg, n, "Moved.");
        return NULL;
    }
    if (strcmp(name, "start") == 0) {
        bb_os_t os = os_arg(pc, args, "os");
        if (os == BB_OS_NONE) return os_error(pc, ebuf, en);
        bool immediate = !cJSON_IsFalse(arg(args, "immediate"));
        switch (bb_choose(k, pc, os, immediate)) {
        case BB_CHOICE_COUNTDOWN:
            snprintf(msg, n, immediate ? "Box is waking %s for %s." : "Countdown running, then %s for %s.", p->name,
                     bb_os_name(k, pc, os));
            return NULL;
        case BB_CHOICE_QUEUED:
            snprintf(msg, n, "%s is already running: %s is at position 1 and starts at the next start.", p->name,
                     bb_os_name(k, pc, os));
            return NULL;
        case BB_CHOICE_BUSY: return "The box is already waking this PC";
        case BB_CHOICE_FULL: return "The PC is running and the queue is full";
        default: return "Invalid choice";
        }
    }
    if (strcmp(name, "cancel") == 0) {
        if (p->phase != BB_PHASE_COUNTDOWN) return "No countdown running";
        bb_cancel(k, pc);
        snprintf(msg, n, "Cancelled.");
        return NULL;
    }
    return "";
}

static bool tool_known(const char *name)
{
    for (size_t i = 0; i < N_TOOLS; i++)
        if (strcmp(TOOLS[i].name, name) == 0) return true;
    return false;
}

static esp_err_t tool_call(httpd_req_t *r, const cJSON *id, const cJSON *params)
{
    const cJSON *nm = cJSON_GetObjectItemCaseSensitive(params, "name");
    const char *name = cJSON_IsString(nm) ? tool_name(nm->valuestring) : NULL;
    if (!name || !tool_known(name)) return rpc_error(r, id, -32602, "Unknown tool");
    const cJSON *args = cJSON_GetObjectItemCaseSensitive(params, "arguments");
    static char text[3000];
    char msg[200], ebuf[160];
    int pc = 0;
    const char *err = "Box is busy";
    if (bb_lock()) {
        err = run_tool(name, args, msg, sizeof msg, &pc, ebuf, sizeof ebuf);
        if (!err) {
            size_t p = (size_t)snprintf(text, sizeof text, "%s%s", msg, msg[0] ? " " : "");
            state_text(pc, text + p, sizeof text - p);
        }
        bb_unlock();
    }
    cJSON *a = answer_new(id);
    cJSON *res = cJSON_AddObjectToObject(a, "result");
    cJSON *content = cJSON_AddArrayToObject(res, "content");
    cJSON *t = cJSON_CreateObject();
    cJSON_AddStringToObject(t, "type", "text");
    cJSON_AddStringToObject(t, "text", err ? err : text);
    cJSON_AddItemToArray(content, t);
    cJSON_AddBoolToObject(res, "isError", err != NULL);
    if (!err) ESP_LOGI(TAG, "Tool %s", name);
    return send_answer(r, a);
}

/* ------------------------------------------------------------ HTTP */

static bool origin_allowed(httpd_req_t *r)
{
    char origin[96], host[64];
    if (httpd_req_get_hdr_value_str(r, "Origin", origin, sizeof origin) != ESP_OK) return true; /* not a browser */
    if (httpd_req_get_hdr_value_str(r, "Host", host, sizeof host) != ESP_OK) return false;
    const char *o = origin;
    if (strncmp(o, "http://", 7) == 0) o += 7;
    else if (strncmp(o, "https://", 8) == 0) o += 8;
    return strcmp(o, host) == 0;
}

esp_err_t mcp_post(httpd_req_t *r)
{
    if (!origin_allowed(r)) {
        httpd_resp_set_status(r, "403 Forbidden");
        return httpd_resp_sendstr(r, "foreign origin");
    }
    if (r->content_len <= 0 || r->content_len > MCP_MAX_BODY) return rpc_error(r, NULL, -32600, "Empty or too large request");
    char *b = calloc(1, (size_t)r->content_len + 1);
    if (!b) return httpd_resp_send_500(r);
    int got = 0;
    while (got < r->content_len) {
        int k = httpd_req_recv(r, b + got, (size_t)(r->content_len - got));
        if (k <= 0) {
            free(b);
            return ESP_FAIL;
        }
        got += k;
    }
    cJSON *j = cJSON_Parse(b);
    free(b);
    if (!j) return rpc_error(r, NULL, -32700, "Not valid JSON");
    if (!cJSON_IsObject(j)) {
        cJSON_Delete(j);
        return rpc_error(r, NULL, -32600, "Exactly one JSON-RPC message expected");
    }
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(j, "id");
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(j, "method");
    const cJSON *params = cJSON_GetObjectItemCaseSensitive(j, "params");
    esp_err_t e;

    if (!cJSON_IsString(m)) {
        /* answer of the client to a server request (there are none here) or nonsense */
        httpd_resp_set_status(r, id ? "202 Accepted" : "400 Bad Request");
        e = httpd_resp_send(r, NULL, 0);
    } else if (!id) {
        /* notification (notifications/initialized, cancelled ...): only acknowledge */
        httpd_resp_set_status(r, "202 Accepted");
        e = httpd_resp_send(r, NULL, 0);
    } else if (strcmp(m->valuestring, "initialize") == 0) {
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(params, "protocolVersion");
        const char *version = VERSION_DEFAULT;
        for (size_t i = 0; cJSON_IsString(v) && i < sizeof VERSIONS / sizeof VERSIONS[0]; i++)
            if (strcmp(v->valuestring, VERSIONS[i]) == 0) version = VERSIONS[i];
        cJSON *a = answer_new(id);
        cJSON *res = cJSON_AddObjectToObject(a, "result");
        cJSON_AddStringToObject(res, "protocolVersion", version);
        cJSON *cap = cJSON_AddObjectToObject(res, "capabilities");
        cJSON *tools = cJSON_AddObjectToObject(cap, "tools");
        cJSON_AddBoolToObject(tools, "listChanged", false);
        cJSON *info = cJSON_AddObjectToObject(res, "serverInfo");
        cJSON_AddStringToObject(info, "name", "bootbox");
        cJSON_AddStringToObject(info, "title", "BootBox");
        cJSON_AddStringToObject(info, "version", esp_app_get_description()->version);
        char *ins = malloc(1200);
        if (ins && bb_lock()) {
            instructions(ins, 1200);
            bb_unlock();
            cJSON_AddStringToObject(res, "instructions", ins);
        }
        free(ins);
        e = send_answer(r, a);
    } else if (strcmp(m->valuestring, "ping") == 0) {
        cJSON *a = answer_new(id);
        cJSON_AddObjectToObject(a, "result");
        e = send_answer(r, a);
    } else if (strcmp(m->valuestring, "tools/list") == 0) {
        cJSON *a = answer_new(id);
        cJSON *res = cJSON_AddObjectToObject(a, "result");
        cJSON_AddItemToObject(res, "tools", tool_list());
        e = send_answer(r, a);
    } else if (strcmp(m->valuestring, "tools/call") == 0) {
        e = tool_call(r, id, params);
    } else {
        e = rpc_error(r, id, -32601, "Method not found");
    }
    cJSON_Delete(j);
    return e;
}

esp_err_t mcp_get(httpd_req_t *r)
{
    /* no SSE stream from the server */
    httpd_resp_set_status(r, "405 Method Not Allowed");
    httpd_resp_set_hdr(r, "Allow", "POST");
    return httpd_resp_send(r, NULL, 0);
}
