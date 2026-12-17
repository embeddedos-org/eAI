// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eai/common.h"
#include "eai_fw/connector.h"
#include "test_net_util.h"

#ifdef EAI_HAS_HOST_SOCKETS
typedef eai_test_sock_t test_sock_t;
#define TEST_SOCK_INVALID EAI_TEST_SOCK_INVALID
#define test_sock_close eai_test_sock_close
#define test_sleep_ms eai_test_sleep_ms
#define start_listener(out_port) eai_test_start_loopback_listener((out_port), 2000)
#define test_now_ms eai_test_now_ms

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

typedef struct {
    test_sock_t listen_fd;
    const uint8_t *resp;
    size_t resp_len;
    int hold_ms;
    int silent;
} mock_server_t;

static EAI_TEST_THREAD_RET_TYPE EAI_TEST_THREAD_CALL mock_server_thread(void *arg)
{
    mock_server_t *srv = (mock_server_t *)arg;
    test_sock_t client = eai_test_wait_accept(srv->listen_fd, 2000, NULL);
    if (client != TEST_SOCK_INVALID) {
        uint8_t req[12];
        size_t got = 0;
        while (got < sizeof(req)) {
            int n = recv(client, (char *)(req + got), (int)(sizeof(req) - got), 0);
            if (n <= 0) break;
            got += (size_t)n;
        }
        if (got == sizeof(req) && !srv->silent && srv->resp && srv->resp_len > 0) {
            uint8_t out[260];
            memcpy(out, srv->resp, srv->resp_len);
            if (srv->resp_len >= 2 && out[0] == 0xAA && out[1] == 0xBB) {
                /* Echo request transaction ID when sentinel 0xAABB is used */
                out[0] = req[0];
                out[1] = req[1];
            }
            send(client, (const char *)out, (int)srv->resp_len, 0);
        }
        if (srv->hold_ms > 0) {
            test_sleep_ms(srv->hold_ms);
        }
        test_sock_close(client);
    }
    test_sock_close(srv->listen_fd);
    return EAI_TEST_THREAD_RET;
}

static void run_with_server(mock_server_t *srv, int port,
                            const char *timeout_ms,
                            eai_status_t *out_conn_st, eai_status_t *out_read_st,
                            char *buf, size_t buf_size, size_t *out_bytes,
                            uint64_t *out_read_ms)
{
    eai_test_thread_t th;
    eai_test_thread_start(&th, mock_server_thread, srv);

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);

    eai_kv_t params[4] = {
        { "host", "127.0.0.1" },
        { "port", port_str },
        { "slave_id", "1" },
        { "timeout_ms", timeout_ms ? timeout_ms : "1000" },
    };

    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    conn.ops = &eai_connector_modbus_ops;

    *out_conn_st = conn.ops->connect(&conn, params, 4);
    *out_read_st = EAI_ERR_CONNECT;
    if (out_read_ms) *out_read_ms = 0;

    if (*out_conn_st == EAI_OK) {
        uint64_t t0 = test_now_ms();
        *out_read_st = conn.ops->read(&conn, "0", buf, buf_size, out_bytes);
        if (out_read_ms) *out_read_ms = test_now_ms() - t0;
        conn.ops->disconnect(&conn);
    }

    eai_test_thread_join(th);
}

static void test_modbus_read_conforming_response(void)
{
    TEST(modbus_read_conforming_response);
    int port = 0;
    test_sock_t lfd = start_listener(&port);
    if (lfd == TEST_SOCK_INVALID) { FAIL("failed to start listener"); return; }

    /* MBAP: TID=echo(0xAABB), PID=0, Len=5 (UID + 4-byte PDU), UID=1
     * PDU:  FC=0x03, byte_count=2, value=1234 (0x04D2) */
    const uint8_t resp[11] = {
        0xAA, 0xBB, 0x00, 0x00, 0x00, 0x05, 0x01,
        0x03, 0x02, 0x04, 0xD2
    };
    mock_server_t srv = {
        .listen_fd = lfd,
        .resp = resp,
        .resp_len = sizeof(resp),
        .hold_ms = 500,
        .silent = 0,
    };

    char buf[32] = {0};
    size_t n = 0;
    eai_status_t conn_st = EAI_ERR_CONNECT, read_st = EAI_ERR_INVALID;
    run_with_server(&srv, port, "1000", &conn_st, &read_st, buf, sizeof(buf), &n, NULL);

    if (conn_st != EAI_OK) { FAIL("connect failed"); return; }
    if (read_st != EAI_OK) { FAIL("expected EAI_OK"); return; }
    if (n != 4 || strcmp(buf, "1234") != 0) { FAIL("expected value '1234'"); return; }
    PASS();
}

