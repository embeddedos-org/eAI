// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eai/common.h"
#include "eai_fw/connector.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while (0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while (0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while (0)

#ifdef EAI_HAS_HOST_SOCKETS
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <process.h>
typedef SOCKET mqtt_sock_t;
typedef HANDLE mqtt_thread_t;
#define MQTT_SOCK_INVALID INVALID_SOCKET
#define mqtt_sock_close closesocket
#define mqtt_sleep_ms(ms) Sleep(ms)
#else
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <pthread.h>
typedef int mqtt_sock_t;
typedef pthread_t mqtt_thread_t;
#define MQTT_SOCK_INVALID (-1)
#define mqtt_sock_close close
static void mqtt_sleep_ms(int ms)
{
    struct timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    select(0, NULL, NULL, NULL, &tv);
}
#endif

static uint64_t mqtt_now_ms(void)
{
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000u + (uint64_t)(tv.tv_usec / 1000);
#endif
}

static mqtt_sock_t mqtt_start_listener(int *out_port)
{
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return MQTT_SOCK_INVALID;
#endif
    mqtt_sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == MQTT_SOCK_INVALID) return MQTT_SOCK_INVALID;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(fd, 1) != 0) {
        mqtt_sock_close(fd);
        return MQTT_SOCK_INVALID;
    }

#ifdef _WIN32
    int alen = sizeof(addr);
#else
    socklen_t alen = sizeof(addr);
#endif
    if (getsockname(fd, (struct sockaddr *)&addr, &alen) != 0) {
        mqtt_sock_close(fd);
        return MQTT_SOCK_INVALID;
    }
    *out_port = (int)ntohs(addr.sin_port);
    return fd;
}

static mqtt_sock_t mqtt_wait_accept(mqtt_sock_t lfd, const volatile int *stop_flag)
{
    for (int elapsed = 0; elapsed < 5000 && (!stop_flag || !*stop_flag); elapsed += 50) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(lfd, &rfds);
        struct timeval tv = { .tv_sec = 0, .tv_usec = 50000 };
#ifdef _WIN32
        int ready = select(0, &rfds, NULL, NULL, &tv);
#else
        int ready = select(lfd + 1, &rfds, NULL, NULL, &tv);
#endif
        if (ready > 0 && FD_ISSET(lfd, &rfds)) {
            return accept(lfd, NULL, NULL);
        }
        if (ready < 0) break;
    }
    return MQTT_SOCK_INVALID;
}

static int mqtt_recv_exact_srv(mqtt_sock_t s, uint8_t *buf, size_t len)
{
    size_t got = 0;
    while (got < len) {
        int n = recv(s, (char *)(buf + got), (int)(len - got), 0);
        if (n <= 0) return -1;
        got += (size_t)n;
    }
    return 0;
}

static int mqtt_read_packet_srv(mqtt_sock_t s, uint8_t *out_type, uint8_t *payload,
                                size_t cap, size_t *out_len)
{
    uint8_t hdr = 0;
    if (mqtt_recv_exact_srv(s, &hdr, 1) != 0) return -1;
    uint32_t rem = 0, mul = 1;
    uint8_t b = 0;
    for (int i = 0; i < 4; i++) {
        if (mqtt_recv_exact_srv(s, &b, 1) != 0) return -1;
        rem += (uint32_t)(b & 0x7Fu) * mul;
        mul *= 128u;
        if ((b & 0x80u) == 0) break;
    }
    if (rem > cap) return -1;
    if (rem > 0 && mqtt_recv_exact_srv(s, payload, rem) != 0) return -1;
    *out_type = hdr;
    *out_len = (size_t)rem;
    return 0;
}

typedef enum {
    MOCK_BROKER_NORMAL = 0,
    MOCK_BROKER_STALL_CONNACK,
    MOCK_BROKER_SUBACK_FAIL,
    MOCK_BROKER_BAD_VARINT,
    MOCK_BROKER_TRUNCATED_PUBLISH,
    MOCK_BROKER_SHORT_PUBLISH_HDR,
    MOCK_BROKER_OVERSIZED_PUBLISH,
    MOCK_BROKER_CAPTURE,
} mock_broker_mode_t;

