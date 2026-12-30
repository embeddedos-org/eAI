// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
//
// OPC-UA connector (framework/src/connector_opcua.c): HEL wire format,
// endpoint/timeout parameter validation, handshake failure paths and session
// teardown on reconnect, all against a loopback mock server.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eai/common.h"
#include "eai_fw/connector.h"
#include "test_net_util.h"

#ifdef EAI_HAS_HOST_SOCKETS

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

#define OPS (&eai_connector_opcua_ops)

typedef enum {
    SRV_ACK,            /* valid 28-byte ACK, then drain until the client closes */
    SRV_ERR,            /* reply "ERRF" instead of "ACKF" */
    SRV_CLOSE,          /* close right after accept, before any reply */
    SRV_TRUNCATED_ACK,  /* valid ACK header, then only 4 body bytes and close */
} srv_mode_t;

typedef struct {
    eai_test_sock_t listen_sock;
    eai_test_stop_t stop;
    srv_mode_t      mode;
    uint8_t         hel[512];
    size_t          hel_bytes;   /* bytes of the HEL message received */
    int             peer_closed; /* client closed its socket (recv returned 0) */
    eai_test_thread_t th;
    int             port;
} mock_srv_t;

static void srv_set_rcv_timeout(eai_test_sock_t s, int ms)
{
#ifdef _WIN32
    DWORD tv_ms = (DWORD)ms;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv_ms, sizeof(tv_ms));
#else
    struct timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif
}

static EAI_TEST_THREAD_RET_TYPE EAI_TEST_THREAD_CALL mock_srv_thread(void *arg)
{
    mock_srv_t *srv = (mock_srv_t *)arg;
    eai_test_sock_t client = eai_test_wait_accept(srv->listen_sock, 5000, &srv->stop);
    if (client == EAI_TEST_SOCK_INVALID) goto out;
    srv_set_rcv_timeout(client, 3000);

    if (srv->mode == SRV_CLOSE) {
        eai_test_sock_close(client);
        goto out;
    }

    if (eai_test_recv_exact(client, srv->hel, 8) == 0) {
        uint32_t len = eai_test_read_le32(&srv->hel[4]);
        if (len >= 8 && len <= sizeof(srv->hel) &&
            eai_test_recv_exact(client, srv->hel + 8, len - 8) == 0) {
            srv->hel_bytes = len;
        }
    }
    if (srv->hel_bytes == 0) {
        eai_test_sock_close(client);
        goto out;
    }

    uint8_t ack[28];
    if (srv->mode == SRV_ERR) {
        ack[0] = 'E'; ack[1] = 'R'; ack[2] = 'R'; ack[3] = 'F';
    } else {
        ack[0] = 'A'; ack[1] = 'C'; ack[2] = 'K'; ack[3] = 'F';
    }
    eai_test_write_le32(&ack[4], 28u);
    eai_test_write_le32(&ack[8], 0);
    eai_test_write_le32(&ack[12], 65536);
    eai_test_write_le32(&ack[16], 65536);
    eai_test_write_le32(&ack[20], 0);
    eai_test_write_le32(&ack[24], 0);

    size_t ack_send = (srv->mode == SRV_TRUNCATED_ACK) ? 12u : sizeof(ack);
    send(client, (const char *)ack, (int)ack_send, 0);

    if (srv->mode == SRV_ACK) {
        uint8_t drain[64];
        int n;
        while ((n = recv(client, (char *)drain, sizeof(drain), 0)) > 0) { }
        if (n == 0) srv->peer_closed = 1;
    }
    eai_test_sock_close(client);
out:
    eai_test_sock_close(srv->listen_sock);
    return EAI_TEST_THREAD_RET;
}

static int srv_start(mock_srv_t *srv, srv_mode_t mode)
{
    memset(srv, 0, sizeof(*srv));
    srv->mode = mode;
    srv->listen_sock = eai_test_start_loopback_listener(&srv->port, 0);
    if (srv->listen_sock == EAI_TEST_SOCK_INVALID) return -1;
    if (eai_test_thread_start(&srv->th, mock_srv_thread, srv) != 0) {
        eai_test_sock_close(srv->listen_sock);
        return -1;
    }
    return 0;
}

static void srv_join(mock_srv_t *srv)
{
    eai_test_stop_set(&srv->stop);
    eai_test_thread_join(srv->th);
}