static void test_modbus_read_rejects_short_pdu(void)
{
    TEST(modbus_read_rejects_short_pdu);
    int port = 0;
    test_sock_t lfd = start_listener(&port);
    if (lfd == TEST_SOCK_INVALID) { FAIL("failed to start listener"); return; }

    /* MBAP Len=3 (UID + 2-byte PDU: FC=0x03, byte_count=0) — no register data */
    const uint8_t resp[9] = {
        0xAA, 0xBB, 0x00, 0x00, 0x00, 0x03, 0x01,
        0x03, 0x00
    };
    mock_server_t srv = {
        .listen_fd = lfd,
        .resp = resp,
        .resp_len = sizeof(resp),
        .hold_ms = 0,
        .silent = 0,
    };

    char buf[32] = {0};
    size_t n = 0;
    eai_status_t conn_st = EAI_ERR_CONNECT, read_st = EAI_OK;
    run_with_server(&srv, port, "1000", &conn_st, &read_st, buf, sizeof(buf), &n, NULL);

    if (conn_st != EAI_OK) { FAIL("connect failed"); return; }
    if (read_st != EAI_ERR_PROTOCOL) { FAIL("expected EAI_ERR_PROTOCOL"); return; }
    PASS();
}

static void test_modbus_read_rejects_tid_mismatch(void)
{
    TEST(modbus_read_rejects_tid_mismatch);
    int port = 0;
    test_sock_t lfd = start_listener(&port);
    if (lfd == TEST_SOCK_INVALID) { FAIL("failed to start listener"); return; }

    /* Wrong Transaction ID (0x1234 instead of 0x0001) */
    const uint8_t resp[11] = {
        0x12, 0x34, 0x00, 0x00, 0x00, 0x05, 0x01,
        0x03, 0x02, 0x04, 0xD2
    };
    mock_server_t srv = {
        .listen_fd = lfd,
        .resp = resp,
        .resp_len = sizeof(resp),
        .hold_ms = 0,
        .silent = 0,
    };

    char buf[32] = {0};
    size_t n = 0;
    eai_status_t conn_st = EAI_ERR_CONNECT, read_st = EAI_OK;
    run_with_server(&srv, port, "1000", &conn_st, &read_st, buf, sizeof(buf), &n, NULL);

    if (conn_st != EAI_OK) { FAIL("connect failed"); return; }
    if (read_st != EAI_ERR_PROTOCOL) { FAIL("expected EAI_ERR_PROTOCOL"); return; }
    PASS();
}

static void test_modbus_read_timeout(void)
{
    TEST(modbus_read_timeout);
    int port = 0;
    test_sock_t lfd = start_listener(&port);
    if (lfd == TEST_SOCK_INVALID) { FAIL("failed to start listener"); return; }

    mock_server_t srv = {
        .listen_fd = lfd,
        .resp = NULL,
        .resp_len = 0,
        .hold_ms = 2000,
        .silent = 1,
    };

    char buf[32] = {0};
    size_t n = 0;
    uint64_t elapsed_ms = 0;
    eai_status_t conn_st = EAI_ERR_CONNECT, read_st = EAI_OK;
    run_with_server(&srv, port, "200", &conn_st, &read_st, buf, sizeof(buf), &n, &elapsed_ms);

    if (conn_st != EAI_OK) { FAIL("connect failed"); return; }
    if (read_st == EAI_OK) { FAIL("silent server must time out"); return; }
    if (elapsed_ms >= 1000) { FAIL("read waited for peer close instead of timing out"); return; }
    PASS();
}

