// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_tool.c
 * @brief Unit tests for the compiled EAI tool registry (eai_common)
 */
#include <stdio.h>
#include <string.h>
#include "eai/common.h"
#include "eai/tools_builtin.h"
#include "test_net_util.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while (0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while (0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while (0)

static eai_status_t mock_exec(const eai_kv_t *args, int arg_count,
                              eai_tool_result_t *result)
{
    if (arg_count > 0 && args && args[0].key && args[0].value) {
        snprintf(result->data, sizeof(result->data), "%s=%s",
                 args[0].key, args[0].value);
    } else {
        snprintf(result->data, sizeof(result->data), "mock_result");
    }
    result->len = strlen(result->data);
    return EAI_OK;
}

static eai_status_t failing_exec(const eai_kv_t *args, int arg_count,
                                 eai_tool_result_t *result)
{
    (void)args;
    (void)arg_count;
    (void)result;
    return EAI_ERR_PERMISSION;
}

static void test_registry_init(void)
{
    TEST(registry_init);
    static eai_tool_registry_t reg;
    reg.count = 42;
    if (eai_tool_registry_init(&reg) != EAI_OK || reg.count != 0) {
        FAIL("init did not reset registry"); return;
    }
    if (eai_tool_registry_init(NULL) != EAI_ERR_INVALID) {
        FAIL("NULL init should return EAI_ERR_INVALID"); return;
    }
    PASS();
}

static void test_register_and_duplicate_rejected(void)
{
    TEST(register_and_duplicate_rejected);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    eai_tool_t tool = {0};
    snprintf(tool.name, sizeof(tool.name), "file_read");
    tool.description = "Read a file";
    tool.exec = mock_exec;

    if (eai_tool_register(&reg, &tool) != EAI_OK || reg.count != 1) {
        FAIL("initial register failed"); return;
    }
    if (eai_tool_register(&reg, &tool) != EAI_ERR_INVALID || reg.count != 1) {
        FAIL("duplicate tool name was not rejected"); return;
    }
    if (eai_tool_register(&reg, NULL) != EAI_ERR_INVALID ||
        eai_tool_register(NULL, &tool) != EAI_ERR_INVALID) {
        FAIL("NULL argument should return EAI_ERR_INVALID"); return;
    }
    PASS();
}

static void test_register_capacity(void)
{
    TEST(register_capacity);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    for (int i = 0; i < EAI_TOOL_REGISTRY_MAX; i++) {
        eai_tool_t tool = {0};
        snprintf(tool.name, sizeof(tool.name), "tool_%d", i);
        tool.exec = mock_exec;
        if (eai_tool_register(&reg, &tool) != EAI_OK) {
            FAIL("register within capacity failed"); return;
        }
    }
    if (reg.count != EAI_TOOL_REGISTRY_MAX) {
        FAIL("unexpected count at capacity"); return;
    }

    eai_tool_t extra = {0};
    snprintf(extra.name, sizeof(extra.name), "tool_overflow");
    extra.exec = mock_exec;
    if (eai_tool_register(&reg, &extra) != EAI_ERR_NOMEM) {
        FAIL("expected EAI_ERR_NOMEM when registry full"); return;
    }
    PASS();
}

static void test_find_tool(void)
{
    TEST(find_tool);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    eai_tool_t tool = {0};
    snprintf(tool.name, sizeof(tool.name), "search");
    tool.exec = mock_exec;
    eai_tool_register(&reg, &tool);

    eai_tool_t *found = eai_tool_find(&reg, "search");
    if (!found || strcmp(found->name, "search") != 0) {
        FAIL("registered tool not found"); return;
    }
    if (eai_tool_find(&reg, "nonexistent") != NULL ||
        eai_tool_find(&reg, NULL) != NULL ||
        eai_tool_find(NULL, "search") != NULL) {
        FAIL("expected NULL for missing or invalid lookup"); return;
    }
    PASS();
}

