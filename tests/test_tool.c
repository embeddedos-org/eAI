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

static void test_builtins_register_errors(void)
{
    TEST(builtins_register_errors);
    static eai_tool_registry_t reg;

    if (eai_tools_register_builtins(NULL) != EAI_ERR_INVALID) {
        FAIL("NULL registry should return EAI_ERR_INVALID");
        return;
    }

    eai_tool_registry_init(&reg);
    if (eai_tools_register_builtins(&reg) != EAI_OK ||
        eai_tools_register_builtins(&reg) != EAI_ERR_INVALID) {
        FAIL("duplicate builtin registration should return EAI_ERR_INVALID");
        return;
    }

    /* One slot short of full must also fail with EAI_ERR_NOMEM. */
    eai_tool_registry_init(&reg);
    for (int i = 0; i < EAI_TOOL_REGISTRY_MAX - 1; i++) {
        eai_tool_t t = {0};
        snprintf(t.name, sizeof(t.name), "filler_%d", i);
        t.exec = mock_exec;
        if (eai_tool_register(&reg, &t) != EAI_OK) {
            FAIL("failed to fill registry to capacity - 1");
            return;
        }
    }
    if (eai_tools_register_builtins(&reg) != EAI_ERR_NOMEM) {
        FAIL("registry one slot short of full should return EAI_ERR_NOMEM");
        return;
    }

    /* Full registry must fail with EAI_ERR_NOMEM. */
    eai_tool_registry_init(&reg);
    for (int i = 0; i < EAI_TOOL_REGISTRY_MAX; i++) {
        eai_tool_t t = {0};
        snprintf(t.name, sizeof(t.name), "filler_%d", i);
        t.exec = mock_exec;
        if (eai_tool_register(&reg, &t) != EAI_OK) {
            FAIL("failed to fill registry");
            return;
        }
    }
    if (eai_tools_register_builtins(&reg) != EAI_ERR_NOMEM) {
        FAIL("full registry should return EAI_ERR_NOMEM");
        return;
    }
    PASS();
}

static void test_builtins_contracts_and_missing_args(void)
{
    TEST(builtins_contracts_and_missing_args);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);
    if (eai_tools_register_builtins(&reg) != EAI_OK) {
        FAIL("register builtins failed");
        return;
    }

    typedef struct {
        const char *name;
        const char *perm;
        int         required_params;
        const char *req_names[2];
        const char *partial_key;
        const char *partial_val;
        const char *partial_key2;
        const char *partial_val2;
    } builtin_expect_t;

    static const builtin_expect_t cases[] = {
        { "mqtt.publish",       "mqtt:write",       2, { "topic", "payload" }, "topic",   "t/1",   "payload", "hi" },
        { "device.read_sensor", "sensor:read",      1, { "sensor_id", NULL },  "type",    "temp",  NULL,      NULL },
#ifdef EAI_HAS_HOST_SOCKETS
        { "http.get",           "network:http",     1, { "url", NULL },        "timeout", "1000",  NULL,      NULL },
#endif
        { "preference.set",     "preference:write", 2, { "key", "value" },     "key",     "theme", "value",   "dark" },
        { "preference.get",     "preference:read",  1, { "key", NULL },        "other",   "x",     NULL,      NULL },
        { "feedback.record",    "feedback:write",   1, { "score", NULL },      "context", "c",     NULL,      NULL },
        { "model.status",       "model:read",       0, { NULL, NULL },         NULL,      NULL,    NULL,      NULL },
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        const eai_tool_t *t = eai_tool_find(&reg, cases[i].name);
        if (!t) { FAIL("builtin missing"); return; }
        if (t->permission_count != 1 || strcmp(t->permissions[0], cases[i].perm) != 0) {
            FAIL("builtin permission mismatch");
            return;
        }
        int req_count = 0;
        for (int p = 0; p < t->param_count; p++) {
            if (t->params[p].required) {
                if (req_count >= 2 || !cases[i].req_names[req_count] ||
                    strcmp(t->params[p].name, cases[i].req_names[req_count]) != 0) {
                    FAIL("builtin required param name mismatch");
                    return;
                }
                req_count++;
            }
        }
        if (req_count != cases[i].required_params) {
            FAIL("builtin required param count mismatch");
            return;
        }
        if (cases[i].required_params > 0) {
            eai_tool_result_t res = {0};
            eai_kv_t partial = { .key = cases[i].partial_key, .value = cases[i].partial_val };
            if (eai_tool_exec((eai_tool_t *)t, &partial, 1, &res) != EAI_ERR_INVALID) {
                FAIL("missing required arg did not return EAI_ERR_INVALID");
                return;
            }
        }
        if (cases[i].partial_key2) {
            eai_tool_result_t res = {0};
            eai_kv_t partial2 = { .key = cases[i].partial_key2, .value = cases[i].partial_val2 };
            if (eai_tool_exec((eai_tool_t *)t, &partial2, 1, &res) != EAI_ERR_INVALID) {
                FAIL("second missing required arg combo did not return EAI_ERR_INVALID");
                return;
            }
        }
    }
    PASS();
}

