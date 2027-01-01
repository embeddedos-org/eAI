// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "eai/common.h"
#include "eai_min/eai_min.h"
#include "test_net_util.h"

#ifdef __linux__
#include <signal.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

static int tests_run = 0, tests_passed = 0, tests_failed = 0, tests_skipped = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)
#define SKIP(msg) do { tests_skipped++; printf("[SKIP] %s\n", msg); } while(0)

static void test_memory_lite(void)
{
    TEST(memory_lite);
    eai_mem_lite_t mem;
    eai_status_t st = eai_mem_lite_init(&mem, NULL);
    if (st != EAI_OK) { FAIL("init failed"); return; }

    eai_mem_lite_set(&mem, "x", "hello", false);

    const char *val = eai_mem_lite_get(&mem, "x");
    if (!val || strcmp(val, "hello") != 0) {
        FAIL("expected 'hello' for key 'x'");
        return;
    }

    const char *unknown = eai_mem_lite_get(&mem, "nonexistent");
    if (unknown != NULL) {
        FAIL("expected NULL for unknown key");
        return;
    }
    PASS();
}

/* A memory key longer than the stored 63 characters must not be stored as
 * an entry that get() can never find and every set() duplicates. */
#define MEM_KEY_63 "sensor.calibration.thermistor_ntc_10k_beta_3950.channel_0_offse"
#define MEM_KEY_70 "sensor.calibration.thermistor_ntc_10k_beta_3950.channel_0_offset_deg_c"

static void test_memory_lite_long_key(void)
{
    TEST(memory_lite_long_key);
    static eai_mem_lite_t mem;
    eai_mem_lite_init(&mem, NULL);

    if (strlen(MEM_KEY_63) != EAI_MEM_KEY_MAX - 1 || strlen(MEM_KEY_70) != 70) {
        FAIL("test key lengths are wrong"); return;
    }

    /* The longest key that fits still round-trips and updates in place. */
    if (eai_mem_lite_set(&mem, MEM_KEY_63, "0.25", true) != EAI_OK ||
        eai_mem_lite_set(&mem, MEM_KEY_63, "0.50", true) != EAI_OK) {
        FAIL("set of a 63-character key failed"); return;
    }
    const char *v = eai_mem_lite_get(&mem, MEM_KEY_63);
    if (!v || strcmp(v, "0.50") != 0 || eai_mem_lite_count(&mem) != 1) {
        FAIL("63-character key did not round-trip"); return;
    }

    /* A 70-character key: set() must report the failure, not return OK
     * and leave an unreachable (and, on every call, duplicated) entry. */
    for (int i = 0; i < 3; i++) {
        if (eai_mem_lite_set(&mem, MEM_KEY_70, "1.5", true) != EAI_ERR_INVALID) {
            FAIL("set of a 70-character key returned OK but get() cannot find it");
            return;
        }
    }
    if (eai_mem_lite_count(&mem) != 1) {
        FAIL("set of a 70-character key added entries"); return;
    }
    if (eai_mem_lite_get(&mem, MEM_KEY_70) != NULL) {
        FAIL("get of a 70-character key found something"); return;
    }
    v = eai_mem_lite_get(&mem, MEM_KEY_63);
    if (!v || strcmp(v, "0.50") != 0) {
        FAIL("70-character key changed the 63-character entry"); return;
    }
    PASS();
}

/* A counter name longer than the stored 63 characters must keep finding the
 * counter it created. */
#define LONG_COUNTER_NAME "inference.errors.model_tinyllama_1_1b_chat_q4_0.backend_cpu.thread_0"

static void test_obs_lite_long_counter_name(void)
{
    TEST(obs_lite_long_counter_name);
    eai_min_obs_lite_t obs;
    eai_min_obs_init(&obs);

    for (int i = 0; i < 3; i++) {
        if (eai_min_obs_counter_inc(&obs, LONG_COUNTER_NAME, 1) != EAI_OK) {
            FAIL("counter_inc failed"); return;
        }
    }
    if (obs.counter_count != 1) { FAIL("each counter_inc created a new counter"); return; }
    if (eai_min_obs_counter_get(&obs, LONG_COUNTER_NAME) != 3) {
        FAIL("counter_get did not return 3"); return;
    }

    eai_min_obs_counter_inc(&obs, "err", 1);
    eai_min_obs_counter_inc(&obs, "errors", 5);
    if (eai_min_obs_counter_get(&obs, "err") != 1 ||
        eai_min_obs_counter_get(&obs, "errors") != 5) {
        FAIL("prefix names were merged"); return;
    }
    PASS();
}

/* A sensor name longer than the stored 63 characters must not be registered
 * as a sensor that eai_sensor_read() can never find. */
#define SENSOR_NAME_63 "board0.i2c1.bme280_0x76.ambient_temperature_degrees_celsius_raw"
#define SENSOR_NAME_70 "board0.i2c1.bme280_0x76.ambient_temperature_degrees_celsius_raw_avg_1s"

static eai_status_t fixed_sensor_read(int sensor_id, float *value, void *user_data)
{
    (void)sensor_id;
    *value = *(const float *)user_data;
    return EAI_OK;
}

static void test_sensor_long_name(void)
{
    TEST(sensor_long_name);
    static eai_sensor_registry_t reg;
    static float reading = 21.5f;
    float v = 0.0f;
    eai_sensor_registry_init(&reg);

    if (strlen(SENSOR_NAME_63) != EAI_SENSOR_NAME_MAX - 1 || strlen(SENSOR_NAME_70) != 70) {
        FAIL("test name lengths are wrong"); return;
    }

    /* The longest name that fits registers once and can be read back. */
    if (eai_sensor_register(&reg, SENSOR_NAME_63, EAI_SENSOR_TEMPERATURE,
                            fixed_sensor_read, &reading) != EAI_OK) {
        FAIL("register of a 63-character name failed"); return;
    }
    if (eai_sensor_register(&reg, SENSOR_NAME_63, EAI_SENSOR_TEMPERATURE,
                            fixed_sensor_read, &reading) == EAI_OK) {
        FAIL("63-character name registered twice"); return;
    }
    if (eai_sensor_read(&reg, SENSOR_NAME_63, &v) != EAI_OK || v != 21.5f) {
        FAIL("63-character name could not be read"); return;
    }

    /* A 70-character name: register must report the failure, not return OK
     * and leave a sensor that read() cannot find (and, on every call, add
     * another one). */
    for (int i = 0; i < 3; i++) {
        if (eai_sensor_register(&reg, SENSOR_NAME_70, EAI_SENSOR_TEMPERATURE,
                                fixed_sensor_read, &reading) != EAI_ERR_INVALID) {
            FAIL("register of a 70-character name returned OK but read() cannot find it");
            return;
        }
    }
    if (reg.count != 1 || eai_sensor_count_active(&reg) != 1) {
        FAIL("register of a 70-character name added sensors"); return;
    }
    if (eai_sensor_find(&reg, SENSOR_NAME_70) != NULL) {
        FAIL("find of a 70-character name found something"); return;
    }
    PASS();
}

static void test_router_mode(void)
{
    TEST(router_mode);
    eai_min_router_t router;
    eai_min_router_init(&router, EAI_ROUTE_LOCAL);

    eai_inference_input_t input = {0};
    input.text = "test input";
    input.text_len = 10;

    eai_route_target_t decision = eai_min_router_decide(&router, &input);
    if (decision != EAI_ROUTE_LOCAL) {
        FAIL("expected EAI_ROUTE_LOCAL for local mode");
        return;
    }
    PASS();
}

/* The minimal build has no TLS. An https:// cloud endpoint used to be
 * downgraded to plain HTTP on port 80 while the "Authorization: Bearer"
 * header was still sent, leaking the API key in cleartext. The router must
 * refuse the request instead. 127.0.0.1 keeps the old behaviour local: it
 * tried 127.0.0.1:80 and returned a connect error, never UNSUPPORTED. */