static void run_write_with_server(mock_server_t *srv, int port,
                                  const char *timeout_ms,
                                  const void *data, size_t data_len,
                                  eai_status_t *out_conn_st, eai_status_t *out_write_st,
                                  eai_connector_state_t *out_state,
                                  uint64_t *out_write_ms)
{
    eai_test_thread_t th;
    eai_test_thread_start(&th, mock_server_thread, srv);

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);

    eai_kv_t params[4] = {
        { "host", "127.0.0.1" },
        { "port", port_str },
        { "slave_id", "1" },
        { "timeout_ms", timeout_ms ? timeout_ms : "1000" },
    };

    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    conn.ops = &eai_connector_modbus_ops;

    *out_conn_st = conn.ops->connect(&conn, params, 4);
    *out_write_st = EAI_ERR_CONNECT;
    if (out_write_ms) *out_write_ms = 0;

    if (*out_conn_st == EAI_OK) {
        uint64_t t0 = test_now_ms();
        *out_write_st = conn.ops->write(&conn, "10", data, data_len);
        if (out_write_ms) *out_write_ms = test_now_ms() - t0;
        if (out_state) *out_state = conn.state;
        conn.ops->disconnect(&conn);
    }

    eai_test_thread_join(th);
}

static void test_modbus_write_conforming_echo(void)
{
    TEST(modbus_write_conforming_echo);
    int port = 0;
    test_sock_t lfd = start_listener(&port);
    if (lfd == TEST_SOCK_INVALID) { FAIL("failed to start listener"); return; }

    /* Echo for FC=0x06, reg=10 (0x000A), val=123 (0x007B), Length=6 */
    const uint8_t resp[12] = {
        0xAA, 0xBB, 0x00, 0x00, 0x00, 0x06, 0x01,
        0x06, 0x00, 0x0A, 0x00, 0x7B
    };
    mock_server_t srv = {
        .listen_fd = lfd,
        .resp = resp,
        .resp_len = sizeof(resp),
        .hold_ms = 200,
        .silent = 0,
    };

    eai_status_t conn_st = EAI_ERR_CONNECT, write_st = EAI_ERR_INVALID;
    run_write_with_server(&srv, port, "1000", "123", 3, &conn_st, &write_st, NULL, NULL);

    if (conn_st != EAI_OK) { FAIL("connect failed"); return; }
    if (write_st != EAI_OK) { FAIL("expected EAI_OK"); return; }
    PASS();
}

static void test_modbus_write_unterminated_buffer(void)
{
    TEST(modbus_write_unterminated_buffer);
    int port = 0;
    test_sock_t lfd = start_listener(&port);
    if (lfd == TEST_SOCK_INVALID) { FAIL("failed to start listener"); return; }

    const uint8_t resp[12] = {
        0xAA, 0xBB, 0x00, 0x00, 0x00, 0x06, 0x01,
        0x06, 0x00, 0x0A, 0x00, 0x7B
    };
    mock_server_t srv = {
        .listen_fd = lfd,
        .resp = resp,
        .resp_len = sizeof(resp),
        .hold_ms = 200,
        .silent = 0,
    };

    const uint8_t raw[4] = { '1', '2', '3', '9' };
    eai_status_t conn_st = EAI_ERR_CONNECT, write_st = EAI_ERR_INVALID;
    run_write_with_server(&srv, port, "1000", raw, 3, &conn_st, &write_st, NULL, NULL);

    if (conn_st != EAI_OK) { FAIL("connect failed"); return; }
    if (write_st != EAI_OK) { FAIL("expected bounded 3-byte parse to yield 123"); return; }
    PASS();
}

static void test_modbus_write_rejects_oversized_string(void)
{
    TEST(modbus_write_rejects_oversized_string);
    int port = 0;
    test_sock_t lfd = start_listener(&port);
    if (lfd == TEST_SOCK_INVALID) { FAIL("failed to start listener"); return; }

    const uint8_t resp[12] = {
        0xAA, 0xBB, 0x00, 0x00, 0x00, 0x06, 0x01,
        0x06, 0x00, 0x0A, 0x00, 0x7B
    };
    mock_server_t srv = {
        .listen_fd = lfd,
        .resp = resp,
        .resp_len = sizeof(resp),
        .hold_ms = 0,
        .silent = 0,
    };

    const char *oversized = "0x00000000000000000000000000000004d2";
    eai_status_t conn_st = EAI_ERR_CONNECT, write_st = EAI_OK;
    run_write_with_server(&srv, port, "1000", oversized, strlen(oversized),
                          &conn_st, &write_st, NULL, NULL);

    if (conn_st != EAI_OK) { FAIL("connect failed"); return; }
    if (write_st != EAI_ERR_INVALID) { FAIL("expected EAI_ERR_INVALID instead of silent truncation"); return; }
    PASS();
}