#ifdef EAI_HAS_HOST_SOCKETS
typedef struct {
    eai_test_sock_t listen_fd;
    eai_test_stop_t stop;
    char            req[1024];
    int             req_len;
    const char     *reply;
    bool            hold_silent;
} http_mock_t;

static EAI_TEST_THREAD_RET_TYPE EAI_TEST_THREAD_CALL http_mock_server(void *arg)
{
    http_mock_t *m = (http_mock_t *)arg;
    eai_test_sock_t cli = eai_test_wait_accept(m->listen_fd, 5000, &m->stop);
    if (cli == EAI_TEST_SOCK_INVALID) return EAI_TEST_THREAD_RET;

    /* Loop recv until the end-of-headers terminator arrives or buffer fills. */
    int total = 0;
    while (total < (int)sizeof(m->req) - 1) {
        int n = recv(cli, m->req + total, (int)sizeof(m->req) - 1 - total, 0);
        if (n <= 0) break;
        total += n;
        m->req[total] = '\0';
        if (strstr(m->req, "\r\n\r\n")) break;
    }
    m->req_len = total;

    if (m->hold_silent) {
        /* Hold open without replying until stopped (bounded safety cap ~5 s). */
        for (int i = 0; i < 250 && !eai_test_stop_load(&m->stop); i++) {
#ifdef _WIN32
            Sleep(20);
#else
            usleep(20000);
#endif
        }
    } else if (m->reply) {
        send(cli, m->reply, (int)strlen(m->reply), 0);
    }
    eai_test_sock_close(cli);
    return EAI_TEST_THREAD_RET;
}

