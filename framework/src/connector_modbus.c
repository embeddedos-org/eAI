// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_fw/connector.h"
#include "eai/log.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>


#ifndef EAI_HAS_HOST_SOCKETS
/* Bare-metal target: no host socket APIs (BSD sockets / Winsock).
 * The connector still registers, but every op reports UNSUPPORTED
 * so the framework links and runs without network support. */
static eai_status_t modbus_unsupported(eai_fw_connector_t *conn,
                                const eai_kv_t *params, int param_count)
{
    (void)conn;
    (void)params;
    (void)param_count;
    return EAI_ERR_UNSUPPORTED;
}

const eai_connector_ops_t eai_connector_modbus_ops = {
    .name = "modbus",
    .type = EAI_CONN_MODBUS,
    .connect = modbus_unsupported,
    .disconnect = modbus_unsupported,
    .read = modbus_unsupported,
    .write = modbus_unsupported,
    .subscribe = NULL,
};
#else
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
typedef SOCKET sock_t;
#define SOCK_INVALID INVALID_SOCKET
#define sock_close closesocket
#else
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
typedef int sock_t;
#define SOCK_INVALID (-1)
#define sock_close close
#endif

#define LOG_MOD "conn-modbus"

/* Modbus TCP function codes */
#define MODBUS_FC_READ_HOLDING  0x03
#define MODBUS_FC_READ_INPUT    0x04
#define MODBUS_FC_WRITE_SINGLE  0x06
#define MODBUS_FC_WRITE_MULTI   0x10

/* Modbus TCP MBAP header size (includes Unit ID) */
#define MBAP_HEADER_SIZE 7
#define MODBUS_DEFAULT_TIMEOUT_MS 5000

typedef struct {
    char host[256];
    int  port;
    int  slave_id;
    int  timeout_ms;
    bool connected;
    sock_t sock;
    uint16_t transaction_id;
} modbus_ctx_t;

static modbus_ctx_t g_modbus_ctx = { .sock = SOCK_INVALID };