static void test_modbus_write_exception_response(void)
{
    TEST(modbus_write_exception_response);
    int port = 0;
    test_sock_t lfd = start_listener(&port);
    if (lfd == TEST_SOCK_INVALID) { FAIL("failed to start listener"); return; }

    /* 9-byte exception response: Length=3 (UID + FC|0x80 + exception code 0x02) */
    const uint8_t resp[9] = {
        0xAA, 0xBB, 0x00, 0x00, 0x00, 0x03, 0x01,
        0x86, 0x02
    };
    mock_server_t srv = {
        .listen_fd = lfd,
        .resp = resp,
        .resp_len = sizeof(resp),
        .hold_ms = 2000,
        .silent = 0,
    };

    uint64_t elapsed_ms = 0;
    eai_connector_state_t state = EAI_CONN_DISCONNECTED;
    eai_status_t conn_st = EAI_ERR_CONNECT, write_st = EAI_OK;
    run_write_with_server(&srv, port, "2000", "123", 3, &conn_st, &write_st, &state, &elapsed_ms);

    if (conn_st != EAI_OK) { FAIL("connect failed"); return; }
    if (write_st != EAI_ERR_INVALID) { FAIL("expected EAI_ERR_INVALID on exception"); return; }
    if (state != EAI_CONN_CONNECTED) { FAIL("exception response must keep socket connected"); return; }
    if (elapsed_ms >= 1000) { FAIL("write stalled waiting for 12 bytes on 9-byte exception"); return; }
    PASS();
}

static void test_modbus_read_rejects_wrong_exception_fc(void)
{
    TEST(modbus_read_rejects_wrong_exception_fc);
    int port = 0;
    test_sock_t lfd = start_listener(&port);
    if (lfd == TEST_SOCK_INVALID) { FAIL("failed to start listener"); return; }

    const uint8_t resp[9] = {
        0xAA, 0xBB, 0x00, 0x00, 0x00, 0x03, 0x01,
        0x86, 0x02
    };
    mock_server_t srv = {
        .listen_fd = lfd,
        .resp = resp,
        .resp_len = sizeof(resp),
        .hold_ms = 0,
        .silent = 0,
    };

    char buf[32] = {0};
    size_t n = 0;
    eai_status_t conn_st = EAI_ERR_CONNECT, read_st = EAI_OK;
    run_with_server(&srv, port, "1000", &conn_st, &read_st, buf, sizeof(buf), &n, NULL);

    if (conn_st != EAI_OK) { FAIL("connect failed"); return; }
    if (read_st != EAI_ERR_PROTOCOL) { FAIL("expected EAI_ERR_PROTOCOL on mismatched exception FC"); return; }
    PASS();
}

/* Reconnecting without disconnect must close the previous socket instead of
 * leaking it: the first peer has to see the connection closed. */