/* Connect with one endpoint param and an optional timeout. */
static eai_status_t connect_ep(eai_fw_connector_t *conn, const char *ep, const char *timeout)
{
    eai_kv_t p[2] = {
        { .key = "endpoint", .value = ep },
        { .key = "timeout_ms", .value = timeout },
    };
    return OPS->connect(conn, p, timeout ? 2 : 1);
}

/* ---- functionality ---- */

static void test_hel_wire_format(void)
{
    TEST(hel_wire_format_matches_spec);
    mock_srv_t srv;
    if (srv_start(&srv, SRV_ACK) != 0) { FAIL("server start"); return; }

    char ep[96];
    snprintf(ep, sizeof(ep), "opc.tcp://127.0.0.1:%d/UA/Server", srv.port);
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    eai_status_t st = connect_ep(&conn, ep, NULL);
    eai_connector_state_t st_after_connect = conn.state;
    void *ctx = conn.ctx;
    eai_status_t dst = OPS->disconnect(&conn);
    srv_join(&srv);

    if (st != EAI_OK || st_after_connect != EAI_CONN_CONNECTED || !ctx) {
        FAIL("connect with host:port/path endpoint failed"); return;
    }
    if (dst != EAI_OK || conn.state != EAI_CONN_DISCONNECTED) {
        FAIL("disconnect did not report DISCONNECTED"); return;
    }
    size_t ep_len = strlen(ep);
    const uint8_t *h = srv.hel;
    if (srv.hel_bytes != 32 + ep_len) { FAIL("HEL total length != 32 + url length"); return; }
    if (memcmp(h, "HELF", 4) != 0) { FAIL("HEL header is not 'HELF'"); return; }
    if (eai_test_read_le32(h + 4) != 32 + ep_len) { FAIL("HEL MessageSize field wrong"); return; }
    if (eai_test_read_le32(h + 8) != 0) { FAIL("ProtocolVersion != 0"); return; }
    if (eai_test_read_le32(h + 12) != 65536 || eai_test_read_le32(h + 16) != 65536) {
        FAIL("Receive/SendBufferSize != 65536"); return;
    }
    if (eai_test_read_le32(h + 20) != 0 || eai_test_read_le32(h + 24) != 0) {
        FAIL("MaxMessageSize/MaxChunkCount != 0"); return;
    }
    if (eai_test_read_le32(h + 28) != ep_len || memcmp(h + 32, ep, ep_len) != 0) {
        FAIL("EndpointUrl not sent verbatim"); return;
    }
    if (!srv.peer_closed) { FAIL("disconnect did not close the socket"); return; }
    PASS();
}

static void test_endpoint_without_scheme_and_extra_params(void)
{
    TEST(endpoint_without_scheme_and_extra_params);
    mock_srv_t srv;
    if (srv_start(&srv, SRV_ACK) != 0) { FAIL("server start"); return; }

    char ep[64];
    snprintf(ep, sizeof(ep), "127.0.0.1:%d", srv.port);
    /* Unknown keys are ignored; 3600000 ms is the largest accepted timeout. */
    eai_kv_t p[3] = {
        { .key = "security_policy", .value = "None" },
        { .key = "endpoint", .value = ep },
        { .key = "timeout_ms", .value = "3600000" },
    };
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    eai_status_t st = OPS->connect(&conn, p, 3);
    eai_connector_state_t cs = conn.state;
    OPS->disconnect(&conn);
    srv_join(&srv);

    if (st != EAI_OK || cs != EAI_CONN_CONNECTED) { FAIL("connect failed"); return; }
    if (eai_test_read_le32(srv.hel + 28) != strlen(ep) ||
        memcmp(srv.hel + 32, ep, strlen(ep)) != 0) {
        FAIL("HEL url differs from scheme-less endpoint"); return;
    }
    PASS();
}

/* ---- edge cases / parameter validation (no network traffic) ---- */