static void test_cloud_https_not_downgraded(void)
{
    TEST(cloud_https_not_downgraded);
#ifdef EAI_HAS_HOST_SOCKETS
    eai_min_router_t router;
    eai_min_router_init(&router, EAI_ROUTE_CLOUD);
    eai_min_router_set_cloud(&router, "https://127.0.0.1/v1/chat/completions",
                             "sk-test-not-a-real-key");

    eai_inference_input_t in = {0};
    in.text = "hello";
    in.text_len = 5;
    eai_inference_output_t out;
    memset(&out, 0, sizeof(out));

    eai_status_t st = eai_min_router_infer_cloud(&router, &in, &out);
    if (st != EAI_ERR_UNSUPPORTED) {
        char msg[96];
        snprintf(msg, sizeof(msg),
                 "https endpoint must be refused (got status %d, want %d)",
                 (int)st, (int)EAI_ERR_UNSUPPORTED);
        FAIL(msg);
        return;
    }
    if (out.text_len != 0) {
        FAIL("refused request must not produce output");
        return;
    }
    PASS();
#else
    SKIP("no host sockets");
#endif
}

#ifdef EAI_HAS_HOST_SOCKETS
typedef struct {
    eai_test_sock_t listen_fd;
    const char     *reply;
    int             delay_ms;
    int             hold_ms;
} cloud_server_t;

/* Accept one request, read all of it, wait, send the canned reply, wait. */
static EAI_TEST_THREAD_RET_TYPE EAI_TEST_THREAD_CALL cloud_server(void *arg)
{
    cloud_server_t *srv = (cloud_server_t *)arg;
    eai_test_sock_t fd = eai_test_wait_accept(srv->listen_fd, 5000, NULL);
    if (fd == EAI_TEST_SOCK_INVALID) return EAI_TEST_THREAD_RET;

    /* Closing with unread data would reset the connection and could drop
     * the reply, so read up to the end of the fixed request body. */
    char req[8192];
    size_t len = 0;
    while (len < sizeof(req) - 1) {
        int n = recv(fd, req + len, (int)(sizeof(req) - 1 - len), 0);
        if (n <= 0) break;
        len += (size_t)n;
        req[len] = '\0';
        if (strstr(req, "\"temperature\":0.7}")) break;
    }

    if (srv->delay_ms > 0) eai_test_sleep_ms(srv->delay_ms);

    size_t reply_len = strlen(srv->reply), sent = 0;
    while (sent < reply_len) {
        int n = send(fd, srv->reply + sent, (int)(reply_len - sent), 0);
        if (n <= 0) break;
        sent += (size_t)n;
    }
    if (srv->hold_ms > 0) eai_test_sleep_ms(srv->hold_ms);
    eai_test_sock_close(fd);
    return EAI_TEST_THREAD_RET;
}

/* Run one cloud inference against a loopback server that sends *reply* after
 * delay_ms and closes hold_ms later. timeout_ms < 0 keeps the router's
 * default. Returns -1 if the server could not be started. */
static int cloud_exchange_held(const char *reply, int delay_ms, int hold_ms, int timeout_ms,
                               eai_status_t *st, eai_inference_output_t *out)
{
    int port = 0;
    cloud_server_t srv;
    srv.reply = reply;
    srv.delay_ms = delay_ms;
    srv.hold_ms = hold_ms;
    srv.listen_fd = eai_test_start_loopback_listener(&port, 0);
    if (srv.listen_fd == EAI_TEST_SOCK_INVALID) return -1;

    eai_test_thread_t th;
    if (eai_test_thread_start(&th, cloud_server, &srv) != 0) {
        eai_test_sock_close(srv.listen_fd);
        return -1;
    }

    char endpoint[64];
    snprintf(endpoint, sizeof(endpoint), "http://127.0.0.1:%d/v1/chat/completions", port);
    eai_min_router_t router;
    eai_min_router_init(&router, EAI_ROUTE_CLOUD);
    eai_min_router_set_cloud(&router, endpoint, NULL);
    if (timeout_ms >= 0) router.timeout_ms = (uint32_t)timeout_ms;

    eai_inference_input_t in = {0};
    in.text = "hi";
    in.text_len = 2;
    /* Not zeroed: a caller may reuse the struct, so every field must be set. */
    memset(out, 0x5A, sizeof(*out));
    *st = eai_min_router_infer_cloud(&router, &in, out);

    eai_test_thread_join(th);
    eai_test_sock_close(srv.listen_fd);
    return 0;
}

/* The same for a server that closes as soon as it has replied. */
static int cloud_exchange_raw(const char *reply, int delay_ms, int timeout_ms,
                              eai_status_t *st, eai_inference_output_t *out)
{
    return cloud_exchange_held(reply, delay_ms, 0, timeout_ms, st, out);
}

/* The same for a well-formed HTTP reply whose JSON body is *body*. */
static int cloud_exchange(const char *body, eai_status_t *st, eai_inference_output_t *out)
{
    static char reply[8192];
    snprintf(reply, sizeof(reply), "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n%s", body);
    return cloud_exchange_raw(reply, 0, -1, st, out);
}

/* An immediate loopback reply; anything near the 5 s default was never set. */
#define CLOUD_LATENCY_MAX_MS 5000u
#endif

/* The reply's "content" is a JSON string. It used to be copied raw up to the
 * first '"', so an escaped quote cut the answer short and every other escape
 * reached the caller undecoded. */
