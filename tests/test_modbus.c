// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eai/common.h"
#include "eai_fw/connector.h"

#ifdef EAI_HAS_HOST_SOCKETS
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <process.h>
typedef SOCKET test_sock_t;
#define TEST_SOCK_INVALID INVALID_SOCKET
#define test_sock_close closesocket
#define test_sleep_ms(ms) Sleep(ms)
#else
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <pthread.h>
typedef int test_sock_t;
#define TEST_SOCK_INVALID (-1)
#define test_sock_close close
static void test_sleep_ms(int ms)
{
    struct timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    select(0, NULL, NULL, NULL, &tv);
}
#endif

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

#ifdef _WIN32
static unsigned __stdcall mock_server_thread(void *arg)
#else
static void *mock_server_thread(void *arg)
#endif
{
    mock_server_t *srv = (mock_server_t *)arg;
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(srv->listen_fd, &rfds);
    struct timeval accept_wait = { .tv_sec = 2, .tv_usec = 0 };
#ifdef _WIN32
    int ready = select(0, &rfds, NULL, NULL, &accept_wait);
#else
    int ready = select(srv->listen_fd + 1, &rfds, NULL, NULL, &accept_wait);
#endif
    test_sock_t client = (ready > 0) ? accept(srv->listen_fd, NULL, NULL) : TEST_SOCK_INVALID;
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
#ifdef _WIN32
    return 0;
#else
    return NULL;
#endif
}

static test_sock_t start_listener(int *out_port)
{
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    test_sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == TEST_SOCK_INVALID) return TEST_SOCK_INVALID;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(fd, 1) != 0) {
        test_sock_close(fd);
        return TEST_SOCK_INVALID;
    }

#ifdef _WIN32
    DWORD accept_tv = 2000;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char *)&accept_tv, sizeof(accept_tv));
#else
    struct timeval accept_tv = { .tv_sec = 2, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &accept_tv, sizeof(accept_tv));
#endif

#ifdef _WIN32
    int len = sizeof(addr);
#else
    socklen_t len = sizeof(addr);
#endif
    if (getsockname(fd, (struct sockaddr *)&addr, &len) != 0) {
        test_sock_close(fd);
        return TEST_SOCK_INVALID;
    }
    *out_port = ntohs(addr.sin_port);
    return fd;
}

static uint64_t test_now_ms(void)
{
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000u + (uint64_t)(tv.tv_usec / 1000);
#endif
}

static void run_with_server(mock_server_t *srv, int port,
                            const char *timeout_ms,
                            eai_status_t *out_conn_st, eai_status_t *out_read_st,
                            char *buf, size_t buf_size, size_t *out_bytes,
                            uint64_t *out_read_ms)
{
#ifdef _WIN32
    HANDLE th = (HANDLE)_beginthreadex(NULL, 0, mock_server_thread, srv, 0, NULL);
#else
    pthread_t th;
    pthread_create(&th, NULL, mock_server_thread, srv);
#endif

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

#ifdef _WIN32
    WaitForSingleObject(th, INFINITE);
    CloseHandle(th);
#else
    pthread_join(th, NULL);
#endif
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
#ifdef _WIN32
    HANDLE th = (HANDLE)_beginthreadex(NULL, 0, mock_server_thread, srv, 0, NULL);
#else
    pthread_t th;
    pthread_create(&th, NULL, mock_server_thread, srv);
#endif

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

#ifdef _WIN32
    WaitForSingleObject(th, INFINITE);
    CloseHandle(th);
#else
    pthread_join(th, NULL);
#endif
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
