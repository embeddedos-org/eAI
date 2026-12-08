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
static eai_status_t opcua_connect_stub(eai_fw_connector_t *conn,
                                       const eai_kv_t *params, int param_count)
{
    (void)conn; (void)params; (void)param_count;
    return EAI_ERR_UNSUPPORTED;
}

static eai_status_t opcua_disconnect_stub(eai_fw_connector_t *conn)
{
    (void)conn;
    return EAI_ERR_UNSUPPORTED;
}

static eai_status_t opcua_read_stub(eai_fw_connector_t *conn, const char *node_id,
                                    void *buf, size_t buf_size, size_t *bytes_read)
{
    (void)conn; (void)node_id; (void)buf; (void)buf_size;
    if (bytes_read) *bytes_read = 0;
    return EAI_ERR_UNSUPPORTED;
}

static eai_status_t opcua_write_stub(eai_fw_connector_t *conn, const char *node_id,
                                     const void *data, size_t data_len)
{
    (void)conn; (void)node_id; (void)data; (void)data_len;
    return EAI_ERR_UNSUPPORTED;
}

const eai_connector_ops_t eai_connector_opcua_ops = {
    .name = "opcua",
    .type = EAI_CONN_OPCUA,
    .connect = opcua_connect_stub,
    .disconnect = opcua_disconnect_stub,
    .read = opcua_read_stub,
    .write = opcua_write_stub,
    .subscribe = NULL,
};
#else
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#endif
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

#define LOG_MOD "conn-opcua"

/* OPC-UA Binary Protocol message types */
#define OPCUA_MSG_HEL             0x48454C /* "HEL" */
#define OPCUA_MSG_ACK             0x41434B /* "ACK" */
#define OPCUA_MSG_MSG             0x4D5347 /* "MSG" */
#define OPCUA_ACK_MSG_LEN         28u
#define OPCUA_DEFAULT_TIMEOUT_MS  5000

typedef struct {
    char     endpoint[256];
    char     host[128];
    int      port;
    int      timeout_ms;
    bool     connected;
    sock_t   sock;
    uint32_t request_id;
    uint32_t secure_channel_id;
} opcua_ctx_t;

/* Must initialize sock to SOCK_INVALID (not 0): opcua_connect() closes ctx->sock
 * before parsing params, so zero-initialization on POSIX would close fd 0 (stdin). */
static opcua_ctx_t g_opcua_ctx = { .sock = SOCK_INVALID };