static void test_cloud_reply_is_unescaped(void)
{
    TEST(cloud_reply_is_unescaped);
#ifdef EAI_HAS_HOST_SOCKETS
    static const struct { const char *json; const char *want; } cases[] = {
        { "plain text",                     "plain text" },
        { "",                               "" },
        { "say \\\"hi\\\" now",             "say \"hi\" now" },
        { "ends in backslash\\\\",          "ends in backslash\\" },
        { "a\\nb\\tc\\r\\b\\f\\/d",         "a\nb\tc\r\b\f/d" },
        { "\\u0041 \\u00e9 \\u20AC",        "A \xC3\xA9 \xE2\x82\xAC" },
        { "\\ud83d\\ude00",                 "\xF0\x9F\x98\x80" },
        /* Lone surrogates and NUL have no valid C-string form: U+FFFD. */
        { "x\\ud83dy\\ude00z",              "x\xEF\xBF\xBDy\xEF\xBF\xBDz" },
        { "a\\u0000b",                      "a\xEF\xBF\xBD" "b" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char body[256];
        snprintf(body, sizeof(body),
                 "{\"choices\":[{\"message\":{\"content\": \"%s\"}}],\"id\":\"z\"}",
                 cases[i].json);
        eai_status_t st;
        eai_inference_output_t out;
        if (cloud_exchange(body, &st, &out) != 0) { FAIL("server setup"); return; }
        if (st != EAI_OK || strcmp(out.text, cases[i].want) != 0 ||
            out.text_len != strlen(cases[i].want) || out.confidence != 0.9f ||
            out.tokens_used != out.text_len / 4 || out.latency_ms >= CLOUD_LATENCY_MAX_MS) {
            char msg[512];
            snprintf(msg, sizeof(msg), "case %d: status %d, got '%.200s', want '%s'",
                     (int)i, (int)st, out.text, cases[i].want);
            FAIL(msg);
            return;
        }
    }
    PASS();
#else
    SKIP("no host sockets");
#endif
}

/* JSON allows white space before the colon, and "content" may also be a value. */
static void test_cloud_reply_finds_the_content_key(void)
{
    TEST(cloud_reply_finds_the_content_key);
#ifdef EAI_HAS_HOST_SOCKETS
    static const char *const bodies[] = {
        "{\"content\" : \"a\\nb\"}",
        "{\"content\"\r\n\t:\r\n\t\"a\\nb\"}",
        "{\"type\":\"content\",\"content\":\"a\\nb\"}",
        "{\"\\\"content\" : \"wrong\",\"content\":\"a\\nb\"}",
    };
    for (size_t i = 0; i < sizeof(bodies) / sizeof(bodies[0]); i++) {
        eai_status_t st;
        eai_inference_output_t out;
        if (cloud_exchange(bodies[i], &st, &out) != 0) { FAIL("server setup"); return; }
        if (st != EAI_OK || strcmp(out.text, "a\nb") != 0 || out.confidence != 0.9f) {
            char msg[256];
            snprintf(msg, sizeof(msg), "case %d: status %d, got '%.100s'", (int)i, (int)st, out.text);
            FAIL(msg);
            return;
        }
    }
    PASS();
#else
    SKIP("no host sockets");
#endif
}

static void test_cloud_reply_malformed_falls_back_to_raw_body(void)
{
    TEST(cloud_reply_malformed_falls_back);
#ifdef EAI_HAS_HOST_SOCKETS
    static const char *const bodies[] = {
        "{\"content\":\"no closing quote",
        "{\"content\":\"ends in escape\\",
        "{\"content\":\"bad \\x escape\"}",
        "{\"content\":\"short \\u12\"}",
        /* Not a string: the next key must not be taken for the answer. */
        "{\"content\":null,\"refusal\":\"x\"}",
    };
    for (size_t i = 0; i < sizeof(bodies) / sizeof(bodies[0]); i++) {
        eai_status_t st;
        eai_inference_output_t out;
        if (cloud_exchange(bodies[i], &st, &out) != 0) { FAIL("server setup"); return; }
        if (st != EAI_OK || strcmp(out.text, bodies[i]) != 0 ||
            out.text_len != strlen(bodies[i]) || out.confidence != 0.5f ||
            out.tokens_used != 0 || out.latency_ms >= CLOUD_LATENCY_MAX_MS) {
            FAIL("malformed content should return the raw body at confidence 0.5");
            return;
        }
    }
    PASS();
#else
    SKIP("no host sockets");
#endif
}

/* A reply longer than out->text is cut, never in the middle of a character,
 * whether the character is escaped or raw UTF-8. */
static void test_cloud_reply_truncates_on_a_character(void)
{
    TEST(cloud_reply_truncates_on_a_character);
#ifdef EAI_HAS_HOST_SOCKETS
    static eai_inference_output_t out;
    static char body[8000];
    static const char *const tails[] = { "\\u00e9b\"}", "\xC3\xA9" "b\"}" };
    const size_t cap = sizeof(out.text);
    for (size_t i = 0; i < sizeof(tails) / sizeof(tails[0]); i++) {
        /* cap - 2 bytes of 'a' leave room for one byte: too few for U+00E9. */
        size_t n = (size_t)snprintf(body, sizeof(body), "{\"content\":\"");
        memset(body + n, 'a', cap - 2);
        n += cap - 2;
        snprintf(body + n, sizeof(body) - n, "%s", tails[i]);

        eai_status_t st;
        if (cloud_exchange(body, &st, &out) != 0) { FAIL("server setup"); return; }
        if (st != EAI_OK || out.text_len != cap - 2 || strspn(out.text, "a") != cap - 2 ||
            out.text[cap - 2] != '\0') {
            FAIL("expected the text cut before the character that does not fit");
            return;
        }
    }

    /* The raw-body fallback is cut the same way. */
    memset(body, 'a', cap - 2);
    snprintf(body + cap - 2, sizeof(body) - (cap - 2), "\xC3\xA9" "b");
    eai_status_t st;
    if (cloud_exchange(body, &st, &out) != 0) { FAIL("server setup"); return; }
    if (st != EAI_OK || out.confidence != 0.5f || out.text_len != cap - 2 ||
        strspn(out.text, "a") != cap - 2 || out.text[cap - 2] != '\0') {
        FAIL("expected the raw body cut before the character that does not fit");
        return;
    }
    PASS();
#else
    SKIP("no host sockets");
#endif
}

static void test_cloud_reply_reports_latency(void)
{
    TEST(cloud_reply_reports_latency);
#ifdef EAI_HAS_HOST_SOCKETS
    /* Half the delay as the lower bound: Windows ticks are ~16 ms apart. */
    eai_status_t st;
    eai_inference_output_t out;
    if (cloud_exchange_raw("HTTP/1.1 200 OK\r\n\r\n{\"content\":\"ok\"}", 100, -1,
                           &st, &out) != 0) { FAIL("server setup"); return; }
    if (st != EAI_OK || out.latency_ms < 50 || out.latency_ms >= CLOUD_LATENCY_MAX_MS) {
        FAIL("latency_ms should cover the server's 100 ms delay");
        return;
    }

    /* No header terminator: an error, but still with every field set. */
    if (cloud_exchange_raw("not http", 0, -1, &st, &out) != 0) { FAIL("server setup"); return; }
    if (st != EAI_ERR_RUNTIME || out.text_len != 0 || out.text[0] != '\0' || out.confidence != 0.0f ||
        out.tokens_used != 0 || out.latency_ms >= CLOUD_LATENCY_MAX_MS) {
        FAIL("a malformed response must not leave stale output fields");
        return;
    }
    PASS();
#else
    SKIP("no host sockets");
#endif
}

/* router->timeout_ms used to be ignored, so a server that accepted and went
 * silent blocked the caller for good. The server here gives up after 1 s, so
 * that a regression fails this test instead of hanging it. */
static void test_cloud_silent_server_times_out(void)
{
    TEST(cloud_silent_server_times_out);
#ifdef EAI_HAS_HOST_SOCKETS
    eai_status_t st;
    eai_inference_output_t out;
    if (cloud_exchange_raw("", 1000, 100, &st, &out) != 0) { FAIL("server setup"); return; }
    if (st != EAI_ERR_TIMEOUT || out.text_len != 0 || out.latency_ms >= 1000) {
        char msg[96];
        snprintf(msg, sizeof(msg), "status %d after %u ms, want %d after about 100 ms",
                 (int)st, (unsigned)out.latency_ms, (int)EAI_ERR_TIMEOUT);
        FAIL(msg);
        return;
    }
    PASS();
#else
    SKIP("no host sockets");
#endif
}

/* A reply that stops arriving is a timeout, not a short answer. One whose
 * content or whole body arrived is an answer, even if the server keeps the
 * connection open. */
static void test_cloud_interrupted_reply_times_out(void)
{
    TEST(cloud_interrupted_reply_times_out);
#ifdef EAI_HAS_HOST_SOCKETS
    static const struct {
        const char *header; const char *body; eai_status_t want; const char *text;
    } cases[] = {
        { "", "",                          EAI_ERR_TIMEOUT, "" },
        { "", "{\"choi",                   EAI_ERR_TIMEOUT, "" },
        { "", "{\"content\":\"",           EAI_ERR_TIMEOUT, "" },
        { "", "{\"content\":\"half an an", EAI_ERR_TIMEOUT, "" },
        { "", "{\"content\":\"whole\"}",   EAI_OK,          "whole" },
        { "Content-Length: 16\r\n", "{\"content\":null}", EAI_OK,          "{\"content\":null}" },
        { "content-length:16\r\n",  "{\"content\":null}", EAI_OK,          "{\"content\":null}" },
        { "Content-Length: 17\r\n", "{\"content\":null}", EAI_ERR_TIMEOUT, "" },
        { "Content-Length: x\r\n",  "{\"content\":null}", EAI_ERR_TIMEOUT, "" },
        { "Content-Length: 1x\r\n", "{\"content\":null}", EAI_ERR_TIMEOUT, "" },
        { "Content-Length: 16 \r\n", "{\"content\":null}", EAI_OK,         "{\"content\":null}" },
        { "X-Content-Length: 1\r\n", "{\"content\":null}", EAI_ERR_TIMEOUT, "" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char reply[256];
        snprintf(reply, sizeof(reply), "HTTP/1.1 200 OK\r\n%s\r\n%s",
                 cases[i].header, cases[i].body);
        eai_status_t st;
        eai_inference_output_t out;
        if (cloud_exchange_held(reply, 0, 500, 100, &st, &out) != 0) {
            FAIL("server setup"); return;
        }
        if (st != cases[i].want || strcmp(out.text, cases[i].text) != 0 ||
            out.text_len != strlen(cases[i].text) || out.latency_ms >= 500) {
            char msg[256];
            snprintf(msg, sizeof(msg), "case %d: status %d, want %d, got '%.100s'",
                     (int)i, (int)st, (int)cases[i].want, out.text);
            FAIL(msg);
            return;
        }
    }
    PASS();
#else
    SKIP("no host sockets");
#endif
}

/* A reply that does not fit the router's 8 KB buffer is an error, not a short
 * answer. One whose content fits, or whose whole body does, is an answer. */
static void test_cloud_oversized_reply_is_an_error(void)
{
    TEST(cloud_oversized_reply_is_an_error);
#ifdef EAI_HAS_HOST_SOCKETS
    static const struct {
        const char *start; size_t len; eai_status_t want; const char *text;
    } cases[] = {
        { "{\"other\":\"",                    9000, EAI_ERR_RUNTIME, "" },
        { "{\"content\":\"",                  9000, EAI_ERR_RUNTIME, "" },
        { "{\"content\":\"ok\",\"other\":\"", 9000, EAI_OK,          "ok" },
        { "{\"other\":\"",                    7000, EAI_OK,          NULL },
        /* 8192 bytes with the headers, but Content-Length shows it is whole. */
        { "{\"other\":\"",                    8151, EAI_OK,          NULL },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        static char body[9001], reply[9200];
        memset(body, 'a', cases[i].len);
        memcpy(body, cases[i].start, strlen(cases[i].start));
        memcpy(body + cases[i].len - 2, "\"}", 3);
        snprintf(reply, sizeof(reply), "HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n%s",
                 (int)cases[i].len, body);
        eai_status_t st;
        eai_inference_output_t out;
        if (cloud_exchange_raw(reply, 0, -1, &st, &out) != 0) { FAIL("server setup"); return; }
        /* NULL: the raw body, cut to the size of the output. */
        size_t want_len = cases[i].text ? strlen(cases[i].text) : sizeof(out.text) - 1;
        const char *want = cases[i].text ? cases[i].text : body;
        if (st != cases[i].want || out.text_len != want_len || strlen(out.text) != want_len ||
            memcmp(out.text, want, want_len) != 0) {
            char msg[128];
            snprintf(msg, sizeof(msg), "case %d: status %d, want %d, text_len %zu",
                     (int)i, (int)st, (int)cases[i].want, out.text_len);
            FAIL(msg);
            return;
        }
    }

    /* Without a Content-Length, only the close ends the body: 8191 bytes with
     * the headers still fit, one more does not. */
    for (int total = 8191; total <= 8192; total++) {
        static char reply[8193];
        memset(reply, 'a', (size_t)total);
        reply[total] = '\0';
        memcpy(reply, "HTTP/1.1 200 OK\r\n\r\n", 19);
        eai_status_t st;
        eai_inference_output_t out;
        if (cloud_exchange_raw(reply, 0, -1, &st, &out) != 0) { FAIL("server setup"); return; }
        if (st != (total == 8191 ? EAI_OK : EAI_ERR_RUNTIME) ||
            out.text_len != (total == 8191 ? sizeof(out.text) - 1 : 0)) {
            char msg[128];
            snprintf(msg, sizeof(msg), "%d bytes: status %d, text_len %zu",
                     total, (int)st, out.text_len);
            FAIL(msg);
            return;
        }
    }
    PASS();
#else
    SKIP("no host sockets");
#endif
}

/* Both hold in every build, including one without host sockets. */
static void test_cloud_checks_arguments_and_clears_output(void)
{
    TEST(cloud_checks_arguments_and_clears_output);
    eai_min_router_t router;
    eai_min_router_init(&router, EAI_ROUTE_CLOUD);
    /* https: a build with host sockets refuses the scheme, one without refuses
     * every call, and both return EAI_ERR_UNSUPPORTED. */
    eai_min_router_set_cloud(&router, "https://127.0.0.1:1/", NULL);
    eai_inference_input_t in = {0};
    in.text = "hi";
    in.text_len = 2;
    static eai_inference_output_t out, zero;

    if (eai_min_router_infer_cloud(&router, &in, NULL) != EAI_ERR_INVALID) {
        FAIL("NULL output accepted"); return;
    }
    memset(&out, 0x5A, sizeof(out));
    if (eai_min_router_infer_cloud(&router, &in, &out) != EAI_ERR_UNSUPPORTED ||
        memcmp(&out, &zero, sizeof(out)) != 0) {
        FAIL("output of a refused call not cleared"); return;
    }
    memset(&out, 0x5A, sizeof(out));
    if (eai_min_router_infer_cloud(&router, NULL, &out) != EAI_ERR_INVALID ||
        memcmp(&out, &zero, sizeof(out)) != 0) {
        FAIL("NULL input accepted or output not cleared"); return;
    }
    PASS();
}

/* Issue #43: stub_load_model closed the model FILE twice on the short-read
 * path (fclose after fread, then fclose again in the else branch) -- undefined
 * behavior. The fix removes the second close. A short read is not
 * deterministically triggerable with a regular file, so these pin the
 * observable contract instead: any unreadable/unparseable model falls back
 * to stub mode cleanly (EAI_OK, runtime usable), with no crash or UB.
 * Under ASan the old double-close is caught if the path executes. */
static void write_garbage_file(const char *path, size_t nbytes)
{
    FILE *f = fopen(path, "wb");
    if (!f) { FAIL("could not create garbage model file"); return; }
    for (size_t i = 0; i < nbytes; i++) fputc((int)(i & 0xFF), f);
    fclose(f);
}

static void test_load_model_fallback(const char *label, const char *model_path)
{
    TEST(load_fallback);
    eai_min_runtime_t rt;
    eai_status_t st = eai_min_runtime_create(&rt, EAI_RUNTIME_ONNX);
    if (st != EAI_OK) { FAIL("runtime create failed"); return; }

    eai_model_manifest_t manifest;
    memset(&manifest, 0, sizeof(manifest));
    strncpy(manifest.name, "fallback-test", sizeof(manifest.name) - 1);

    st = eai_min_runtime_load(&rt, model_path, &manifest);
    if (st != EAI_OK) { FAIL("load did not fall back to stub cleanly"); return; }
    if (!rt.base.loaded) { FAIL("runtime not marked loaded after fallback"); return; }

    /* The runtime must still be usable after the fallback. */
    char out[64];
    st = eai_min_runtime_infer(&rt, "hello", out, sizeof(out));
    if (st != EAI_OK) { FAIL("infer failed after fallback load"); return; }

    eai_min_runtime_destroy(&rt);
    printf("(%s) ", label);
    PASS();
}

static void test_load_unparseable_model_falls_back(void)
{
    const char *path = "test_min_garbage.eaim";
    write_garbage_file(path, 1024);
    test_load_model_fallback("unparseable", path);
    remove(path);
}

static void test_load_missing_model_falls_back(void)
{
    test_load_model_fallback("missing", "test_min_does_not_exist.eaim");
}

static void test_load_empty_model_falls_back(void)
{
    const char *path = "test_min_empty.eaim";
    write_garbage_file(path, 0);
    test_load_model_fallback("empty", path);
    remove(path);
}

static void test_load_mismatched_bias_model_falls_back(void)
{
    const char *path = "test_min_bad_bias.eaim";
    FILE *f = fopen(path, "wb");
    if (!f) { FAIL("could not create bad bias model file"); return; }

    uint32_t hdr[8] = {0x4D494145u, 1u, 1u, 2u, 4u, 0u, 0u, 0u};
    /* bias_count = 1 != rows = 4 */
    uint32_t desc[4] = {4u, 2u, 1u, 0u};
    float weights[9] = {0};
    fwrite(hdr, sizeof(uint32_t), 8, f);
    fwrite(desc, sizeof(uint32_t), 4, f);
    fwrite(weights, sizeof(float), 9, f);
    fclose(f);

    test_load_model_fallback("bad-bias", path);
    remove(path);
}

/* After a "CALL:<tool>(...)" reply the agent runs the tool and thinks again.
 * The next prompt has to carry the tool's result: the agent used to rebuild
 * it from the goal alone, so the model never saw the result, asked for the
 * same call again, and the run ended at max_iterations with the model's
 * question unanswered. This scripted model answers only once the prompt
 * contains the result. */
static char agent_prompts[4][EAI_AGENT_PROMPT_MAX];
static int  agent_infer_calls;

static eai_status_t scripted_infer(eai_runtime_t *rt, const eai_inference_input_t *in,
                                   eai_inference_output_t *out)
{
    (void)rt;
    if (agent_infer_calls < 4) {
        snprintf(agent_prompts[agent_infer_calls], sizeof(agent_prompts[0]),
                 "%.*s", (int)in->text_len, in->text);
    }
    agent_infer_calls++;
    const char *reply = strstr(in->text, "Tool clock.now returned: 12:34")
                            ? "It is 12:34."
                            : "CALL:clock.now()";
    snprintf(out->text, sizeof(out->text), "%s", reply);
    out->text_len = strlen(out->text);
    return EAI_OK;
}

static const eai_runtime_ops_t scripted_ops = { .name = "scripted", .infer = scripted_infer };

static eai_status_t clock_now_exec(const eai_kv_t *args, int arg_count,
                                   eai_tool_result_t *result)
{
    (void)args; (void)arg_count;
    snprintf(result->data, sizeof(result->data), "12:34");
    result->len = strlen(result->data);
    return EAI_OK;
}

static void test_agent_tool_result_reaches_model(void)
{
    TEST(agent_tool_result_reaches_model);
    eai_min_runtime_t rt;
    memset(&rt, 0, sizeof(rt));
    rt.base.ops = &scripted_ops;
    rt.base.loaded = true;
    rt.initialized = true;

    eai_tool_registry_t tools;
    eai_tool_registry_init(&tools);
    eai_tool_t clock_tool = {0};
    snprintf(clock_tool.name, sizeof(clock_tool.name), "clock.now");
    clock_tool.exec = clock_now_exec;
    if (eai_tool_register(&tools, &clock_tool) != EAI_OK) { FAIL("tool register failed"); return; }

    eai_min_agent_t agent;
    eai_min_agent_init(&agent, &rt, &tools, NULL);
    agent_infer_calls = 0;
    eai_agent_task_t task = { .goal = "What time is it?", .max_iterations = 6 };

    eai_status_t st = eai_min_agent_run(&agent, &task);
    if (st != EAI_OK) { FAIL("agent run failed"); return; }
    if (agent_infer_calls < 2) { FAIL("agent did not think again after the tool call"); return; }
    if (!strstr(agent_prompts[1], "Tool clock.now returned: 12:34")) {
        FAIL("prompt after the tool call does not contain the tool's result"); return;
    }
    if (strcmp(eai_min_agent_output(&agent), "It is 12:34.") != 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "final output is \"%.100s\" after %d model calls",
                 eai_min_agent_output(&agent), agent_infer_calls);
        FAIL(msg); return;
    }
    if (agent_infer_calls != 2) { FAIL("expected exactly two model calls"); return; }
    if (strstr(agent_prompts[0], "Tool clock.now returned")) {
        FAIL("first prompt must not carry a tool result"); return;
    }
    PASS();
}

/* #101: a failed tool call must reach the model like a successful one.
 * Before the fix the run loop set have_tool_result only on the success
 * branch, so after a tool error the prompt was rebuilt byte-identical and
 * a deterministic model repeated the same CALL: until max_iterations,
 * ending with the raw CALL: line as the output. This scripted model
 * repeats the failing CALL: unless the prompt carries the failure, in
 * which case it stops with a plain answer. */
static char fail_prompts[4][EAI_AGENT_PROMPT_MAX];
static int  fail_infer_calls;
static char fail_tool_call[64];

static eai_status_t fail_scripted_infer(eai_runtime_t *rt, const eai_inference_input_t *in,
                                        eai_inference_output_t *out)
{
    (void)rt;
    if (fail_infer_calls < 4) {
        snprintf(fail_prompts[fail_infer_calls], sizeof(fail_prompts[0]),
                 "%.*s", (int)in->text_len, in->text);
    }
    fail_infer_calls++;
    const char *reply = strstr(in->text, " failed: ")
                            ? "The tool failed, stopping."
                            : fail_tool_call;
    snprintf(out->text, sizeof(out->text), "%s", reply);
    out->text_len = strlen(out->text);
    return EAI_OK;
}

static const eai_runtime_ops_t fail_scripted_ops = { .name = "scripted-fail", .infer = fail_scripted_infer };

static eai_status_t broken_tool_exec(const eai_kv_t *args, int arg_count,
                                     eai_tool_result_t *result)
{
    (void)args; (void)arg_count; (void)result;
    return EAI_ERR_RUNTIME;
}

static void test_agent_tool_failure_reaches_model(void)
{
    TEST(agent_tool_failure_reaches_model);
    eai_min_runtime_t rt;
    memset(&rt, 0, sizeof(rt));
    rt.base.ops = &fail_scripted_ops;
    rt.base.loaded = true;
    rt.initialized = true;

    eai_tool_registry_t tools;
    eai_tool_registry_init(&tools);
    eai_tool_t broken_tool = {0};
    snprintf(broken_tool.name, sizeof(broken_tool.name), "broken.tool");
    broken_tool.exec = broken_tool_exec;
    if (eai_tool_register(&tools, &broken_tool) != EAI_OK) { FAIL("tool register failed"); return; }

    eai_min_agent_t agent;
    eai_min_agent_init(&agent, &rt, &tools, NULL);
    fail_infer_calls = 0;
    snprintf(fail_tool_call, sizeof(fail_tool_call), "CALL:broken.tool()");
    eai_agent_task_t task = { .goal = "Run the broken tool", .max_iterations = 6 };

    eai_status_t st = eai_min_agent_run(&agent, &task);
    if (st != EAI_OK) { FAIL("agent run failed"); return; }
    if (fail_infer_calls != 2) {
        char msg[128];
        snprintf(msg, sizeof(msg), "expected exactly two model calls, got %d", fail_infer_calls);
        FAIL(msg); return;
    }
    if (!strstr(fail_prompts[1], "Tool broken.tool failed: 7")) {
        FAIL("prompt after the failed tool call does not contain the failure"); return;
    }
    if (strcmp(eai_min_agent_output(&agent), "The tool failed, stopping.") != 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "final output is \"%.100s\"", eai_min_agent_output(&agent));
        FAIL(msg); return;
    }
    PASS();
}