static void test_exec_tool_and_errors(void)
{
    TEST(exec_tool_and_errors);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    eai_tool_t tool = {0};
    snprintf(tool.name, sizeof(tool.name), "exec_test");
    tool.exec = mock_exec;
    eai_tool_register(&reg, &tool);

    eai_tool_t *found = eai_tool_find(&reg, "exec_test");
    eai_tool_result_t result;
    memset(&result, 0xAA, sizeof(result));
    eai_kv_t args[] = { { .key = "path", .value = "/etc/hosts" } };

    if (eai_tool_exec(found, args, 1, &result) != EAI_OK) {
        FAIL("exec_test failed"); return;
    }
    if (result.status != EAI_OK || strcmp(result.data, "path=/etc/hosts") != 0) {
        FAIL("unexpected result payload or status"); return;
    }

    eai_tool_t no_fn = {0};
    snprintf(no_fn.name, sizeof(no_fn.name), "no_exec");
    if (eai_tool_exec(&no_fn, NULL, 0, &result) != EAI_ERR_UNSUPPORTED) {
        FAIL("missing exec fn should return EAI_ERR_UNSUPPORTED"); return;
    }

    eai_tool_t fail_tool = {0};
    snprintf(fail_tool.name, sizeof(fail_tool.name), "fail_exec");
    fail_tool.exec = failing_exec;
    if (eai_tool_exec(&fail_tool, NULL, 0, &result) != EAI_ERR_PERMISSION ||
        result.status != EAI_ERR_PERMISSION) {
        FAIL("tool error status not propagated to result.status"); return;
    }

    if (eai_tool_exec(NULL, NULL, 0, &result) != EAI_ERR_INVALID ||
        eai_tool_exec(found, NULL, 0, NULL) != EAI_ERR_INVALID) {
        FAIL("NULL tool or result should return EAI_ERR_INVALID"); return;
    }
    PASS();
}

static void test_tool_param_types_and_constants(void)
{
    TEST(tool_param_types_and_constants);
    if (EAI_PARAM_STRING != 0 || EAI_PARAM_INT != 1 || EAI_PARAM_FLOAT != 2 ||
        EAI_PARAM_BOOL != 3 || EAI_PARAM_BYTES != 4) {
        FAIL("unexpected eai_param_type_t values"); return;
    }
    if (EAI_TOOL_MAX_PARAMS != 16 || EAI_TOOL_MAX_PERMISSIONS != 8 ||
        EAI_TOOL_NAME_MAX != 64 || EAI_TOOL_REGISTRY_MAX != 64) {
        FAIL("unexpected tool constants"); return;
    }
    PASS();
}

static void test_builtin_tools_register_linkage(void)
{
    TEST(builtin_tools_register_linkage);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    if (eai_tools_register_builtins(&reg) != EAI_OK) {
        FAIL("eai_tools_register_builtins failed");
        return;
    }
    if (!eai_tool_find(&reg, "mqtt.publish") ||
        !eai_tool_find(&reg, "device.read_sensor")) {
        FAIL("expected builtin tools missing after registration");
        return;
    }
    /* http.get is only registered when host sockets exist; on a
       Generic/bare-metal target eai_tools_register_builtins() omits it. */
#ifdef EAI_HAS_HOST_SOCKETS
    if (!eai_tool_find(&reg, "http.get")) {
        FAIL("http.get missing despite EAI_HAS_HOST_SOCKETS");
        return;
    }
#else
    if (eai_tool_find(&reg, "http.get")) {
        FAIL("http.get registered without EAI_HAS_HOST_SOCKETS");
        return;
    }
#endif
    PASS();
}

/* ---- Built-in tools (common/src/tools_builtin.c) ---- */

#ifdef EAI_HAS_HOST_SOCKETS
#define BUILTIN_COUNT 7
#else
#define BUILTIN_COUNT 6
#endif

static void test_builtins_register_errors(void)
{
    TEST(builtins_register_errors);
    static eai_tool_registry_t reg;
    if (eai_tools_register_builtins(NULL) != EAI_ERR_INVALID) {
        FAIL("NULL registry should return EAI_ERR_INVALID"); return;
    }

    eai_tool_registry_init(&reg);
    if (eai_tools_register_builtins(&reg) != EAI_OK || reg.count != BUILTIN_COUNT) {
        FAIL("unexpected builtin count"); return;
    }
    /* A second registration hits the duplicate check on the first tool. */
    if (eai_tools_register_builtins(&reg) != EAI_ERR_INVALID || reg.count != BUILTIN_COUNT) {
        FAIL("duplicate builtin registration not reported"); return;
    }

    /* A registry one slot short of the builtins: the last one hits NOMEM. */
    eai_tool_registry_init(&reg);
    for (int i = 0; i < EAI_TOOL_REGISTRY_MAX - (BUILTIN_COUNT - 1); i++) {
        eai_tool_t t = {0};
        snprintf(t.name, sizeof(t.name), "filler_%d", i);
        t.exec = mock_exec;
        eai_tool_register(&reg, &t);
    }
    if (eai_tools_register_builtins(&reg) != EAI_ERR_NOMEM ||
        reg.count != EAI_TOOL_REGISTRY_MAX) {
        FAIL("full registry not reported as EAI_ERR_NOMEM"); return;
    }
    PASS();
}