typedef struct {
    mqtt_sock_t        lfd;
    volatile int       stop;
    mock_broker_mode_t mode;
    int                saw_publish;
    int                saw_disconnect;
    uint8_t            cap[4096];   /* MOCK_BROKER_CAPTURE: raw bytes after CONNACK */
    size_t             cap_len;
} mock_broker_t;

#ifdef _WIN32
static unsigned __stdcall mock_broker_thread(void *arg)
#else
static void *mock_broker_thread(void *arg)
#endif
{
    mock_broker_t *srv = (mock_broker_t *)arg;
    mqtt_sock_t cli = mqtt_wait_accept(srv->lfd, &srv->stop);
    if (cli != MQTT_SOCK_INVALID) {
        uint8_t ptype = 0, buf[1024];
        size_t plen = 0;
        if (mqtt_read_packet_srv(cli, &ptype, buf, sizeof(buf), &plen) == 0 &&
            (ptype & 0xF0u) == 0x10u) {
            if (srv->mode == MOCK_BROKER_STALL_CONNACK) {
                for (int w = 0; w < 2000 && !srv->stop; w += 20) mqtt_sleep_ms(20);
            } else {
                const uint8_t connack[4] = { 0x20, 0x02, 0x00, 0x00 };
                send(cli, (const char *)connack, sizeof(connack), 0);

                if (srv->mode == MOCK_BROKER_CAPTURE) {
                    /* Record every byte the client sends until it closes. */
                    while (!srv->stop && srv->cap_len < sizeof(srv->cap)) {
                        int n = recv(cli, (char *)(srv->cap + srv->cap_len),
                                     (int)(sizeof(srv->cap) - srv->cap_len), 0);
                        if (n <= 0) break;
                        srv->cap_len += (size_t)n;
                    }
                } else if (srv->mode == MOCK_BROKER_BAD_VARINT) {
                    const uint8_t bad[6] = { 0x30, 0x80, 0x80, 0x80, 0x80, 0x01 };
                    send(cli, (const char *)bad, sizeof(bad), 0);
                } else if (srv->mode == MOCK_BROKER_TRUNCATED_PUBLISH) {
                    /* PUBLISH remaining=4, tlen=10 -> 2 + 10 > 4 */
                    const uint8_t bad[6] = { 0x30, 0x04, 0x00, 0x0A, 'a', 'b' };
                    send(cli, (const char *)bad, sizeof(bad), 0);
                } else if (srv->mode == MOCK_BROKER_SHORT_PUBLISH_HDR) {
                    /* PUBLISH remaining=1 (< 2) */
                    const uint8_t bad[3] = { 0x30, 0x01, 0x00 };
                    send(cli, (const char *)bad, sizeof(bad), 0);
                } else if (srv->mode == MOCK_BROKER_OVERSIZED_PUBLISH) {
                    /* PUBLISH remaining=2000 (0xD0 0x0F) */
                    const uint8_t bad[3] = { 0x30, 0xD0, 0x0F };
                    send(cli, (const char *)bad, sizeof(bad), 0);
                } else {
                    while (!srv->stop &&
                           mqtt_read_packet_srv(cli, &ptype, buf, sizeof(buf), &plen) == 0) {
                        uint8_t top = ptype & 0xF0u;
                        if (top == 0x80u && plen >= 2) {
                            uint8_t suback[5] = {
                                0x90, 0x03, buf[0], buf[1],
                                (uint8_t)(srv->mode == MOCK_BROKER_SUBACK_FAIL ? 0x80 : 0x00)
                            };
                            send(cli, (const char *)suback, sizeof(suback), 0);
                        } else if (top == 0x30u) {
                            srv->saw_publish = 1;
                            /* Reply with PUBLISH topic="t/ok" payload="23.5" */
                            const uint8_t pub[12] = {
                                0x30, 0x0A, 0x00, 0x04, 't', '/', 'o', 'k', '2', '3', '.', '5'
                            };
                            send(cli, (const char *)pub, sizeof(pub), 0);
                        } else if (top == 0xE0u) {
                            srv->saw_disconnect = 1;
                            break;
                        }
                    }
                }
            }
        }
        mqtt_sock_close(cli);
    }
    mqtt_sock_close(srv->lfd);
#ifdef _WIN32
    return 0;
#else
    return NULL;
#endif
}