static void test_agent_unknown_tool_failure_reaches_model(void)
{
    TEST(agent_unknown_tool_failure_reaches_model);
    eai_min_runtime_t rt;
    memset(&rt, 0, sizeof(rt));
    rt.base.ops = &fail_scripted_ops;
    rt.base.loaded = true;
    rt.initialized = true;

    /* Empty registry: the model asks for a tool that does not exist. */
    eai_tool_registry_t tools;
    eai_tool_registry_init(&tools);

    eai_min_agent_t agent;
    eai_min_agent_init(&agent, &rt, &tools, NULL);
    fail_infer_calls = 0;
    snprintf(fail_tool_call, sizeof(fail_tool_call), "CALL:nosuch.tool()");
    eai_agent_task_t task = { .goal = "Run the unknown tool", .max_iterations = 6 };

    eai_status_t st = eai_min_agent_run(&agent, &task);
    if (st != EAI_OK) { FAIL("agent run failed"); return; }
    if (fail_infer_calls != 2) {
        char msg[128];
        snprintf(msg, sizeof(msg), "expected exactly two model calls, got %d", fail_infer_calls);
        FAIL(msg); return;
    }
    if (!strstr(fail_prompts[1], "Tool nosuch.tool failed: 3")) {
        FAIL("prompt after the unknown tool call does not contain the failure"); return;
    }
    if (strcmp(eai_min_agent_output(&agent), "The tool failed, stopping.") != 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "final output is \"%.100s\"", eai_min_agent_output(&agent));
        FAIL(msg); return;
    }
    PASS();
}