static void test_rejects_invalid_endpoints(void)
{
    TEST(rejects_invalid_endpoints);
    char too_long[300];
    memset(too_long, 'a', sizeof(too_long));
    memcpy(too_long, "opc.tcp://", 10);
    too_long[256] = '\0'; /* 256 chars: one more than the 255 the context holds */

    const char *bad[] = {
        "",
        too_long,
        "opc.tcp://",                /* no host */
        "opc.tcp://:4840",           /* empty host before port */
        "opc.tcp:///UA/Server",      /* empty host before path */
        "opc.tcp://127.0.0.1:0",     /* port 0 */
        "opc.tcp://127.0.0.1:65536", /* port above range */
        "opc.tcp://127.0.0.1:-1",    /* negative port */
        "opc.tcp://127.0.0.1:abc",   /* non-numeric port */
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        eai_fw_connector_t conn;
        memset(&conn, 0, sizeof(conn));
        conn.state = EAI_CONN_CONNECTED;
        if (connect_ep(&conn, bad[i], NULL) != EAI_ERR_INVALID) {
            printf("[endpoint #%u] ", (unsigned)i);
            FAIL("malformed endpoint not rejected with EAI_ERR_INVALID"); return;
        }
        if (conn.state != EAI_CONN_ERROR) {
            printf("[endpoint #%u] ", (unsigned)i);
            FAIL("rejected endpoint did not set EAI_CONN_ERROR"); return;
        }
    }
    PASS();
}

static void test_rejects_invalid_timeouts(void)
{
    TEST(rejects_invalid_timeouts);
    const char *bad[] = { "", "abc", "10ms", "0", "-5", "3600001", NULL };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        eai_fw_connector_t conn;
        memset(&conn, 0, sizeof(conn));
        eai_kv_t p = { .key = "timeout_ms", .value = bad[i] };
        if (OPS->connect(&conn, &p, 1) != EAI_ERR_INVALID || conn.state != EAI_CONN_ERROR) {
            printf("[timeout #%u] ", (unsigned)i);
            FAIL("bad timeout_ms not rejected"); return;
        }
    }
    PASS();
}

static void test_rejects_invalid_connect_args(void)
{
    TEST(rejects_invalid_connect_args);
    if (OPS->connect(NULL, NULL, 0) != EAI_ERR_INVALID) { FAIL("NULL conn accepted"); return; }

    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    eai_kv_t p = { .key = "endpoint", .value = "opc.tcp://127.0.0.1:4840" };
    if (OPS->connect(&conn, &p, -1) != EAI_ERR_INVALID || conn.state != EAI_CONN_ERROR) {
        FAIL("negative param_count accepted"); return;
    }
    memset(&conn, 0, sizeof(conn));
    eai_kv_t nokey[2] = {
        { .key = "endpoint", .value = "opc.tcp://127.0.0.1:4840" },
        { .key = NULL, .value = "x" },
    };
    if (OPS->connect(&conn, nokey, 2) != EAI_ERR_INVALID || conn.state != EAI_CONN_ERROR) {
        FAIL("NULL param key accepted"); return;
    }
    PASS();
}

static void test_io_and_disconnect_null_args(void)
{
    TEST(io_and_disconnect_null_args);
    uint8_t buf[8];
    size_t nread = 77;
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    if (OPS->disconnect(NULL) != EAI_ERR_INVALID) { FAIL("disconnect(NULL)"); return; }
    if (OPS->read(NULL, "ns=2;s=X", buf, sizeof(buf), &nread) != EAI_ERR_INVALID || nread != 0) {
        FAIL("read(NULL conn) must be INVALID and zero bytes_read"); return;
    }
    if (OPS->read(&conn, NULL, buf, sizeof(buf), NULL) != EAI_ERR_INVALID) {
        FAIL("read(NULL node_id)"); return;
    }
    if (OPS->write(NULL, "ns=2;s=X", "1", 1) != EAI_ERR_INVALID ||
        OPS->write(&conn, NULL, "1", 1) != EAI_ERR_INVALID ||
        OPS->write(&conn, "", "1", 1) != EAI_ERR_INVALID) {
        FAIL("write with NULL conn / NULL or empty node_id"); return;
    }
    /* A NULL payload of length 0 is a valid call; only the missing session fails it. */
    if (OPS->write(&conn, "ns=2;s=X", NULL, 0) != EAI_ERR_CONNECT) {
        FAIL("write(NULL, 0) on unconnected conn must be EAI_ERR_CONNECT"); return;
    }
    /* Disconnecting a never-connected connector is harmless. */
    conn.state = EAI_CONN_ERROR;
    if (OPS->disconnect(&conn) != EAI_OK || conn.state != EAI_CONN_DISCONNECTED) {
        FAIL("disconnect of unconnected conn"); return;
    }
    PASS();
}

static void test_ops_table(void)
{
    TEST(ops_table_identity);
    if (strcmp(OPS->name, "opcua") != 0 || OPS->type != EAI_CONN_OPCUA ||
        !OPS->connect || !OPS->disconnect || !OPS->read || !OPS->write ||
        OPS->subscribe != NULL) {
        FAIL("opcua ops table fields wrong"); return;
    }
    PASS();
}