static int start_broker(mock_broker_t *srv, mock_broker_mode_t mode, int *out_port,
                        mqtt_thread_t *out_th)
{
    memset(srv, 0, sizeof(*srv));
    srv->mode = mode;
    srv->lfd = mqtt_start_listener(out_port);
    if (srv->lfd == MQTT_SOCK_INVALID) return -1;
#ifdef _WIN32
    uintptr_t h = _beginthreadex(NULL, 0, mock_broker_thread, srv, 0, NULL);
    if (h == 0) { mqtt_sock_close(srv->lfd); return -1; }
    *out_th = (HANDLE)h;
#else
    if (pthread_create(out_th, NULL, mock_broker_thread, srv) != 0) {
        mqtt_sock_close(srv->lfd);
        return -1;
    }
#endif
    return 0;
}

static void stop_broker(mock_broker_t *srv, mqtt_thread_t th)
{
    srv->stop = 1;
#ifdef _WIN32
    WaitForSingleObject(th, INFINITE);
    CloseHandle(th);
#else
    pthread_join(th, NULL);
#endif
}

static void test_mqtt_connect_validation_errors(void)
{
    TEST(mqtt_connect_validation_errors);
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    char long_broker[300];
    memset(long_broker, 'b', sizeof(long_broker) - 1);
    long_broker[sizeof(long_broker) - 1] = '\0';

    eai_kv_t bad_port = { "port", "70000" };
    eai_kv_t bad_to   = { "timeout_ms", "0" };
    eai_kv_t bad_brk  = { "broker", long_broker };
    eai_kv_t bad_null = { "broker", NULL };

    if (eai_connector_mqtt_ops.connect(NULL, NULL, 0) != EAI_ERR_INVALID ||
        eai_connector_mqtt_ops.connect(&conn, NULL, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_mqtt_ops.connect(&conn, &bad_port, -1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_mqtt_ops.connect(&conn, &bad_port, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_mqtt_ops.connect(&conn, &bad_to, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_mqtt_ops.connect(&conn, &bad_brk, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_mqtt_ops.connect(&conn, &bad_null, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR) {
        FAIL("malformed connect args should return EAI_ERR_INVALID + EAI_CONN_ERROR");
        return;
    }
    PASS();
}

static void test_mqtt_connect_sub_write_read_roundtrip(void)
{
    TEST(mqtt_connect_sub_write_read_roundtrip);
    mock_broker_t srv;
    mqtt_thread_t th;
    int port = 0;
    if (start_broker(&srv, MOCK_BROKER_NORMAL, &port, &th) != 0) {
        FAIL("start broker"); return;
    }

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);
    eai_kv_t params[3] = {
        { "broker", "127.0.0.1" },
        { "port", port_str },
        { "timeout_ms", "1000" },
    };
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    int ok = 0;
    if (eai_connector_mqtt_ops.connect(&conn, params, 3) != EAI_OK ||
        conn.state != EAI_CONN_CONNECTED) {
        FAIL("connect failed"); goto out;
    }
    if (eai_connector_mqtt_ops.subscribe(&conn, "t/ok", NULL) != EAI_OK) {
        FAIL("subscribe failed"); goto out_disc;
    }
    if (eai_connector_mqtt_ops.write(&conn, "t/ok", "hello", 5) != EAI_OK) {
        FAIL("write failed"); goto out_disc;
    }

    char buf[32];
    size_t nread = 99;
    /* Guard check: zero buf_size or NULL buf must fail without reading socket */
    if (eai_connector_mqtt_ops.read(&conn, "t/ok", buf, 0, &nread) != EAI_ERR_INVALID ||
        nread != 0 ||
        eai_connector_mqtt_ops.read(&conn, "t/ok", NULL, sizeof(buf), &nread) != EAI_ERR_INVALID) {
        FAIL("zero/NULL read buffer was not rejected"); goto out_disc;
    }

    if (eai_connector_mqtt_ops.read(&conn, "t/ok", buf, sizeof(buf), &nread) != EAI_OK ||
        nread != 4 || strcmp(buf, "23.5") != 0) {
        FAIL("read payload mismatch"); goto out_disc;
    }
    ok = 1;

out_disc:
    eai_connector_mqtt_ops.disconnect(&conn);
out:
    stop_broker(&srv, th);
    if (ok) {
        if (srv.saw_publish && srv.saw_disconnect) PASS();
        else FAIL("broker missed publish or disconnect");
    }
}

static void test_mqtt_rejects_oversized_topics_and_suback_fail(void)
{
    TEST(mqtt_rejects_oversized_topics_and_suback_fail);
    mock_broker_t srv;
    mqtt_thread_t th;
    int port = 0;
    if (start_broker(&srv, MOCK_BROKER_SUBACK_FAIL, &port, &th) != 0) {
        FAIL("start broker"); return;
    }

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);
    eai_kv_t params[2] = { { "broker", "127.0.0.1" }, { "port", port_str } };
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    if (eai_connector_mqtt_ops.connect(&conn, params, 2) != EAI_OK) {
        stop_broker(&srv, th);
        FAIL("connect failed"); return;
    }

    char huge_topic[1100];
    memset(huge_topic, 't', sizeof(huge_topic) - 1);
    huge_topic[sizeof(huge_topic) - 1] = '\0';

    char sub_long[260];
    memset(sub_long, 's', sizeof(sub_long) - 1);
    sub_long[sizeof(sub_long) - 1] = '\0';

    int ok = 1;
    if (eai_connector_mqtt_ops.write(&conn, huge_topic, "x", 1) != EAI_ERR_INVALID ||
        eai_connector_mqtt_ops.write(&conn, "", "x", 1) != EAI_ERR_INVALID ||
        eai_connector_mqtt_ops.write(&conn, "a/b", NULL, 2) != EAI_ERR_INVALID) {
        ok = 0;
        FAIL("write did not reject oversized topic or invalid args");
    } else if (eai_connector_mqtt_ops.subscribe(&conn, sub_long, NULL) != EAI_ERR_INVALID) {
        ok = 0;
        FAIL("subscribe did not reject oversized topic");
    } else if (eai_connector_mqtt_ops.subscribe(&conn, "t/deny", NULL) != EAI_ERR_PROTOCOL) {
        ok = 0;
        FAIL("subscribe did not reject SUBACK 0x80");
    } else if (conn.state != EAI_CONN_DISCONNECTED ||
               eai_connector_mqtt_ops.write(&conn, "t/ok", "x", 1) != EAI_ERR_CONNECT) {
        ok = 0;
        FAIL("SUBACK rejection did not drop connection");
    }

    eai_connector_mqtt_ops.disconnect(&conn);
    stop_broker(&srv, th);
    if (ok) PASS();
}

static void run_malformed_read_case(const char *label, mock_broker_mode_t mode)
{
    (void)label;
    mock_broker_t srv;
    mqtt_thread_t th;
    int port = 0;
    if (start_broker(&srv, mode, &port, &th) != 0) {
        FAIL("start broker"); return;
    }

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);
    eai_kv_t params[3] = {
        { "broker", "127.0.0.1" },
        { "port", port_str },
        { "timeout_ms", "1000" },
    };
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    if (eai_connector_mqtt_ops.connect(&conn, params, 3) != EAI_OK) {
        stop_broker(&srv, th);
        FAIL("connect failed"); return;
    }

    char buf[64];
    memset(buf, 0x5A, sizeof(buf));
    size_t nread = 77;
    eai_status_t st = eai_connector_mqtt_ops.read(&conn, "t", buf, sizeof(buf), &nread);
    stop_broker(&srv, th);

    if (st != EAI_ERR_PROTOCOL || nread != 0 || conn.state != EAI_CONN_DISCONNECTED) {
        FAIL("malformed packet should return EAI_ERR_PROTOCOL and drop connection");
        return;
    }
    PASS();
}

static void test_mqtt_read_rejects_bad_varint(void)
{
    TEST(mqtt_read_rejects_bad_varint);
    run_malformed_read_case("bad_varint", MOCK_BROKER_BAD_VARINT);
}

static void test_mqtt_read_rejects_truncated_publish_underflow(void)
{
    TEST(mqtt_read_rejects_truncated_publish_underflow);
    run_malformed_read_case("truncated_publish", MOCK_BROKER_TRUNCATED_PUBLISH);
}

static void test_mqtt_read_rejects_short_publish_hdr(void)
{
    TEST(mqtt_read_rejects_short_publish_hdr);
    run_malformed_read_case("short_publish_hdr", MOCK_BROKER_SHORT_PUBLISH_HDR);
}

static void test_mqtt_read_rejects_oversized_packet(void)
{
    TEST(mqtt_read_rejects_oversized_packet);
    run_malformed_read_case("oversized_publish", MOCK_BROKER_OVERSIZED_PUBLISH);
}

static void test_mqtt_connect_timeout_on_stalling_broker(void)
{
    TEST(mqtt_connect_timeout_on_stalling_broker);
    mock_broker_t srv;
    mqtt_thread_t th;
    int port = 0;
    if (start_broker(&srv, MOCK_BROKER_STALL_CONNACK, &port, &th) != 0) {
        FAIL("start broker"); return;
    }

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);
    eai_kv_t params[3] = {
        { "broker", "127.0.0.1" },
        { "port", port_str },
        { "timeout_ms", "150" },
    };
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    uint64_t t0 = mqtt_now_ms();
    eai_status_t st = eai_connector_mqtt_ops.connect(&conn, params, 3);
    uint64_t elapsed = mqtt_now_ms() - t0;

    stop_broker(&srv, th);

    if (st != EAI_ERR_CONNECT || conn.state != EAI_CONN_ERROR) {
        FAIL("expected EAI_ERR_CONNECT and EAI_CONN_ERROR on stalling broker");
        return;
    }
    if (elapsed > 1500u) {
        FAIL("stalling broker exceeded socket timeout");
        return;
    }
    PASS();
}

static void test_mqtt_failed_reconnect_tears_down_session(void)
{
    TEST(mqtt_failed_reconnect_tears_down_session);
    mock_broker_t srv;
    mqtt_thread_t th;
    int port = 0;
    if (start_broker(&srv, MOCK_BROKER_NORMAL, &port, &th) != 0) {
        FAIL("start broker"); return;
    }

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);
    eai_kv_t params[2] = { { "broker", "127.0.0.1" }, { "port", port_str } };
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    if (eai_connector_mqtt_ops.connect(&conn, params, 2) != EAI_OK ||
        conn.state != EAI_CONN_CONNECTED) {
        stop_broker(&srv, th);
        FAIL("initial connect failed"); return;
    }

    eai_kv_t bad_port = { "port", "70000" };
    char buf[32];
    size_t nread = 99;
    int ok = 1;
    if (eai_connector_mqtt_ops.connect(&conn, &bad_port, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR) {
        ok = 0;
        FAIL("invalid reconnect should return EAI_ERR_INVALID and set EAI_CONN_ERROR");
    } else if (eai_connector_mqtt_ops.write(&conn, "t/ok", "x", 1) != EAI_ERR_CONNECT ||
               eai_connector_mqtt_ops.read(&conn, "t/ok", buf, sizeof(buf), &nread) != EAI_ERR_CONNECT ||
               nread != 0) {
        ok = 0;
        FAIL("failed reconnect left prior session active");
    } else if (eai_connector_mqtt_ops.disconnect(&conn) != EAI_OK ||
               conn.state != EAI_CONN_DISCONNECTED) {
        ok = 0;
        FAIL("disconnect after failed reconnect did not reset state");
    }

    stop_broker(&srv, th);
    if (ok) PASS();
}
#else
static void test_mqtt_baremetal_stubs(void)
{
    TEST(mqtt_baremetal_stubs);
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    uint8_t buf[16];
    size_t nread = 99;
    if (eai_connector_mqtt_ops.connect(&conn, NULL, 0) != EAI_ERR_UNSUPPORTED ||
        eai_connector_mqtt_ops.disconnect(&conn) != EAI_ERR_UNSUPPORTED ||
        eai_connector_mqtt_ops.read(&conn, "t", buf, sizeof(buf), &nread) != EAI_ERR_UNSUPPORTED ||
        nread != 0 ||
        eai_connector_mqtt_ops.write(&conn, "t", "x", 1) != EAI_ERR_UNSUPPORTED ||
        eai_connector_mqtt_ops.subscribe(&conn, "t", NULL) != EAI_ERR_UNSUPPORTED) {
        FAIL("bare-metal stubs must return EAI_ERR_UNSUPPORTED");
        return;
    }
    PASS();
}
#endif

/* Encode one QoS 0 PUBLISH exactly as MQTT 3.1.1 lays it out. */
static size_t encode_publish(uint8_t *out, const char *topic,
                             const uint8_t *payload, size_t plen)
{
    size_t tlen = strlen(topic), pos = 0;
    uint32_t rem = (uint32_t)(2 + tlen + plen);
    out[pos++] = 0x30;
    do {
        uint8_t b = (uint8_t)(rem % 128);
        rem /= 128;
        if (rem > 0) b |= 0x80;
        out[pos++] = b;
    } while (rem > 0);
    out[pos++] = (uint8_t)(tlen >> 8);
    out[pos++] = (uint8_t)tlen;
    memcpy(out + pos, topic, tlen);
    pos += tlen;
    memcpy(out + pos, payload, plen);
    return pos + plen;
}

/* A publish must put the same bytes on the wire whether its payload fits in
 * the packet buffer (sent with the header in one call) or not (header and
 * payload sent separately). The broker records the raw stream and the test
 * compares it with an independent encoding of both packets. */
static void test_mqtt_write_wire_bytes(void)
{
    TEST(mqtt_write_wire_bytes);
    mock_broker_t *srv = (mock_broker_t *)calloc(1, sizeof(*srv));
    static uint8_t big[1200], expect[4096];
    mqtt_thread_t th;
    int port = 0;
    if (!srv) { FAIL("alloc"); return; }
    for (size_t i = 0; i < sizeof(big); i++) big[i] = (uint8_t)(i * 7 + 3);
    if (start_broker(srv, MOCK_BROKER_CAPTURE, &port, &th) != 0) {
        free(srv); FAIL("start broker"); return;
    }

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);
    eai_kv_t params[3] = {
        { "broker", "127.0.0.1" }, { "port", port_str }, { "timeout_ms", "1000" },
    };
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    int ok = eai_connector_mqtt_ops.connect(&conn, params, 3) == EAI_OK &&
             eai_connector_mqtt_ops.write(&conn, "t/a", "hello", 5) == EAI_OK &&
             eai_connector_mqtt_ops.write(&conn, "t/a", big, sizeof(big)) == EAI_OK;
    eai_connector_mqtt_ops.disconnect(&conn);
    /* The broker thread stops on its own when the client closes. */
#ifdef _WIN32
    WaitForSingleObject(th, INFINITE);
    CloseHandle(th);
#else
    pthread_join(th, NULL);
#endif

    size_t n = encode_publish(expect, "t/a", (const uint8_t *)"hello", 5);
    n += encode_publish(expect + n, "t/a", big, sizeof(big));
    expect[n++] = 0xE0;  /* DISCONNECT */
    expect[n++] = 0x00;

    if (!ok) FAIL("connect or write failed");
    else if (srv->cap_len != n || memcmp(srv->cap, expect, n) != 0)
        FAIL("bytes on the wire differ from the MQTT encoding");
    else PASS();
    free(srv);
}

int main(void)
{
    printf("=== EAI MQTT Connector Tests ===\n\n");

#ifdef EAI_HAS_HOST_SOCKETS
    test_mqtt_connect_validation_errors();
    test_mqtt_connect_sub_write_read_roundtrip();
    test_mqtt_write_wire_bytes();
    test_mqtt_rejects_oversized_topics_and_suback_fail();
    test_mqtt_read_rejects_bad_varint();
    test_mqtt_read_rejects_truncated_publish_underflow();
    test_mqtt_read_rejects_short_publish_hdr();
    test_mqtt_read_rejects_oversized_packet();
    test_mqtt_connect_timeout_on_stalling_broker();
    test_mqtt_failed_reconnect_tears_down_session();
#else
    test_mqtt_baremetal_stubs();
#endif

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