/* Issue #123: security_lite must fail closed. A security check that cannot
 * be performed must refuse, never permit. */

static void test_sec_verify_model_no_hash_fails_closed(void)
{
    TEST(sec_verify_model_no_hash_fails_closed);
    eai_min_security_lite_t sec;
    eai_min_sec_init(&sec, NULL);

    /* No expected hash: the model cannot be verified, so loading it must
     * be refused -- not allowed with a warning. */
    if (eai_min_sec_verify_model(&sec, "model.gguf", NULL) != EAI_ERR_PERMISSION) {
        FAIL("verify_model with NULL hash returned OK (fail-open)");
        return;
    }
    if (sec.model_verified) {
        FAIL("model marked verified without a hash");
        return;
    }
    if (sec.violations == 0) {
        FAIL("unverified model load was not recorded as a violation");
        return;
    }
    PASS();
}

static void test_sec_verify_model_empty_hash_fails_closed(void)
{
    TEST(sec_verify_model_empty_hash_fails_closed);
    eai_min_security_lite_t sec;
    eai_min_sec_init(&sec, NULL);

    if (eai_min_sec_verify_model(&sec, "model.gguf", "") != EAI_ERR_PERMISSION) {
        FAIL("verify_model with empty hash returned OK (fail-open)");
        return;
    }
    if (sec.model_verified) {
        FAIL("model marked verified with an empty hash");
        return;
    }
    PASS();
}