static int opcua_send_raw(opcua_ctx_t *ctx, const uint8_t *data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        int n = send(ctx->sock, (const char *)(data + sent), (int)(len - sent), 0);
        if (n <= 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}

static int opcua_recv_raw(opcua_ctx_t *ctx, uint8_t *buf, size_t len)
{
    size_t recvd = 0;
    while (recvd < len) {
        int n = recv(ctx->sock, (char *)(buf + recvd), (int)(len - recvd), 0);
        if (n <= 0) return -1;
        recvd += (size_t)n;
    }
    return 0;
}

/* Write a uint32 in little-endian format */
static void write_le32(uint8_t *buf, uint32_t val)
{
    buf[0] = (uint8_t)(val);
    buf[1] = (uint8_t)(val >> 8);
    buf[2] = (uint8_t)(val >> 16);
    buf[3] = (uint8_t)(val >> 24);
}

/* Read a uint32 from little-endian format */
static uint32_t read_le32(const uint8_t *buf)
{
    return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
           ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

/* Parse endpoint URL: "opc.tcp://host:port/path" */
static void parse_opcua_endpoint(const char *endpoint, char *host, size_t host_size, int *port)
{
    *port = 4840;
    const char *p = endpoint;

    /* Skip "opc.tcp://" */
    if (strncmp(p, "opc.tcp://", 10) == 0) p += 10;

    const char *colon = strchr(p, ':');
    const char *slash = strchr(p, '/');

    if (colon && (!slash || colon < slash)) {
        size_t hlen = (size_t)(colon - p);
        if (hlen >= host_size) hlen = host_size - 1;
        memcpy(host, p, hlen);
        host[hlen] = '\0';
        *port = atoi(colon + 1);
    } else if (slash) {
        size_t hlen = (size_t)(slash - p);
        if (hlen >= host_size) hlen = host_size - 1;
        memcpy(host, p, hlen);
        host[hlen] = '\0';
    } else {
        strncpy(host, p, host_size - 1);
        host[host_size - 1] = '\0';
    }
}

/* Send OPC-UA HEL (Hello) message and receive ACK */
static int opcua_handshake(opcua_ctx_t *ctx)
{
    uint16_t ep_len = (uint16_t)strlen(ctx->endpoint);

    /* HEL message: "HEL" + "F" + length(4) + version(4) + receive_buf(4) +
     * send_buf(4) + max_msg(4) + max_chunk(4) + endpoint_url_len(4) + url */
    uint32_t msg_len = 8 + 20 + 4 + ep_len;
    uint8_t hel[512];
    int pos = 0;
    hel[pos++] = 'H'; hel[pos++] = 'E'; hel[pos++] = 'L'; hel[pos++] = 'F';
    write_le32(&hel[pos], msg_len); pos += 4;
    write_le32(&hel[pos], 0);       pos += 4; /* Protocol version */
    write_le32(&hel[pos], 65536);   pos += 4; /* Receive buffer size */
    write_le32(&hel[pos], 65536);   pos += 4; /* Send buffer size */
    write_le32(&hel[pos], 0);       pos += 4; /* Max message size (0=no limit) */
    write_le32(&hel[pos], 0);       pos += 4; /* Max chunk count */
    write_le32(&hel[pos], ep_len);  pos += 4; /* Endpoint URL length */
    memcpy(&hel[pos], ctx->endpoint, ep_len); pos += ep_len;

    if (opcua_send_raw(ctx, hel, (size_t)pos) != 0)
        return -1;

    /* Read ACK header (at least 8 bytes) */
    uint8_t ack_hdr[8];
    if (opcua_recv_raw(ctx, ack_hdr, 8) != 0)
        return -1;

    if (ack_hdr[0] != 'A' || ack_hdr[1] != 'C' || ack_hdr[2] != 'K') {
        EAI_LOG_ERROR(LOG_MOD, "expected ACK, got %c%c%c", ack_hdr[0], ack_hdr[1], ack_hdr[2]);
        return -1;
    }

    uint32_t ack_len = read_le32(&ack_hdr[4]);
    if (ack_len != OPCUA_ACK_MSG_LEN) { /* OPC-UA ACK is a fixed 28-byte message */
        EAI_LOG_ERROR(LOG_MOD, "invalid ACK length %u (expected %u)",
                      (unsigned)ack_len, (unsigned)OPCUA_ACK_MSG_LEN);
        return -1;
    }
    uint8_t ack_body[OPCUA_ACK_MSG_LEN - 8];
    if (opcua_recv_raw(ctx, ack_body, sizeof(ack_body)) != 0)
        return -1;

    return 0;
}

static eai_status_t opcua_connect(eai_fw_connector_t *conn,
                                   const eai_kv_t *params, int param_count)
{
    if (!conn) return EAI_ERR_INVALID;

    /* Tear down any active session before validating so EAI_CONN_ERROR
     * always means the connector is disconnected. */
    opcua_ctx_t *ctx = &g_opcua_ctx;
    if (ctx->sock != SOCK_INVALID) {
        sock_close(ctx->sock);
        ctx->sock = SOCK_INVALID;
    }
    ctx->connected = false;

    if (param_count < 0 || (param_count > 0 && !params)) {
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_INVALID;
    }

    char endpoint[sizeof(((opcua_ctx_t *)0)->endpoint)];
    snprintf(endpoint, sizeof(endpoint), "opc.tcp://localhost:4840");
    int timeout_ms = OPCUA_DEFAULT_TIMEOUT_MS;

    for (int i = 0; i < param_count; i++) {
        if (!params[i].key) {
            conn->state = EAI_CONN_ERROR;
            return EAI_ERR_INVALID;
        }
        if (strcmp(params[i].key, "endpoint") == 0) {
            if (!params[i].value || params[i].value[0] == '\0' ||
                strlen(params[i].value) >= sizeof(endpoint)) {
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
            snprintf(endpoint, sizeof(endpoint), "%s", params[i].value);
        } else if (strcmp(params[i].key, "timeout_ms") == 0) {
            if (!params[i].value || params[i].value[0] == '\0') {
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
            char *end = NULL;
            long t = strtol(params[i].value, &end, 10);
            if (!end || *end != '\0' || t <= 0 || t > 3600000L) {
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
            timeout_ms = (int)t;
        }
    }

    char host[sizeof(((opcua_ctx_t *)0)->host)];
    int port = 4840;
    parse_opcua_endpoint(endpoint, host, sizeof(host), &port);
    if (host[0] == '\0' || port <= 0 || port > 65535) {
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_INVALID;
    }

    memset(ctx, 0, sizeof(*ctx));
    ctx->sock = SOCK_INVALID;
    snprintf(ctx->endpoint, sizeof(ctx->endpoint), "%s", endpoint);
    snprintf(ctx->host, sizeof(ctx->host), "%s", host);
    ctx->port = port;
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
        sock_close(ctx->sock);
        ctx->sock = SOCK_INVALID;
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }
#else
    struct timeval tv;
    tv.tv_sec = ctx->timeout_ms / 1000;
    tv.tv_usec = (ctx->timeout_ms % 1000) * 1000;
    if (setsockopt(ctx->sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) != 0 ||
        setsockopt(ctx->sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) != 0) {
        sock_close(ctx->sock);
        ctx->sock = SOCK_INVALID;
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }
#endif

    /* OPC-UA handshake */
    if (opcua_handshake(ctx) != 0) {
        EAI_LOG_ERROR(LOG_MOD, "OPC-UA HEL/ACK handshake failed");
        sock_close(ctx->sock);
        ctx->sock = SOCK_INVALID;
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }

    ctx->connected = true;
    conn->state = EAI_CONN_CONNECTED;
    EAI_LOG_INFO(LOG_MOD, "connected to %s", ctx->endpoint);
    return EAI_OK;
}

static eai_status_t opcua_disconnect(eai_fw_connector_t *conn)
{
    if (!conn) return EAI_ERR_INVALID;
    opcua_ctx_t *ctx = (opcua_ctx_t *)conn->ctx;
    if (ctx) {
        if (ctx->sock != SOCK_INVALID) {
            sock_close(ctx->sock);
            ctx->sock = SOCK_INVALID;
        }
        ctx->connected = false;
    }
    conn->state = EAI_CONN_DISCONNECTED;
    EAI_LOG_INFO(LOG_MOD, "disconnected");
    return EAI_OK;
}

/* Status per §28: Experimental (HEL/ACK transport handshake only).
 * SecureChannel/Session Read and Write services are not yet implemented; refuse
 * rather than fabricating process data or acknowledging unsent writes. */
static eai_status_t opcua_read(eai_fw_connector_t *conn, const char *node_id,
                                void *buf, size_t buf_size, size_t *bytes_read)
{
    (void)buf;
    (void)buf_size;
    if (bytes_read) *bytes_read = 0;
    if (!conn || !node_id || node_id[0] == '\0') return EAI_ERR_INVALID;

    opcua_ctx_t *ctx = (opcua_ctx_t *)conn->ctx;
    if (!ctx || !ctx->connected) return EAI_ERR_CONNECT;

    EAI_LOG_WARN(LOG_MOD, "OPC-UA Read service is not implemented; refusing read for node '%s'",
                 node_id);
    return EAI_ERR_UNSUPPORTED;
}

static eai_status_t opcua_write(eai_fw_connector_t *conn, const char *node_id,
                                 const void *data, size_t data_len)
{
    if (!conn || !node_id || node_id[0] == '\0' || (!data && data_len > 0))
        return EAI_ERR_INVALID;

    opcua_ctx_t *ctx = (opcua_ctx_t *)conn->ctx;
    if (!ctx || !ctx->connected) return EAI_ERR_CONNECT;

    EAI_LOG_WARN(LOG_MOD, "OPC-UA Write service is not implemented; refusing write to node '%s'",
                 node_id);
    return EAI_ERR_UNSUPPORTED;
}

const eai_connector_ops_t eai_connector_opcua_ops = {
    .name       = "opcua",
    .type       = EAI_CONN_OPCUA,
    .connect    = opcua_connect,
    .disconnect = opcua_disconnect,
    .read       = opcua_read,
    .write      = opcua_write,
    .subscribe  = NULL,
};
#endif