static void test_http_get_loopback(void)
{
    TEST(http_get_loopback);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);
    if (eai_tools_register_builtins(&reg) != EAI_OK) { FAIL("register failed"); return; }
    eai_tool_t *http = eai_tool_find(&reg, "http.get");
    if (!http) { FAIL("http.get not registered"); return; }

    /* 1. HTTPS must be refused without TLS. */
    eai_tool_result_t res = {0};
    eai_kv_t https_arg = { .key = "url", .value = "https://127.0.0.1/secret" };
    if (eai_tool_exec(http, &https_arg, 1, &res) != EAI_ERR_UNSUPPORTED ||
        !strstr(res.data, "TLS")) {
        FAIL("https URL was not refused with EAI_ERR_UNSUPPORTED");
        return;
    }

    /* 2. Loopback GET with explicit port and path. */
    int port = 0;
    http_mock_t mock;
    memset(&mock, 0, sizeof(mock));
    mock.reply = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello";
    mock.listen_fd = eai_test_start_loopback_listener(&port, 200);
    if (mock.listen_fd == EAI_TEST_SOCK_INVALID) { FAIL("listener failed"); return; }

    eai_test_thread_t th;
    if (eai_test_thread_start(&th, http_mock_server, &mock) != 0) {
        eai_test_sock_close(mock.listen_fd);
        FAIL("thread start failed");
        return;
    }

    char url[128];
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/status?ok=1", port);
    eai_kv_t url_arg = { .key = "url", .value = url };
    memset(&res, 0, sizeof(res));
    eai_status_t st = eai_tool_exec(http, &url_arg, 1, &res);

    eai_test_stop_set(&mock.stop);
    eai_test_thread_join(th);
    eai_test_sock_close(mock.listen_fd);

    char expected_host[64];
    snprintf(expected_host, sizeof(expected_host), "Host: 127.0.0.1:%d\r\n", port);
    if (st != EAI_OK ||
        strncmp(mock.req, "GET /status?ok=1 HTTP/1.1\r\n", 27) != 0 ||
        !strstr(mock.req, expected_host) ||
        !strstr(res.data, "\"status\":200") ||
        !strstr(res.data, "\"body_len\":5") ||
        !strstr(res.data, "\"body\":\"hello\"")) {
        FAIL("loopback GET with path failed request/response check");
        return;
    }

    /* 3. Loopback GET with explicit port and no path defaults to '/'. */
    memset(&mock, 0, sizeof(mock));
    mock.reply = "HTTP/1.1 204 No Content\r\n\r\n";
    mock.listen_fd = eai_test_start_loopback_listener(&port, 200);
    if (mock.listen_fd == EAI_TEST_SOCK_INVALID) { FAIL("listener 2 failed"); return; }
    if (eai_test_thread_start(&th, http_mock_server, &mock) != 0) {
        eai_test_sock_close(mock.listen_fd);
        FAIL("thread 2 start failed");
        return;
    }

    snprintf(url, sizeof(url), "http://127.0.0.1:%d", port);
    url_arg.value = url;
    memset(&res, 0, sizeof(res));
    st = eai_tool_exec(http, &url_arg, 1, &res);

    eai_test_stop_set(&mock.stop);
    eai_test_thread_join(th);
    eai_test_sock_close(mock.listen_fd);

    if (st != EAI_OK ||
        strncmp(mock.req, "GET / HTTP/1.1\r\n", 16) != 0 ||
        !strstr(res.data, "\"status\":204") ||
        !strstr(res.data, "\"body_len\":0")) {
        FAIL("loopback GET without path failed request/response check");
        return;
    }

    /* 3b. Loopback 404 response is parsed cleanly. */
    memset(&mock, 0, sizeof(mock));
    mock.reply = "HTTP/1.1 404 Not Found\r\nContent-Length: 4\r\n\r\nnope";
    mock.listen_fd = eai_test_start_loopback_listener(&port, 200);
    if (mock.listen_fd == EAI_TEST_SOCK_INVALID) { FAIL("listener 404 failed"); return; }
    if (eai_test_thread_start(&th, http_mock_server, &mock) != 0) {
        eai_test_sock_close(mock.listen_fd);
        FAIL("thread 404 start failed");
        return;
    }

    snprintf(url, sizeof(url), "http://127.0.0.1:%d/missing", port);
    url_arg.value = url;
    memset(&res, 0, sizeof(res));
    st = eai_tool_exec(http, &url_arg, 1, &res);

    eai_test_stop_set(&mock.stop);
    eai_test_thread_join(th);
    eai_test_sock_close(mock.listen_fd);

    if (st != EAI_OK ||
        !strstr(res.data, "\"status\":404") ||
        !strstr(res.data, "\"body\":\"nope\"")) {
        FAIL("loopback 404 response check failed");
        return;
    }

    /* 4. Silent peer times out cleanly with EAI_ERR_TIMEOUT when timeout=200. */
    memset(&mock, 0, sizeof(mock));
    mock.hold_silent = true;
    mock.listen_fd = eai_test_start_loopback_listener(&port, 200);
    if (mock.listen_fd == EAI_TEST_SOCK_INVALID) { FAIL("listener 3 failed"); return; }
    if (eai_test_thread_start(&th, http_mock_server, &mock) != 0) {
        eai_test_sock_close(mock.listen_fd);
        FAIL("thread 3 start failed");
        return;
    }

    snprintf(url, sizeof(url), "http://127.0.0.1:%d/hang", port);
    eai_kv_t timeout_args[2] = {
        { .key = "url", .value = url },
        { .key = "timeout", .value = "200" },
    };
    memset(&res, 0, sizeof(res));
    st = eai_tool_exec(http, timeout_args, 2, &res);

    eai_test_stop_set(&mock.stop);
    eai_test_thread_join(th);
    eai_test_sock_close(mock.listen_fd);

    if (st != EAI_ERR_TIMEOUT) {
        FAIL("silent peer did not time out with EAI_ERR_TIMEOUT");
        return;
    }

    /* 5. Connection failure on an unbound loopback port returns EAI_ERR_CONNECT. */
    eai_test_sock_t probe = eai_test_start_loopback_listener(&port, 50);
    if (probe == EAI_TEST_SOCK_INVALID) {
        FAIL("probe listener for closed port failed");
        return;
    }
    eai_test_sock_close(probe);
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/closed", port);
    url_arg.value = url;
    memset(&res, 0, sizeof(res));
    if (eai_tool_exec(http, &url_arg, 1, &res) != EAI_ERR_CONNECT) {
        FAIL("closed port should return EAI_ERR_CONNECT");
        return;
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
    test_builtins_contracts_and_missing_args();
#ifdef EAI_HAS_HOST_SOCKETS
    test_http_get_loopback();
#endif
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