static void test_sec_verify_boot_passes_when_untraced(void)
{
    TEST(sec_verify_boot_passes_when_untraced);
    eai_min_security_lite_t sec;
    eai_min_sec_init(&sec, NULL);

#if defined(__linux__) || defined(_WIN32)
    /* Platforms with a verification backend: an untraced process passes. */
    if (eai_min_sec_verify_boot(&sec) != EAI_OK) {
        FAIL("verify_boot failed on an untraced process");
        return;
    }
    if (!sec.boot_verified) {
        FAIL("boot not marked verified after a passing check");
        return;
    }
#else
    /* No verification backend on this platform: the fail-closed contract
     * (#123) refuses with EAI_ERR_NOT_IMPLEMENTED instead of reporting
     * success for a check that never ran. */
    if (eai_min_sec_verify_boot(&sec) != EAI_ERR_NOT_IMPLEMENTED) {
        FAIL("verify_boot did not refuse on a platform with no backend");
        return;
    }
    if (sec.boot_verified) {
        FAIL("boot marked verified on a platform with no backend");
        return;
    }
#endif
    PASS();
}

#ifdef __linux__
/* A process running under a debugger must fail boot verification (#123):
 * TracerPid != 0 is tamper evidence, not a warning to log and ignore.
 * The child ptraces itself so its TracerPid is non-zero while it runs the
 * check; exit 2 means the sandbox refused the trace, so the parent treats
 * the case as skipped rather than failed. */
static void test_sec_verify_boot_traced_fails_closed(void)
{
    TEST(sec_verify_boot_traced_fails_closed);
    pid_t pid = fork();
    if (pid < 0) { FAIL("fork failed"); return; }
    if (pid == 0) {
        /* Child: become traced, stop so the parent attaches, then run the
         * check while TracerPid is non-zero. */
        if (ptrace(PTRACE_TRACEME, 0, NULL, NULL) != 0) _exit(2);
        raise(SIGSTOP);
        /* Confirm the tracer is attached before running the check. */
        FILE *f = fopen("/proc/self/status", "r");
        int traced = 0;
        if (f) {
            char line[256];
            while (fgets(line, sizeof(line), f)) {
                if (strncmp(line, "TracerPid:", 10) == 0) {
                    traced = atoi(line + 10) != 0;
                    break;
                }
            }
            fclose(f);
        }
        if (!traced) _exit(2);
        eai_min_security_lite_t sec;
        eai_min_sec_init(&sec, NULL);
        _exit(eai_min_sec_verify_boot(&sec) == EAI_OK ? 1 : 0);
    }
    int status = 0;
    /* First waitpid returns when the child stops on SIGSTOP; resume it,
     * then wait for its exit. */
    if (waitpid(pid, &status, 0) < 0) { FAIL("waitpid failed"); return; }
    if (WIFSTOPPED(status)) {
        ptrace(PTRACE_CONT, pid, NULL, NULL);
        if (waitpid(pid, &status, 0) < 0) { FAIL("waitpid failed"); return; }
    }
    if (!WIFEXITED(status)) { FAIL("traced child did not exit normally"); return; }
    if (WEXITSTATUS(status) == 2) {
        printf("(skipped: tracer refused) ");
        PASS();
        return;
    }
    if (WEXITSTATUS(status) != 0) {
        FAIL("verify_boot returned OK while the process was traced (fail-open)");
        return;
    }
    PASS();
}

/* A boot check that cannot read /proc/self/status must refuse (#123):
 * with no file descriptors available fopen fails, so the TracerPid check
 * cannot run -- fail closed, never permit. The child drops its fd limit
 * to zero (RLIMIT_NOFILE) so fopen fails with EMFILE; exit 2 means the
 * limit could not be set, so the parent treats the case as skipped
 * rather than failed. */
static void test_sec_verify_boot_status_unreadable_fails_closed(void)
{
    TEST(sec_verify_boot_status_unreadable_fails_closed);
    pid_t pid = fork();
    if (pid < 0) { FAIL("fork failed"); return; }
    if (pid == 0) {
        /* Child: exhaust the fd limit so fopen("/proc/self/status")
         * fails, then run the check. */
        struct rlimit rl = { 0, 0 };
        if (setrlimit(RLIMIT_NOFILE, &rl) != 0) _exit(2);
        eai_min_security_lite_t sec;
        eai_min_sec_init(&sec, NULL);
        _exit(eai_min_sec_verify_boot(&sec) == EAI_OK ? 1 : 0);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) { FAIL("waitpid failed"); return; }
    if (!WIFEXITED(status)) { FAIL("unreadable-status child did not exit normally"); return; }
    if (WEXITSTATUS(status) == 2) {
        printf("(skipped: rlimit refused) ");
        PASS();
        return;
    }
    if (WEXITSTATUS(status) != 0) {
        FAIL("verify_boot returned OK with /proc/self/status unreadable (fail-open)");
        return;
    }
    PASS();
}
#endif

static int g_spy_unload_calls = 0;
static eai_status_t g_spy_load_status = EAI_OK;
static eai_status_t g_spy_unload_status = EAI_OK;

static eai_status_t spy_load_model(eai_runtime_t *rt, const eai_model_manifest_t *m, const char *p)
{
    (void)m; (void)p;
    if (g_spy_load_status == EAI_OK) {
        rt->ctx = (void *)(uintptr_t)0x1;
    }
    return g_spy_load_status;
}

static eai_status_t spy_unload_model(eai_runtime_t *rt)
{
    g_spy_unload_calls++;
    if (g_spy_unload_status != EAI_OK) {
        return g_spy_unload_status;
    }
    rt->ctx = NULL;
    return EAI_OK;
}