static int modbus_send_raw(modbus_ctx_t *ctx, const uint8_t *data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        int n = send(ctx->sock, (const char *)(data + sent), (int)(len - sent), 0);
        if (n <= 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}

static int modbus_recv_raw(modbus_ctx_t *ctx, uint8_t *buf, size_t len)
{
    size_t recvd = 0;
    while (recvd < len) {
        int n = recv(ctx->sock, (char *)(buf + recvd), (int)(len - recvd), 0);
        if (n <= 0) return -1;
        recvd += (size_t)n;
    }
    return 0;
}

static void modbus_drop_connection(eai_fw_connector_t *conn, modbus_ctx_t *ctx)
{
    if (ctx->sock != SOCK_INVALID) {
        sock_close(ctx->sock);
        ctx->sock = SOCK_INVALID;
    }
    ctx->connected = false;
    conn->state = EAI_CONN_DISCONNECTED;
}

/* Strict decimal parse of [lo, hi]; atoi() would turn "abc" into 0 and
 * "99999" into an out-of-range port without complaint. */
static int modbus_parse_int(const char *s, long lo, long hi, int *out)
{
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (s[0] == '\0' || !end || *end != '\0' || v < lo || v > hi) return -1;
    *out = (int)v;
    return 0;
}

static eai_status_t modbus_connect(eai_fw_connector_t *conn,
                                    const eai_kv_t *params, int param_count)
{
    if (!conn) return EAI_ERR_INVALID;
    modbus_ctx_t *ctx = &g_modbus_ctx;
    /* Close any previous connection first: the memset below would
     * otherwise drop the socket handle and leak it on every reconnect. */
    if (ctx->sock != SOCK_INVALID) {
        sock_close(ctx->sock);
        ctx->sock = SOCK_INVALID;
    }
    ctx->connected = false;
    if (param_count < 0 || (param_count > 0 && !params)) {
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_INVALID;
    }

    char host[sizeof(((modbus_ctx_t *)0)->host)];
    snprintf(host, sizeof(host), "localhost");
    int port = 502;
    int slave_id = 1;
    int timeout_ms = MODBUS_DEFAULT_TIMEOUT_MS;

    for (int i = 0; i < param_count; i++) {
        if (!params[i].key || !params[i].value) {
            conn->state = EAI_CONN_ERROR;
            return EAI_ERR_INVALID;
        }
        if (strcmp(params[i].key, "host") == 0) {
            size_t len = strlen(params[i].value);
            if (len == 0 || len >= sizeof(host)) {
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
            memcpy(host, params[i].value, len + 1);
        }
        if (strcmp(params[i].key, "port") == 0 &&
            modbus_parse_int(params[i].value, 1, 65535, &port) != 0) {
            conn->state = EAI_CONN_ERROR;
            return EAI_ERR_INVALID;
        }
        /* The unit identifier is one byte on the wire. */
        if (strcmp(params[i].key, "slave_id") == 0 &&
            modbus_parse_int(params[i].value, 0, 255, &slave_id) != 0) {
            conn->state = EAI_CONN_ERROR;
            return EAI_ERR_INVALID;
        }
        /* Positive timeout_ms overrides default 5000 ms for socket send/recv I/O; TCP connect uses OS default */
        if (strcmp(params[i].key, "timeout_ms") == 0) {
            int t = atoi(params[i].value);
            if (t > 0) timeout_ms = t;
        }
    }

    memset(ctx, 0, sizeof(*ctx));
    ctx->sock = SOCK_INVALID;
    memcpy(ctx->host, host, sizeof(ctx->host));
    ctx->port = port;
    ctx->slave_id = slave_id;
    ctx->timeout_ms = timeout_ms;
    conn->ctx = ctx;

#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

    struct addrinfo hints, *res;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", ctx->port);

    if (getaddrinfo(ctx->host, port_str, &hints, &res) != 0) {
        EAI_LOG_ERROR(LOG_MOD, "DNS resolve failed for %s", ctx->host);
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }

    ctx->sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (ctx->sock == SOCK_INVALID) {
        freeaddrinfo(res);
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }

    if (connect(ctx->sock, res->ai_addr, (int)res->ai_addrlen) != 0) {
        EAI_LOG_ERROR(LOG_MOD, "TCP connect failed to %s:%d", ctx->host, ctx->port);
        sock_close(ctx->sock);
        ctx->sock = SOCK_INVALID;
        freeaddrinfo(res);
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }
    freeaddrinfo(res);

#ifdef _WIN32
    DWORD tv_ms = (DWORD)ctx->timeout_ms;
    if (setsockopt(ctx->sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv_ms, sizeof(tv_ms)) != 0 ||
        setsockopt(ctx->sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv_ms, sizeof(tv_ms)) != 0) {
        modbus_drop_connection(conn, ctx);
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }
#else
    struct timeval tv;
    tv.tv_sec = ctx->timeout_ms / 1000;
    tv.tv_usec = (ctx->timeout_ms % 1000) * 1000;
    if (setsockopt(ctx->sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) != 0 ||
        setsockopt(ctx->sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) != 0) {
        modbus_drop_connection(conn, ctx);
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }
#endif

    ctx->connected = true;
    conn->state = EAI_CONN_CONNECTED;
    EAI_LOG_INFO(LOG_MOD, "connected to %s:%d slave=%d", ctx->host, ctx->port, ctx->slave_id);
    return EAI_OK;
}

static eai_status_t modbus_disconnect(eai_fw_connector_t *conn)
{
    modbus_ctx_t *ctx = (modbus_ctx_t *)conn->ctx;
    if (ctx && ctx->connected)
        modbus_drop_connection(conn, ctx);
    else
        conn->state = EAI_CONN_DISCONNECTED;
    EAI_LOG_INFO(LOG_MOD, "disconnected");
    return EAI_OK;
}

static eai_status_t modbus_recv_pdu(eai_fw_connector_t *conn, modbus_ctx_t *ctx,
                                    uint8_t expected_fc,
                                    uint8_t pdu[256], size_t *out_pdu_len)
{
    uint8_t resp_hdr[MBAP_HEADER_SIZE];
    if (modbus_recv_raw(ctx, resp_hdr, MBAP_HEADER_SIZE) != 0) {
        modbus_drop_connection(conn, ctx);
        return EAI_ERR_CONNECT;
    }

    uint16_t resp_tid = ((uint16_t)resp_hdr[0] << 8) | resp_hdr[1];
    uint16_t resp_pid = ((uint16_t)resp_hdr[2] << 8) | resp_hdr[3];
    uint16_t resp_len = ((uint16_t)resp_hdr[4] << 8) | resp_hdr[5];
    uint8_t  resp_uid = resp_hdr[6];

    /* MBAP Length counts Unit ID (already read in resp_hdr[6]) + PDU (1..253 bytes) */
    if (resp_len < 2 || resp_len > 254) {
        modbus_drop_connection(conn, ctx);
        return EAI_ERR_PROTOCOL;
    }

    if (resp_tid != ctx->transaction_id || resp_pid != 0 ||
        resp_uid != (uint8_t)ctx->slave_id) {
        EAI_LOG_ERROR(LOG_MOD, "MBAP mismatch: tid=0x%04x pid=0x%04x uid=%u",
                      resp_tid, resp_pid, resp_uid);
        modbus_drop_connection(conn, ctx);
        return EAI_ERR_PROTOCOL;
    }

    size_t pdu_len = (size_t)(resp_len - 1);
    if (modbus_recv_raw(ctx, pdu, pdu_len) != 0) {
        modbus_drop_connection(conn, ctx);
        return EAI_ERR_CONNECT;
    }

    if (pdu[0] & 0x80) {
        if ((pdu[0] & 0x7F) != expected_fc || pdu_len != 2)
            return EAI_ERR_PROTOCOL;
        EAI_LOG_ERROR(LOG_MOD, "Modbus error: fc=0x%02x exception=%u",
                      (unsigned)pdu[0], (unsigned)pdu[1]);
        return EAI_ERR_INVALID;
    }

    *out_pdu_len = pdu_len;
    return EAI_OK;
}

static eai_status_t modbus_read(eai_fw_connector_t *conn, const char *register_addr,
                                 void *buf, size_t buf_size, size_t *bytes_read)
{
    modbus_ctx_t *ctx = (modbus_ctx_t *)conn->ctx;
    if (!ctx || !ctx->connected) return EAI_ERR_CONNECT;
    if (!register_addr || !buf || buf_size == 0) return EAI_ERR_INVALID;

    uint16_t reg_addr = (uint16_t)strtoul(register_addr, NULL, 0);
    uint16_t reg_count = 1;

    ctx->transaction_id++;

    /* Build Modbus TCP request: MBAP header + PDU */
    uint8_t request[12];
    /* MBAP Header */
    request[0] = (uint8_t)(ctx->transaction_id >> 8);  /* Transaction ID */
    request[1] = (uint8_t)(ctx->transaction_id);
    request[2] = 0x00; request[3] = 0x00;               /* Protocol ID (Modbus) */
    request[4] = 0x00; request[5] = 0x06;               /* Length (6 bytes follow) */
    request[6] = (uint8_t)ctx->slave_id;                 /* Unit ID */
    /* PDU */
    request[7] = MODBUS_FC_READ_HOLDING;                 /* Function Code */
    request[8] = (uint8_t)(reg_addr >> 8);
    request[9] = (uint8_t)(reg_addr);
    request[10] = (uint8_t)(reg_count >> 8);
    request[11] = (uint8_t)(reg_count);

    if (modbus_send_raw(ctx, request, 12) != 0) {
        modbus_drop_connection(conn, ctx);
        return EAI_ERR_CONNECT;
    }

    uint8_t pdu[256];
    size_t pdu_len = 0;
    eai_status_t st = modbus_recv_pdu(conn, ctx, MODBUS_FC_READ_HOLDING, pdu, &pdu_len);
    if (st != EAI_OK)
        return st;

    /* Validate Read Holding Registers response: FC (1) + byte_count (1) + data */
    if (pdu[0] != MODBUS_FC_READ_HOLDING || pdu_len < 4)
        return EAI_ERR_PROTOCOL;

    uint8_t byte_count = pdu[1];
    if (byte_count != (uint8_t)(reg_count * 2) || (size_t)byte_count + 2 != pdu_len)
        return EAI_ERR_PROTOCOL;

    uint16_t reg_val = ((uint16_t)pdu[2] << 8) | pdu[3];
    int written = snprintf((char *)buf, buf_size, "%u", reg_val);
    if (written < 0 || (size_t)written >= buf_size)
        return EAI_ERR_INVALID;

    if (bytes_read) *bytes_read = (size_t)written;
    EAI_LOG_DEBUG(LOG_MOD, "read register=%s value=%u (%u bytes)",
                  register_addr, reg_val, byte_count);

    return EAI_OK;
}

static eai_status_t modbus_write(eai_fw_connector_t *conn, const char *register_addr,
                                  const void *data, size_t data_len)
{
    modbus_ctx_t *ctx = (modbus_ctx_t *)conn->ctx;
    if (!ctx || !ctx->connected) return EAI_ERR_CONNECT;
    if (!register_addr || !data || data_len == 0) return EAI_ERR_INVALID;

    uint16_t reg_addr = (uint16_t)strtoul(register_addr, NULL, 0);
    uint16_t value = 0;

    /* Parse value from data (as string or raw uint16) */
    if (data_len == 2) {
        value = ((uint16_t)((const uint8_t *)data)[0] << 8) |
                ((const uint8_t *)data)[1];
    } else {
        const uint8_t *nul = (const uint8_t *)memchr(data, '\0', data_len);
        size_t str_len = nul ? (size_t)(nul - (const uint8_t *)data) : data_len;
        char tmp[32];
        if (str_len == 0 || str_len >= sizeof(tmp))
            return EAI_ERR_INVALID;
        memcpy(tmp, data, str_len);
        tmp[str_len] = '\0';
        value = (uint16_t)strtoul(tmp, NULL, 0);
    }

    ctx->transaction_id++;

    /* Build Write Single Register request */
    uint8_t request[12];
    request[0] = (uint8_t)(ctx->transaction_id >> 8);
    request[1] = (uint8_t)(ctx->transaction_id);
    request[2] = 0x00; request[3] = 0x00;
    request[4] = 0x00; request[5] = 0x06;
    request[6] = (uint8_t)ctx->slave_id;
    request[7] = MODBUS_FC_WRITE_SINGLE;
    request[8] = (uint8_t)(reg_addr >> 8);
    request[9] = (uint8_t)(reg_addr);
    request[10] = (uint8_t)(value >> 8);
    request[11] = (uint8_t)(value);

    if (modbus_send_raw(ctx, request, 12) != 0) {
        modbus_drop_connection(conn, ctx);
        return EAI_ERR_CONNECT;
    }

    uint8_t pdu[256];
    size_t pdu_len = 0;
    eai_status_t st = modbus_recv_pdu(conn, ctx, MODBUS_FC_WRITE_SINGLE, pdu, &pdu_len);
    if (st != EAI_OK)
        return st;

    /* Write Single Register echoes FC (1) + reg_addr (2) + value (2) */
    if (pdu[0] != MODBUS_FC_WRITE_SINGLE || pdu_len != 5)
        return EAI_ERR_PROTOCOL;

    uint16_t echo_addr = ((uint16_t)pdu[1] << 8) | pdu[2];
    uint16_t echo_val  = ((uint16_t)pdu[3] << 8) | pdu[4];
    if (echo_addr != reg_addr || echo_val != value)
        return EAI_ERR_PROTOCOL;

    EAI_LOG_INFO(LOG_MOD, "write register=%s value=%u", register_addr, value);
    return EAI_OK;
}

const eai_connector_ops_t eai_connector_modbus_ops = {
    .name       = "modbus",
    .type       = EAI_CONN_MODBUS,
    .connect    = modbus_connect,
    .disconnect = modbus_disconnect,
    .read       = modbus_read,
    .write      = modbus_write,
    .subscribe  = NULL,
};
#endif