/* ---- error paths: handshake failures ---- */

static void expect_handshake_failure(const char *name, srv_mode_t mode)
{
    tests_run++;
    printf("  TEST %-44s ", name);
    mock_srv_t srv;
    if (srv_start(&srv, mode) != 0) { FAIL("server start"); return; }
    char ep[64];
    snprintf(ep, sizeof(ep), "opc.tcp://127.0.0.1:%d", srv.port);
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    eai_status_t st = connect_ep(&conn, ep, "1000");
    eai_connector_state_t cs = conn.state;
    uint8_t buf[4];
    size_t nread = 5;
    eai_status_t rst = OPS->read(&conn, "ns=2;s=X", buf, sizeof(buf), &nread);
    srv_join(&srv);

    if (st != EAI_ERR_CONNECT || cs != EAI_CONN_ERROR) {
        FAIL("handshake failure must return EAI_ERR_CONNECT with EAI_CONN_ERROR"); return;
    }
    if (rst != EAI_ERR_CONNECT || nread != 0) {
        FAIL("read after failed handshake must report EAI_ERR_CONNECT"); return;
    }
    tests_passed++;
    printf("[PASS]\n");
}

static void test_connection_refused(void)
{
    TEST(connection_refused);
    int port = 0;
    eai_test_sock_t s = eai_test_start_loopback_listener(&port, 0);
    if (s == EAI_TEST_SOCK_INVALID) { FAIL("listener"); return; }
    eai_test_sock_close(s); /* nothing listens on `port` any more */

    char ep[64];
    snprintf(ep, sizeof(ep), "opc.tcp://127.0.0.1:%d", port);
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    if (connect_ep(&conn, ep, "1000") != EAI_ERR_CONNECT || conn.state != EAI_CONN_ERROR) {
        FAIL("refused TCP connect must be EAI_ERR_CONNECT / EAI_CONN_ERROR"); return;
    }
    PASS();
}

/* ---- integration / regression: reconnect tears down the previous session ---- */

static void test_reconnect_closes_previous_session(void)
{
    TEST(reconnect_closes_previous_session);
    mock_srv_t a, b;
    if (srv_start(&a, SRV_ACK) != 0) { FAIL("server A start"); return; }
    if (srv_start(&b, SRV_ACK) != 0) { srv_join(&a); FAIL("server B start"); return; }

    char ep_a[64], ep_b[64];
    snprintf(ep_a, sizeof(ep_a), "opc.tcp://127.0.0.1:%d", a.port);
    snprintf(ep_b, sizeof(ep_b), "opc.tcp://127.0.0.1:%d", b.port);
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    eai_status_t sa = connect_ep(&conn, ep_a, NULL);
    eai_status_t sb = connect_ep(&conn, ep_b, NULL);
    eai_connector_state_t cs = conn.state;
    /* A must see EOF from the reconnect itself, before any disconnect(). */
    srv_join(&a);
    int a_closed = a.peer_closed;
    OPS->disconnect(&conn);
    srv_join(&b);

    if (sa != EAI_OK || sb != EAI_OK || cs != EAI_CONN_CONNECTED) {
        FAIL("sequential connects failed"); return;
    }
    if (!a_closed) { FAIL("reconnect leaked the first session's socket"); return; }
    if (!b.peer_closed) { FAIL("disconnect did not close the second session"); return; }
    PASS();
}

int main(void)
{
    printf("=== eai_test_fw_connector_opcua ===\n");
    test_ops_table();
    test_hel_wire_format();
    test_endpoint_without_scheme_and_extra_params();
    test_rejects_invalid_endpoints();
    test_rejects_invalid_timeouts();
    test_rejects_invalid_connect_args();
    test_io_and_disconnect_null_args();
    expect_handshake_failure("rejects_non_ack_reply", SRV_ERR);
    expect_handshake_failure("peer_closes_before_ack", SRV_CLOSE);
    expect_handshake_failure("rejects_truncated_ack_body", SRV_TRUNCATED_ACK);
    test_connection_refused();
    test_reconnect_closes_previous_session();
    printf("Results: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
#else
int main(void)
{
    printf("=== eai_test_fw_connector_opcua (skipped: no host sockets) ===\n");
    return 0;
}
#endif