static const eai_runtime_ops_t spy_ops = {
    .name         = "spy",
    .load_model   = spy_load_model,
    .unload_model = spy_unload_model,
};

static bool write_valid_eaim_file(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    uint32_t hdr[8] = {0x4D494145u, 1u, 1u, 2u, 2u, 6u, 0u, 0u};
    uint32_t desc[4] = {2u, 2u, 2u, 0u};
    float weights[6] = {0.5f, 0.5f, 0.1f, 0.1f, 0.2f, 0.0f};
    bool ok = (fwrite(hdr, sizeof(uint32_t), 8, f) == 8 &&
               fwrite(desc, sizeof(uint32_t), 4, f) == 4 &&
               fwrite(weights, sizeof(float), 6, f) == 6);
    fclose(f);
    return ok;
}

static void test_min_runtime_infer_bounds_and_null_guards(void)
{
    TEST(min_runtime_infer_bounds_and_null_guards);
    char buf[64];
    eai_min_runtime_t rt;
    memset(&rt, 0, sizeof(rt));

    if (eai_min_runtime_infer(NULL, "hi", buf, sizeof(buf)) != EAI_ERR_INVALID ||
        eai_min_runtime_infer(&rt, "hi", buf, sizeof(buf)) != EAI_ERR_RUNTIME) {
        FAIL("did not reject NULL or uninitialized runtime");
        return;
    }

    if (eai_min_runtime_create(&rt, EAI_RUNTIME_CUSTOM) != EAI_OK) {
        FAIL("runtime create failed");
        return;
    }
    if (eai_min_runtime_infer(&rt, "hi", buf, sizeof(buf)) != EAI_ERR_RUNTIME) {
        eai_min_runtime_destroy(&rt);
        FAIL("unloaded runtime did not return EAI_ERR_RUNTIME");
        return;
    }

    eai_model_manifest_t manifest;
    memset(&manifest, 0, sizeof(manifest));
    strncpy(manifest.name, "bounds-test", sizeof(manifest.name) - 1);
    if (eai_min_runtime_load(&rt, "bounds_missing.eaim", &manifest) != EAI_OK) {
        eai_min_runtime_destroy(&rt);
        FAIL("fallback load failed");
        return;
    }

    uint8_t canary[64];
    memset(canary, 0xAA, sizeof(canary));
    if (eai_min_runtime_infer(&rt, NULL, buf, sizeof(buf)) != EAI_ERR_INVALID ||
        eai_min_runtime_infer(&rt, "hi", NULL, sizeof(buf)) != EAI_ERR_INVALID ||
        eai_min_runtime_infer(&rt, "hi", (char *)canary, 0) != EAI_ERR_INVALID) {
        eai_min_runtime_destroy(&rt);
        FAIL("NULL prompt/output or output_size==0 was not rejected");
        return;
    }
    for (size_t i = 0; i < sizeof(canary); i++) {
        if (canary[i] != 0xAA) {
            eai_min_runtime_destroy(&rt);
            FAIL("output_size==0 wrote past zero-capacity buffer");
            return;
        }
    }

    /* output_size == 1 writes only the NUL terminator without overflowing canary[1..63]. */
    if (eai_min_runtime_infer(&rt, "hi", (char *)canary, 1) != EAI_OK || canary[0] != '\0') {
        eai_min_runtime_destroy(&rt);
        FAIL("output_size==1 did not terminate cleanly");
        return;
    }
    for (size_t i = 1; i < sizeof(canary); i++) {
        if (canary[i] != 0xAA) {
            eai_min_runtime_destroy(&rt);
            FAIL("output_size==1 overwrote past index 0");
            return;
        }
    }

    char tiny[8];
    if (eai_min_runtime_infer(&rt, "hi", tiny, sizeof(tiny)) != EAI_OK || strlen(tiny) != 7) {
        eai_min_runtime_destroy(&rt);
        FAIL("small buffer truncation failed");
        return;
    }

    eai_min_runtime_destroy(&rt);
    PASS();
}

static void test_min_runtime_reload_and_stub_ops_guards(void)
{
    TEST(min_runtime_reload_and_stub_ops_guards);
    const char *path1 = "test_min_reload_1.eaim";
    const char *path2 = "test_min_reload_2.eaim";
    const char *missing = "test_min_reload_missing.eaim";
    const char *fail_msg = NULL;
    eai_min_runtime_t rt;
    eai_runtime_t crt;
    bool rt_created = false;
    bool crt_inited = false;

    memset(&rt, 0, sizeof(rt));
    memset(&crt, 0, sizeof(crt));

    if (!write_valid_eaim_file(path1) || !write_valid_eaim_file(path2)) {
        fail_msg = "could not create temporary .eaim fixture files";
        goto cleanup;
    }

    eai_model_manifest_t manifest;
    memset(&manifest, 0, sizeof(manifest));
    strncpy(manifest.name, "reload-test", sizeof(manifest.name) - 1);

    if (eai_min_runtime_create(&rt, EAI_RUNTIME_CUSTOM) != EAI_OK) {
        fail_msg = "runtime create failed";
        goto cleanup;
    }
    rt_created = true;

    if (eai_min_runtime_load(&rt, path1, &manifest) != EAI_OK ||
        rt.base.ctx == NULL ||
        rt.model_path != path1) {
        fail_msg = "initial binary model load failed";
        goto cleanup;
    }

    char out[64];
    if (eai_min_runtime_infer(&rt, "hi", out, sizeof(out)) != EAI_OK ||
        strncmp(out, "class=", 6) != 0) {
        fail_msg = "binary model inference failed";
        goto cleanup;
    }

    /* Reload with another binary model, then with stub fallback: no leaked ctx across reloads. */
    if (eai_min_runtime_load(&rt, path2, &manifest) != EAI_OK || rt.base.ctx == NULL ||
        eai_min_runtime_load(&rt, missing, &manifest) != EAI_OK || rt.base.ctx != NULL ||
        rt.model_path != missing) {
        fail_msg = "reload or stub fallback failed";
        goto cleanup;
    }

    /* Failed load before unload preserves existing rt.model_path. */
    if (eai_min_runtime_load(&rt, "bad.eaim", NULL) != EAI_ERR_INVALID ||
        rt.model_path != missing || !rt.base.loaded) {
        fail_msg = "invalid load mutated model_path or unloaded runtime";
        goto cleanup;
    }

    /* If unload succeeds and the replacement load fails (leaving !base.loaded), model_path clears to NULL. */
    rt.base.ops = &spy_ops;
    g_spy_unload_calls = 0;
    g_spy_unload_status = EAI_OK;
    g_spy_load_status = EAI_ERR_IO;
    if (eai_min_runtime_load(&rt, "next.eaim", &manifest) != EAI_ERR_IO ||
        rt.base.loaded || rt.model_path != NULL) {
        rt.base.ops = &eai_runtime_stub_ops;
        fail_msg = "failed replacement load left stale model_path";
        goto cleanup;
    }
    rt.base.ops = &eai_runtime_stub_ops;

    /* Direct eai_runtime_load/unload contract: failing unload keeps loaded & manifest intact. */
    g_spy_unload_calls = 0;
    g_spy_load_status = EAI_OK;
    g_spy_unload_status = EAI_OK;
    if (eai_runtime_init(&crt, &spy_ops) != EAI_OK) {
        fail_msg = "spy eai_runtime_init failed";
        goto cleanup;
    }
    crt_inited = true;

    if (eai_runtime_load(&crt, &manifest, "m1") != EAI_OK ||
        g_spy_unload_calls != 0 ||
        eai_runtime_load(&crt, &manifest, "m2") != EAI_OK ||
        g_spy_unload_calls != 1) {
        fail_msg = "eai_runtime_load did not unload prior model on reload";
        goto cleanup;
    }

    g_spy_unload_status = EAI_ERR_IO;
    if (eai_runtime_load(&crt, &manifest, "m3") != EAI_ERR_IO ||
        g_spy_unload_calls != 2 ||
        !crt.loaded ||
        strcmp(crt.manifest.name, "reload-test") != 0) {
        fail_msg = "failed unload cleared loaded or manifest state";
        goto cleanup;
    }

    /* Recovery: retry once unload succeeds, then verify failed load_model clears state cleanly. */
    g_spy_unload_status = EAI_OK;
    g_spy_load_status = EAI_ERR_IO;
    if (eai_runtime_load(&crt, &manifest, "m3") != EAI_ERR_IO ||
        g_spy_unload_calls != 3 || crt.loaded || crt.ctx != NULL) {
        fail_msg = "failed reload left stale loaded state";
        goto cleanup;
    }

    /* Direct stub_ops NULL guards. */
    eai_inference_input_t in = {0};
    eai_inference_output_t iout;
    if (eai_runtime_stub_ops.init(NULL) != EAI_ERR_INVALID ||
        eai_runtime_stub_ops.load_model(NULL, &manifest, "x") != EAI_ERR_INVALID ||
        eai_runtime_stub_ops.infer(NULL, &in, &iout) != EAI_ERR_INVALID ||
        eai_runtime_stub_ops.unload_model(NULL) != EAI_ERR_INVALID) {
        fail_msg = "stub ops did not reject NULL arguments";
        goto cleanup;
    }
    eai_runtime_stub_ops.shutdown(NULL);

cleanup:
    if (crt_inited) {
        g_spy_unload_status = EAI_OK;
        eai_runtime_shutdown(&crt);
    }
    if (rt_created) eai_min_runtime_destroy(&rt);
    remove(path1);
    remove(path2);
    if (fail_msg) {
        FAIL(fail_msg);
        return;
    }
    PASS();
}