static void test_builtins_declared_contract(void)
{
    TEST(builtins_declared_contract);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);
    eai_tools_register_builtins(&reg);

    static const struct { const char *name, *perm, *required; } want[] = {
        { "mqtt.publish",       "mqtt:write",       "topic,payload" },
        { "device.read_sensor", "sensor:read",      "sensor_id" },
        { "preference.set",     "preference:write", "key,value" },
        { "preference.get",     "preference:read",  "key" },
        { "feedback.record",    "feedback:write",   "score" },
        { "model.status",       "model:read",       "" },
#ifdef EAI_HAS_HOST_SOCKETS
        { "http.get",           "network:http",     "url" },
#endif
    };
    for (size_t i = 0; i < sizeof(want) / sizeof(want[0]); i++) {
        eai_tool_t *t = eai_tool_find(&reg, want[i].name);
        if (!t || !t->exec || !t->description) {
            printf("[%s] ", want[i].name); FAIL("builtin missing or incomplete"); return;
        }
        if (t->permission_count != 1 || strcmp(t->permissions[0], want[i].perm) != 0) {
            printf("[%s] ", want[i].name); FAIL("wrong declared permission"); return;
        }
        char req[64] = "";
        for (int p = 0; p < t->param_count; p++) {
            if (!t->params[p].required) continue;
            if (req[0]) strcat(req, ",");
            strcat(req, t->params[p].name);
        }
        if (strcmp(req, want[i].required) != 0) {
            printf("[%s] ", want[i].name); FAIL("wrong required params"); return;
        }
    }
    PASS();
}

/* Run builtin `name` with `args`; expect `want` and, for errors, an "error:"
 * or {"status":0,...} message whose len matches. */
static int run_builtin(eai_tool_registry_t *reg, const char *name,
                       const eai_kv_t *args, int n, eai_status_t want,
                       eai_tool_result_t *res)
{
    eai_tool_t *t = eai_tool_find(reg, name);
    if (!t) return 0;
    memset(res, 0xAA, sizeof(*res));
    if (eai_tool_exec(t, args, n, res) != want || res->status != want) return 0;
    if (strlen(res->data) != res->len) return 0;
    return 1;
}

static void test_builtins_reject_missing_required_args(void)
{
    TEST(builtins_reject_missing_required_args);
    static eai_tool_registry_t reg;
    static eai_tool_result_t res;
    eai_tool_registry_init(&reg);
    eai_tools_register_builtins(&reg);

    const eai_kv_t topic_only[]   = { { "topic", "plant/line1" }, { "qos", "1" } };
    const eai_kv_t payload_only[] = { { "payload", "42" } };
    const eai_kv_t type_only[]    = { { "type", "temperature" } };
    const eai_kv_t key_only[]     = { { "key", "units" } };
    const eai_kv_t value_only[]   = { { "value", "metric" } };
    const eai_kv_t context_only[] = { { "context", "answer was wrong" } };
    const eai_kv_t timeout_only[] = { { "timeout", "100" } };

    const struct { const char *tool; const eai_kv_t *args; int n; } cases[] = {
        { "mqtt.publish",       topic_only,   2 },
        { "mqtt.publish",       payload_only, 1 },
        { "mqtt.publish",       NULL,         0 },
        { "device.read_sensor", type_only,    1 },
        { "preference.set",     key_only,     1 },
        { "preference.set",     value_only,   1 },
        { "preference.get",     value_only,   1 },
        { "feedback.record",    context_only, 1 },
#ifdef EAI_HAS_HOST_SOCKETS
        { "http.get",           timeout_only, 1 },
#endif
    };
    (void)timeout_only;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        if (!run_builtin(&reg, cases[i].tool, cases[i].args, cases[i].n,
                         EAI_ERR_INVALID, &res) ||
            strncmp(res.data, "error: ", 7) != 0) {
            printf("[%s #%u] ", cases[i].tool, (unsigned)i);
            FAIL("missing required arg not rejected with an error message"); return;
        }
    }
    PASS();
}

#ifdef EAI_HAS_HOST_SOCKETS
typedef struct {
    eai_test_sock_t listen_sock;
    const char     *reply;
    char            request[1024];
} http_srv_t;

static EAI_TEST_THREAD_RET_TYPE EAI_TEST_THREAD_CALL http_srv_thread(void *arg)
{
    http_srv_t *srv = (http_srv_t *)arg;
    eai_test_sock_t c = eai_test_wait_accept(srv->listen_sock, 5000, NULL);
    if (c != EAI_TEST_SOCK_INVALID) {
        size_t got = 0;
        while (got < sizeof(srv->request) - 1 && !strstr(srv->request, "\r\n\r\n")) {
            int n = recv(c, srv->request + got, (int)(sizeof(srv->request) - 1 - got), 0);
            if (n <= 0) break;
            got += (size_t)n;
            srv->request[got] = '\0';
        }
        send(c, srv->reply, (int)strlen(srv->reply), 0);
        eai_test_sock_close(c);
    }
    eai_test_sock_close(srv->listen_sock);
    return EAI_TEST_THREAD_RET;
}