static void test_modbus_reconnect_closes_previous_socket(void)
{
    TEST(modbus_reconnect_closes_previous_socket);
    int port_a = 0, port_b = 0;
    test_sock_t lfd_a = start_listener(&port_a);
    test_sock_t lfd_b = start_listener(&port_b);
    if (lfd_a == TEST_SOCK_INVALID || lfd_b == TEST_SOCK_INVALID) {
        if (lfd_a != TEST_SOCK_INVALID) test_sock_close(lfd_a);
        if (lfd_b != TEST_SOCK_INVALID) test_sock_close(lfd_b);
        FAIL("failed to start listeners"); return;
    }

    char pa[16], pb[16];
    snprintf(pa, sizeof(pa), "%d", port_a);
    snprintf(pb, sizeof(pb), "%d", port_b);
    eai_kv_t params_a[2] = { { "host", "127.0.0.1" }, { "port", pa } };
    eai_kv_t params_b[2] = { { "host", "127.0.0.1" }, { "port", pb } };

    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    conn.ops = &eai_connector_modbus_ops;

    int ok = 0;
    test_sock_t peer_a = TEST_SOCK_INVALID;
    if (conn.ops->connect(&conn, params_a, 2) == EAI_OK) {
        peer_a = eai_test_wait_accept(lfd_a, 2000, NULL);
    }
    if (peer_a != TEST_SOCK_INVALID) {
#ifdef _WIN32
        DWORD tv_ms = 2000;
        setsockopt(peer_a, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv_ms, sizeof(tv_ms));
#else
        struct timeval tv = { 2, 0 };
        setsockopt(peer_a, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif
        if (conn.ops->connect(&conn, params_b, 2) == EAI_OK) {
            char c;
            /* 0 = orderly close by the connector; -1 = still open (timeout). */
            ok = recv(peer_a, &c, 1, 0) == 0;
        }
        test_sock_close(peer_a);
    }
    conn.ops->disconnect(&conn);
    test_sock_close(lfd_a);
    test_sock_close(lfd_b);

    if (!ok) { FAIL("first socket was not closed on reconnect"); return; }
    PASS();
}

static void test_modbus_connect_rejects_bad_params(void)
{
    TEST(modbus_connect_rejects_bad_params);
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    conn.ops = &eai_connector_modbus_ops;

    const eai_kv_t bad[][1] = {
        { { "port", "0" } },
        { { "port", "65536" } },
        { { "port", "502x" } },
        { { "port", "" } },
        { { "slave_id", "256" } },
        { { "slave_id", "-1" } },
        { { "slave_id", "abc" } },
        { { "host", "" } },
        { { "host", NULL } },
        { { NULL, "502" } },
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        conn.state = EAI_CONN_DISCONNECTED;
        if (conn.ops->connect(&conn, bad[i], 1) != EAI_ERR_INVALID ||
            conn.state != EAI_CONN_ERROR) {
            char msg[64];
            snprintf(msg, sizeof(msg), "bad param #%u accepted", (unsigned)i);
            FAIL(msg); return;
        }
    }
    conn.state = EAI_CONN_DISCONNECTED;
    if (conn.ops->connect(&conn, NULL, 1) != EAI_ERR_INVALID || conn.state != EAI_CONN_ERROR) {
        FAIL("NULL params with count 1 accepted"); return;
    }
    if (conn.ops->connect(NULL, NULL, 0) != EAI_ERR_INVALID) {
        FAIL("NULL conn accepted"); return;
    }

    /* A refused TCP connect leaves the connector in the error state. */
    int port = 0;
    test_sock_t lfd = start_listener(&port);
    if (lfd == TEST_SOCK_INVALID) { FAIL("failed to start listener"); return; }
    test_sock_close(lfd); /* nothing listens on port now */
    char ps[16];
    snprintf(ps, sizeof(ps), "%d", port);
    eai_kv_t refused[2] = { { "host", "127.0.0.1" }, { "port", ps } };
    conn.state = EAI_CONN_DISCONNECTED;
    if (conn.ops->connect(&conn, refused, 2) != EAI_ERR_CONNECT ||
        conn.state != EAI_CONN_ERROR) {
        FAIL("failed TCP connect did not set EAI_CONN_ERROR"); return;
    }
    PASS();
}

int main(void)
{
    printf("=== eai_test_modbus ===\n");
    test_modbus_read_conforming_response();
    test_modbus_read_rejects_short_pdu();
    test_modbus_read_rejects_tid_mismatch();
    test_modbus_read_rejects_wrong_exception_fc();
    test_modbus_read_timeout();
    test_modbus_write_conforming_echo();
    test_modbus_write_unterminated_buffer();
    test_modbus_write_rejects_oversized_string();
    test_modbus_write_exception_response();
    test_modbus_reconnect_closes_previous_socket();
    test_modbus_connect_rejects_bad_params();
    printf("Results: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
#else
int main(void)
{
    printf("=== eai_test_modbus (skipped: no host sockets) ===\n");
    return 0;
}
#endif