/* A 2x2 identity layer without bias: the answer is the larger input. */
static int write_identity_model(const char *path)
{
    const uint32_t head[] = {
        0x4D494145u, 1, 1, 2, 2, 6, 0, 0,   /* magic, version, layers, in, out, params */
        2, 2, 2, 0                          /* rows, cols, bias count, no activation */
    };
    const float params[] = { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    int ok = fwrite(head, sizeof(head), 1, f) == 1 && fwrite(params, sizeof(params), 1, f) == 1;
    return (fclose(f) == 0 && ok) ? 0 : -1;
}

/* The dense runtime read only the text of an input, so every sensor reading
 * got the answer for an all-zero one, with EAI_OK (#424). */
static void test_min_runtime_binary_input(void)
{
    TEST(min_runtime_binary_input);
    const char *path = "test_min_binary_input.eaim";
    const char *fail_msg = NULL;
    const float a[] = { 9.0f, -9.0f }, b[] = { -3.0f, 4.0f };
    /* An odd address: the caller's buffer need not be aligned for float. */
    _Alignas(float) unsigned char raw[sizeof(b) + 1];
    memcpy(raw + 1, b, sizeof(b));

    eai_model_manifest_t manifest;
    memset(&manifest, 0, sizeof(manifest));
    snprintf(manifest.name, sizeof(manifest.name), "identity");
    eai_min_runtime_t rt;
    if (write_identity_model(path) != 0 ||
        eai_min_runtime_create(&rt, EAI_RUNTIME_CUSTOM) != EAI_OK) {
        remove(path);
        FAIL("could not set up the identity model"); return;
    }
    if (eai_min_runtime_load(&rt, path, &manifest) != EAI_OK || rt.base.ctx == NULL) {
        fail_msg = "identity model did not load"; goto cleanup;
    }

    eai_inference_input_t in = { .binary = a, .binary_len = sizeof(a) };
    static eai_inference_output_t out;
    if (eai_runtime_infer(&rt.base, &in, &out) != EAI_OK ||
        strcmp(out.text, "class=0 confidence=9.0000") != 0) {
        fail_msg = "first reading: wrong answer"; goto cleanup;
    }
    in.binary = raw + 1;
    in.text = "zzz";       /* binary input is used instead of text */
    in.text_len = 3;       /* tokens_used counts the two samples, not this */
    if (eai_runtime_infer(&rt.base, &in, &out) != EAI_OK || out.tokens_used != 2 ||
        strcmp(out.text, "class=1 confidence=4.0000") != 0) {
        fail_msg = "second reading: wrong answer"; goto cleanup;
    }
    const size_t bad[] = { 0, 1, sizeof(float), sizeof(a) - 1, sizeof(a) + 1, 3 * sizeof(float) };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        in.binary_len = bad[i];
        if (eai_runtime_infer(&rt.base, &in, &out) != EAI_ERR_INVALID || out.text_len != 0) {
            fail_msg = "a wrong input size was accepted"; goto cleanup;
        }
    }
    const float not_finite[][2] = { { NAN, 5.0f }, { 5.0f, NAN }, { INFINITY, 0.0f }, { 0.0f, -INFINITY } };
    in.binary_len = sizeof(not_finite[0]);
    for (size_t i = 0; i < sizeof(not_finite) / sizeof(not_finite[0]); i++) {
        in.binary = not_finite[i];
        if (eai_runtime_infer(&rt.base, &in, &out) != EAI_ERR_INVALID || out.text_len != 0) {
            fail_msg = "a NaN or infinite sample was accepted"; goto cleanup;
        }
    }
    in.binary = NULL;      /* a length without data; the text must not answer for it */
    if (eai_runtime_infer(&rt.base, &in, &out) != EAI_ERR_INVALID || out.text_len != 0) {
        fail_msg = "a length without data was accepted"; goto cleanup;
    }
    in.binary_len = 0;
    in.text = "\xFF";
    in.text_len = 1;
    if (eai_runtime_infer(&rt.base, &in, &out) != EAI_OK || out.tokens_used != 1 ||
        strcmp(out.text, "class=0 confidence=1.0000") != 0) {
        fail_msg = "text input changed"; goto cleanup;
    }

cleanup:
    eai_min_runtime_destroy(&rt);
    remove(path);
    if (fail_msg) {
        FAIL(fail_msg); return;
    }
    PASS();
}

int main(void)
{
    printf("=== EAI Min Tests ===\n");

    test_memory_lite();
    test_memory_lite_long_key();
    test_obs_lite_long_counter_name();
    test_sensor_long_name();
    test_router_mode();
    test_cloud_https_not_downgraded();
    test_cloud_reply_is_unescaped();
    test_cloud_reply_finds_the_content_key();
    test_cloud_reply_malformed_falls_back_to_raw_body();
    test_cloud_reply_truncates_on_a_character();
    test_cloud_reply_reports_latency();
    test_cloud_silent_server_times_out();
    test_cloud_interrupted_reply_times_out();
    test_cloud_oversized_reply_is_an_error();
    test_cloud_checks_arguments_and_clears_output();
    test_load_unparseable_model_falls_back();
    test_load_missing_model_falls_back();
    test_load_empty_model_falls_back();
    test_load_mismatched_bias_model_falls_back();
    test_agent_tool_result_reaches_model();
    test_agent_tool_failure_reaches_model();
    test_agent_unknown_tool_failure_reaches_model();
    test_sec_verify_model_no_hash_fails_closed();
    test_sec_verify_model_empty_hash_fails_closed();
    test_sec_verify_boot_passes_when_untraced();
#ifdef __linux__
    test_sec_verify_boot_traced_fails_closed();
    test_sec_verify_boot_status_unreadable_fails_closed();
#endif
    test_min_runtime_infer_bounds_and_null_guards();
    test_min_runtime_reload_and_stub_ops_guards();
    test_min_runtime_binary_input();

    printf("\nResults: %d/%d passed, %d failed, %d skipped\n",
           tests_passed, tests_run, tests_failed, tests_skipped);
    return tests_failed > 0 ? 1 : 0;
}