/* Serve one canned `reply` and run http.get on http://127.0.0.1:<port><path>. */
static eai_status_t http_get_loopback(eai_tool_registry_t *reg, const char *path,
                                      const char *reply, http_srv_t *srv,
                                      eai_tool_result_t *res)
{
    memset(srv, 0, sizeof(*srv));
    srv->reply = reply;
    int port = 0;
    srv->listen_sock = eai_test_start_loopback_listener(&port, 0);
    if (srv->listen_sock == EAI_TEST_SOCK_INVALID) return EAI_ERR_IO;
    eai_test_thread_t th;
    if (eai_test_thread_start(&th, http_srv_thread, srv) != 0) {
        eai_test_sock_close(srv->listen_sock);
        return EAI_ERR_IO;
    }
    char url[128];
    snprintf(url, sizeof(url), "http://127.0.0.1:%d%s", port, path);
    eai_kv_t args[] = { { "url", url } };
    memset(res, 0, sizeof(*res));
    eai_status_t st = eai_tool_exec(eai_tool_find(reg, "http.get"), args, 1, res);
    eai_test_thread_join(th);
    return st;
}

#define REQ1 "GET /api/v1/status?x=1 HTTP/1.1\r\n"
#define REQ2 "GET / HTTP/1.1\r\n"

static void test_http_get_loopback(void)
{
    TEST(http_get_loopback);
    static eai_tool_registry_t reg;
    static eai_tool_result_t res;
    static http_srv_t srv;
    eai_tool_registry_init(&reg);
    eai_tools_register_builtins(&reg);

    eai_status_t st = http_get_loopback(&reg, "/api/v1/status?x=1",
        "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello", &srv, &res);
    if (st != EAI_OK) { FAIL("http.get against loopback failed"); return; }
    if (strncmp(srv.request, REQ1, strlen(REQ1)) != 0 ||
        !strstr(srv.request, "\r\nConnection: close\r\n")) {
        FAIL("request line or Connection header wrong"); return;
    }
    if (!strstr(res.data, "\"status\":200") || !strstr(res.data, "\"body_len\":5") ||
        !strstr(res.data, "\"body\":\"hello\"") || res.len != strlen(res.data)) {
        FAIL("status/body not reported"); return;
    }

    /* No path in the URL requests "/"; a non-2xx status is reported, not hidden. */
    st = http_get_loopback(&reg, "",
        "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", &srv, &res);
    if (st != EAI_OK || strncmp(srv.request, REQ2, strlen(REQ2)) != 0) {
        FAIL("URL without path did not request /"); return;
    }
    if (!strstr(res.data, "\"status\":404") || !strstr(res.data, "\"body_len\":0")) {
        FAIL("404 status not reported"); return;
    }
    PASS();
}

static void test_http_get_errors(void)
{
    TEST(http_get_https_and_refused);
    static eai_tool_registry_t reg;
    static eai_tool_result_t res;
    eai_tool_registry_init(&reg);
    eai_tools_register_builtins(&reg);

    const eai_kv_t https[] = { { "url", "https://127.0.0.1/" } };
    if (!run_builtin(&reg, "http.get", https, 1, EAI_ERR_UNSUPPORTED, &res) ||
        !strstr(res.data, "TLS")) {
        FAIL("https URL not refused as unsupported"); return;
    }

    int port = 0;
    eai_test_sock_t s = eai_test_start_loopback_listener(&port, 0);
    if (s == EAI_TEST_SOCK_INVALID) { FAIL("listener"); return; }
    eai_test_sock_close(s); /* nothing listens on `port` any more */
    char url[64];
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/", port);
    const eai_kv_t refused[] = { { "url", url } };
    if (!run_builtin(&reg, "http.get", refused, 1, EAI_ERR_CONNECT, &res) ||
        !strstr(res.data, "connect failed")) {
        FAIL("refused connection not reported as EAI_ERR_CONNECT"); return;
    }
    PASS();
}
#endif

int main(void)
{
    printf("=== EAI Tool Registry Tests ===\n");
    test_registry_init();
    test_register_and_duplicate_rejected();
    test_register_capacity();
    test_find_tool();
    test_exec_tool_and_errors();
    test_tool_param_types_and_constants();
    test_builtin_tools_register_linkage();
    test_builtins_register_errors();
    test_builtins_declared_contract();
    test_builtins_reject_missing_required_args();
#ifdef EAI_HAS_HOST_SOCKETS
    test_http_get_loopback();
    test_http_get_errors();
#endif
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
