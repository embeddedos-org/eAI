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
static eai_status_t mqtt_connect_stub(eai_fw_connector_t *conn,
                                      const eai_kv_t *params, int param_count)
{
    (void)conn; (void)params; (void)param_count;
    return EAI_ERR_UNSUPPORTED;
}

static eai_status_t mqtt_disconnect_stub(eai_fw_connector_t *conn)
{
    (void)conn;
    return EAI_ERR_UNSUPPORTED;
}

static eai_status_t mqtt_read_stub(eai_fw_connector_t *conn, const char *topic,
                                   void *buf, size_t buf_size, size_t *bytes_read)
{
    (void)conn; (void)topic; (void)buf; (void)buf_size;
    if (bytes_read) *bytes_read = 0;
    return EAI_ERR_UNSUPPORTED;
}

static eai_status_t mqtt_write_stub(eai_fw_connector_t *conn, const char *topic,
                                    const void *data, size_t data_len)
{
    (void)conn; (void)topic; (void)data; (void)data_len;
    return EAI_ERR_UNSUPPORTED;
}

static eai_status_t mqtt_subscribe_stub(eai_fw_connector_t *conn, const char *topic,
                                        void (*callback)(const char *, const void *, size_t))
{
    (void)conn; (void)topic; (void)callback;
    return EAI_ERR_UNSUPPORTED;
}

const eai_connector_ops_t eai_connector_mqtt_ops = {
    .name = "mqtt",
    .type = EAI_CONN_MQTT,
    .connect = mqtt_connect_stub,
    .disconnect = mqtt_disconnect_stub,
    .read = mqtt_read_stub,
    .write = mqtt_write_stub,
    .subscribe = mqtt_subscribe_stub,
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
#include <fcntl.h>
#include <errno.h>
typedef int sock_t;
#define SOCK_INVALID (-1)
#define sock_close close
#endif

#define LOG_MOD "conn-mqtt"

/* MQTT v3.1.1 packet types */
#define MQTT_CONNECT              0x10
#define MQTT_CONNACK              0x20
#define MQTT_PUBLISH              0x30
#define MQTT_SUBSCRIBE            0x82
#define MQTT_SUBACK               0x90
#define MQTT_PINGREQ              0xC0
#define MQTT_DISCONNECT           0xE0
#define MQTT_DEFAULT_TIMEOUT_MS   5000
#define MQTT_MAX_REMAINING_LEN    268435455u
#define MQTT_MAX_PACKET_BUF       1024u

typedef struct {
    char broker[256];
    int  port;
    int  timeout_ms;
    char client_id[64];
    char username[64];
    char password[64];
    bool connected;
    sock_t sock;
    uint16_t packet_id;
} mqtt_ctx_t;

/* SOCK_INVALID (!= 0 on POSIX) prevents mqtt_connect() entry teardown from closing fd 0 (stdin). */
static mqtt_ctx_t g_mqtt_ctx = { .sock = SOCK_INVALID };

static void mqtt_drop_connection(eai_fw_connector_t *conn, mqtt_ctx_t *ctx)
{
    if (ctx && ctx->sock != SOCK_INVALID) {
        sock_close(ctx->sock);
        ctx->sock = SOCK_INVALID;
    }
    if (ctx) ctx->connected = false;
    if (conn) conn->state = EAI_CONN_DISCONNECTED;
}

static int mqtt_copy_param_str(const char *src, char *dst, size_t dst_size)
{
    if (!src || src[0] == '\0') return -1;
    size_t len = strlen(src);
    if (len >= dst_size) return -1;
    memcpy(dst, src, len + 1);
    return 0;
}

/* Encode MQTT remaining length (variable-length encoding) */
static int mqtt_encode_remaining_length(uint8_t *buf, uint32_t length)
{
    int i = 0;
    do {
        uint8_t byte = length % 128;
        length /= 128;
        if (length > 0) byte |= 0x80;
        buf[i++] = byte;
    } while (length > 0);
    return i;
}

/* Send raw bytes over socket */
static int mqtt_send_raw(mqtt_ctx_t *ctx, const uint8_t *data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        int n = send(ctx->sock, (const char *)(data + sent), (int)(len - sent), 0);
        if (n <= 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}

/* Receive raw bytes from socket */
static int mqtt_recv_raw(mqtt_ctx_t *ctx, uint8_t *buf, size_t len)
{
    size_t recvd = 0;
    while (recvd < len) {
        int n = recv(ctx->sock, (char *)(buf + recvd), (int)(len - recvd), 0);
        if (n <= 0) return -1;
        recvd += (size_t)n;
    }
    return 0;
}

/* Build and send MQTT CONNECT packet */
static int mqtt_send_connect(mqtt_ctx_t *ctx)
{
    uint8_t pkt[512];
    int pos = 0;

    /* Variable header: protocol name + level + flags + keepalive */
    uint8_t var_hdr[10] = {
        0x00, 0x04, 'M', 'Q', 'T', 'T',  /* Protocol Name */
        0x04,                               /* Protocol Level (3.1.1) */
        0x02,                               /* Connect Flags: Clean Session */
        0x00, 0x3C                          /* Keep Alive: 60 seconds */
    };

    /* Check if we have credentials */
    bool has_user = strlen(ctx->username) > 0;
    bool has_pass = strlen(ctx->password) > 0;
    if (has_user) var_hdr[7] |= 0x80; /* Username flag */
    if (has_pass) var_hdr[7] |= 0x40; /* Password flag */

    /* Calculate payload length */
    uint16_t cid_len = (uint16_t)strlen(ctx->client_id);
    uint32_t payload_len = 2 + cid_len;
    if (has_user) payload_len += 2 + (uint32_t)strlen(ctx->username);
    if (has_pass) payload_len += 2 + (uint32_t)strlen(ctx->password);

    uint32_t remaining = 10 + payload_len;

    /* Fixed header */
    pkt[pos++] = MQTT_CONNECT;
    pos += mqtt_encode_remaining_length(&pkt[pos], remaining);

    /* Variable header */
    memcpy(&pkt[pos], var_hdr, 10);
    pos += 10;

    /* Payload: Client ID */
    pkt[pos++] = (uint8_t)(cid_len >> 8);
    pkt[pos++] = (uint8_t)(cid_len);
    memcpy(&pkt[pos], ctx->client_id, cid_len);
    pos += cid_len;

    /* Payload: Username */
    if (has_user) {
        uint16_t ulen = (uint16_t)strlen(ctx->username);
        pkt[pos++] = (uint8_t)(ulen >> 8);
        pkt[pos++] = (uint8_t)(ulen);
        memcpy(&pkt[pos], ctx->username, ulen);
        pos += ulen;
    }

    /* Payload: Password */
    if (has_pass) {
        uint16_t plen = (uint16_t)strlen(ctx->password);
        pkt[pos++] = (uint8_t)(plen >> 8);
        pkt[pos++] = (uint8_t)(plen);
        memcpy(&pkt[pos], ctx->password, plen);
        pos += plen;
    }

    if (mqtt_send_raw(ctx, pkt, (size_t)pos) != 0)
        return -1;

    /* Read CONNACK */
    uint8_t connack[4];
    if (mqtt_recv_raw(ctx, connack, 4) != 0)
        return -1;

    if (connack[0] != MQTT_CONNACK || connack[1] != 0x02 || connack[3] != 0x00) {
        EAI_LOG_ERROR(LOG_MOD, "CONNACK failed: type=0x%02x len=%u rc=%u",
                      connack[0], connack[1], connack[3]);
        return -1;
    }

    return 0;
}

static eai_status_t mqtt_connect(eai_fw_connector_t *conn,
                                  const eai_kv_t *params, int param_count)
{
    if (!conn) return EAI_ERR_INVALID;
    mqtt_ctx_t *ctx = &g_mqtt_ctx;
    if (ctx->sock != SOCK_INVALID) {
        sock_close(ctx->sock);
        ctx->sock = SOCK_INVALID;
    }
    ctx->connected = false;
    if (param_count < 0 || (param_count > 0 && !params)) {
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_INVALID;
    }

    char broker[sizeof(((mqtt_ctx_t *)0)->broker)];
    char client_id[sizeof(((mqtt_ctx_t *)0)->client_id)];
    char username[sizeof(((mqtt_ctx_t *)0)->username)];
    char password[sizeof(((mqtt_ctx_t *)0)->password)];
    snprintf(broker, sizeof(broker), "localhost");
    snprintf(client_id, sizeof(client_id), "eai-client");
    username[0] = '\0';
    password[0] = '\0';
    int port = 1883;
    int timeout_ms = MQTT_DEFAULT_TIMEOUT_MS;

    for (int i = 0; i < param_count; i++) {
        if (!params[i].key || !params[i].value) {
            conn->state = EAI_CONN_ERROR;
            return EAI_ERR_INVALID;
        }
        if (strcmp(params[i].key, "broker") == 0) {
            if (mqtt_copy_param_str(params[i].value, broker, sizeof(broker)) != 0) {
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
        } else if (strcmp(params[i].key, "port") == 0) {
            char *end = NULL;
            long p = strtol(params[i].value, &end, 10);
            if (params[i].value[0] == '\0' || !end || *end != '\0' || p <= 0 || p > 65535) {
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
            port = (int)p;
        } else if (strcmp(params[i].key, "client_id") == 0) {
            if (mqtt_copy_param_str(params[i].value, client_id, sizeof(client_id)) != 0) {
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
        } else if (strcmp(params[i].key, "username") == 0) {
            if (mqtt_copy_param_str(params[i].value, username, sizeof(username)) != 0) {
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
        } else if (strcmp(params[i].key, "password") == 0) {
            if (mqtt_copy_param_str(params[i].value, password, sizeof(password)) != 0) {
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
        } else if (strcmp(params[i].key, "timeout_ms") == 0) {
            char *end = NULL;
            long t = strtol(params[i].value, &end, 10);
            if (params[i].value[0] == '\0' || !end || *end != '\0' || t <= 0 || t > 3600000L) {
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
            timeout_ms = (int)t;
        }
    }

    memset(ctx, 0, sizeof(*ctx));
    ctx->sock = SOCK_INVALID;
    memcpy(ctx->broker, broker, sizeof(ctx->broker));
    memcpy(ctx->client_id, client_id, sizeof(ctx->client_id));
    memcpy(ctx->username, username, sizeof(ctx->username));
    memcpy(ctx->password, password, sizeof(ctx->password));
    ctx->port = port;
    ctx->timeout_ms = timeout_ms;
    conn->ctx = ctx;

#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

    /* Resolve and connect */
    struct addrinfo hints, *res;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", ctx->port);

    if (getaddrinfo(ctx->broker, port_str, &hints, &res) != 0) {
        EAI_LOG_ERROR(LOG_MOD, "DNS resolve failed for %s", ctx->broker);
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
        EAI_LOG_ERROR(LOG_MOD, "TCP connect failed to %s:%d", ctx->broker, ctx->port);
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

    /* Send MQTT CONNECT */
    if (mqtt_send_connect(ctx) != 0) {
        EAI_LOG_ERROR(LOG_MOD, "MQTT CONNECT handshake failed");
        sock_close(ctx->sock);
        ctx->sock = SOCK_INVALID;
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }

    ctx->connected = true;
    conn->state = EAI_CONN_CONNECTED;
    EAI_LOG_INFO(LOG_MOD, "connected to %s:%d as %s", ctx->broker, ctx->port, ctx->client_id);
    return EAI_OK;
}

static eai_status_t mqtt_disconnect(eai_fw_connector_t *conn)
{
    if (!conn) return EAI_ERR_INVALID;
    mqtt_ctx_t *ctx = (mqtt_ctx_t *)conn->ctx;
    if (ctx && ctx->connected) {
        /* Send DISCONNECT packet */
        uint8_t disc[2] = { MQTT_DISCONNECT, 0x00 };
        mqtt_send_raw(ctx, disc, 2);
    }
    mqtt_drop_connection(conn, ctx);
    EAI_LOG_INFO(LOG_MOD, "disconnected");
    return EAI_OK;
}

static eai_status_t mqtt_write(eai_fw_connector_t *conn, const char *topic,
                                const void *data, size_t data_len)
{
    if (!conn || !topic || topic[0] == '\0' || (!data && data_len > 0))
        return EAI_ERR_INVALID;

    mqtt_ctx_t *ctx = (mqtt_ctx_t *)conn->ctx;
    if (!ctx || !ctx->connected) return EAI_ERR_CONNECT;

    size_t tlen_sz = strlen(topic);
    uint8_t pkt[MQTT_MAX_PACKET_BUF];
    /* Reserve 5 bytes for fixed header + max 4-byte remaining-length varint, and 2 bytes for topic length. */
    if (tlen_sz > sizeof(pkt) - 7u || tlen_sz > UINT16_MAX) {
        EAI_LOG_ERROR(LOG_MOD, "topic too long (%zu bytes)", tlen_sz);
        return EAI_ERR_INVALID;
    }
    if (data_len > MQTT_MAX_REMAINING_LEN - (2u + tlen_sz)) {
        EAI_LOG_ERROR(LOG_MOD, "payload too long (%zu bytes)", data_len);
        return EAI_ERR_INVALID;
    }

    uint16_t topic_len = (uint16_t)tlen_sz;
    uint32_t remaining = 2u + (uint32_t)topic_len + (uint32_t)data_len;

    int pos = 0;
    pkt[pos++] = MQTT_PUBLISH; /* QoS 0, no retain */
    pos += mqtt_encode_remaining_length(&pkt[pos], remaining);
    pkt[pos++] = (uint8_t)(topic_len >> 8);
    pkt[pos++] = (uint8_t)(topic_len);
    memcpy(&pkt[pos], topic, topic_len);
    pos += topic_len;

    /* Send header + payload. When the payload fits behind the header in pkt,
     * send the whole packet in one call: sending the header alone first
     * leaves a small segment in flight, and with Nagle (TCP_NODELAY is not
     * set) the payload then waits for the broker's delayed ACK, ~40 ms on
     * Linux and up to 200 ms on Windows. The bytes on the wire are the same;
     * a payload that does not fit keeps the two-call path. */
    size_t tail_len = data_len;
    if (tail_len > 0 && tail_len <= sizeof(pkt) - (size_t)pos) {
        memcpy(&pkt[pos], data, tail_len);
        pos += (int)tail_len;
        tail_len = 0;
    }
    if (mqtt_send_raw(ctx, pkt, (size_t)pos) != 0 ||
        (tail_len > 0 && mqtt_send_raw(ctx, (const uint8_t *)data, tail_len) != 0)) {
        mqtt_drop_connection(conn, ctx);
        return EAI_ERR_CONNECT;
    }

    EAI_LOG_INFO(LOG_MOD, "published topic='%s' payload_len=%zu", topic, data_len);
    return EAI_OK;
}

static eai_status_t mqtt_read(eai_fw_connector_t *conn, const char *topic,
                               void *buf, size_t buf_size, size_t *bytes_read)
{
    (void)topic;
    if (bytes_read) *bytes_read = 0;
    if (!conn || !buf || buf_size == 0) return EAI_ERR_INVALID;

    mqtt_ctx_t *ctx = (mqtt_ctx_t *)conn->ctx;
    if (!ctx || !ctx->connected) return EAI_ERR_CONNECT;

    /* Read one MQTT packet from the socket */
    uint8_t hdr[1];
    if (mqtt_recv_raw(ctx, hdr, 1) != 0) {
        mqtt_drop_connection(conn, ctx);
        return EAI_ERR_CONNECT;
    }

    /* Decode remaining length (at most 4 bytes per MQTT v3.1.1 §2.2.3) */
    uint32_t remaining = 0;
    uint32_t multiplier = 1;
    uint8_t byte = 0;
    int varint_bytes = 0;
    do {
        if (varint_bytes >= 4) {
            EAI_LOG_ERROR(LOG_MOD, "malformed MQTT remaining length (>4 bytes)");
            mqtt_drop_connection(conn, ctx);
            return EAI_ERR_PROTOCOL;
        }
        if (mqtt_recv_raw(ctx, &byte, 1) != 0) {
            mqtt_drop_connection(conn, ctx);
            return EAI_ERR_CONNECT;
        }
        remaining += (uint32_t)(byte & 0x7Fu) * multiplier;
        multiplier *= 128u;
        varint_bytes++;
    } while (byte & 0x80u);

    uint8_t payload[MQTT_MAX_PACKET_BUF];
    if (remaining > sizeof(payload)) {
        EAI_LOG_ERROR(LOG_MOD, "MQTT packet too large (%u > %zu)",
                      (unsigned)remaining, sizeof(payload));
        mqtt_drop_connection(conn, ctx);
        return EAI_ERR_PROTOCOL;
    }
    if (remaining > 0 && mqtt_recv_raw(ctx, payload, remaining) != 0) {
        mqtt_drop_connection(conn, ctx);
        return EAI_ERR_CONNECT;
    }

    if ((hdr[0] & 0xF0u) == MQTT_PUBLISH) {
        if (remaining < 2u) {
            mqtt_drop_connection(conn, ctx);
            return EAI_ERR_PROTOCOL;
        }
        uint8_t qos = (uint8_t)((hdr[0] >> 1) & 0x03u);
        if (qos == 3u) {
            mqtt_drop_connection(conn, ctx);
            return EAI_ERR_PROTOCOL;
        }
        /* Parse PUBLISH: topic length + topic + optional 2-byte Packet Identifier + payload */
        uint16_t tlen = ((uint16_t)payload[0] << 8) | payload[1];
        uint32_t data_start = 2u + (uint32_t)tlen + (qos > 0u ? 2u : 0u);
        if (data_start > remaining) {
            EAI_LOG_ERROR(LOG_MOD, "truncated MQTT PUBLISH (data_start=%u > remaining=%u)",
                          (unsigned)data_start, (unsigned)remaining);
            mqtt_drop_connection(conn, ctx);
            return EAI_ERR_PROTOCOL;
        }
        uint32_t data_len = remaining - data_start;

        size_t copy = (size_t)data_len < (buf_size - 1u) ? (size_t)data_len : (buf_size - 1u);
        if (copy > 0) memcpy(buf, &payload[data_start], copy);
        ((char *)buf)[copy] = '\0';
        if (bytes_read) *bytes_read = copy;

        EAI_LOG_DEBUG(LOG_MOD, "received from topic bytes=%zu", copy);
    }

    return EAI_OK;
}

static eai_status_t mqtt_subscribe(eai_fw_connector_t *conn, const char *topic,
                                    void (*callback)(const char *, const void *, size_t))
{
    /* Reserved parameter: no delivery thread/dispatch; poll mqtt_read() instead. */
    (void)callback;
    if (!conn || !topic || topic[0] == '\0') return EAI_ERR_INVALID;

    mqtt_ctx_t *ctx = (mqtt_ctx_t *)conn->ctx;
    if (!ctx || !ctx->connected) return EAI_ERR_CONNECT;

    size_t tlen_sz = strlen(topic);
    uint8_t pkt[256];
    /* Reserve 5 header/varint bytes + 2 packet_id + 2 topic_len + 1 QoS = 10 bytes */
    if (tlen_sz > sizeof(pkt) - 10u) {
        EAI_LOG_ERROR(LOG_MOD, "subscribe topic too long (%zu bytes)", tlen_sz);
        return EAI_ERR_INVALID;
    }

    uint16_t topic_len = (uint16_t)tlen_sz;
    ctx->packet_id++;

    /* Build SUBSCRIBE packet */
    uint32_t remaining = 2u + 2u + (uint32_t)topic_len + 1u; /* packet_id + topic_len + topic + QoS */
    int pos = 0;
    pkt[pos++] = MQTT_SUBSCRIBE;
    pos += mqtt_encode_remaining_length(&pkt[pos], remaining);
    pkt[pos++] = (uint8_t)(ctx->packet_id >> 8);
    pkt[pos++] = (uint8_t)(ctx->packet_id);
    pkt[pos++] = (uint8_t)(topic_len >> 8);
    pkt[pos++] = (uint8_t)(topic_len);
    memcpy(&pkt[pos], topic, topic_len);
    pos += topic_len;
    pkt[pos++] = 0x00; /* QoS 0 */

    if (mqtt_send_raw(ctx, pkt, (size_t)pos) != 0) {
        mqtt_drop_connection(conn, ctx);
        return EAI_ERR_CONNECT;
    }

    /* Wait for SUBACK */
    uint8_t suback[5];
    if (mqtt_recv_raw(ctx, suback, 5) != 0) {
        mqtt_drop_connection(conn, ctx);
        return EAI_ERR_CONNECT;
    }
    uint16_t ack_pid = ((uint16_t)suback[2] << 8) | suback[3];
    if (suback[0] != MQTT_SUBACK || suback[1] != 0x03 ||
        ack_pid != ctx->packet_id || suback[4] > 0x02) {
        EAI_LOG_ERROR(LOG_MOD, "SUBACK rejected: type=0x%02x pid=%u rc=0x%02x",
                      suback[0], (unsigned)ack_pid, suback[4]);
        mqtt_drop_connection(conn, ctx);
        return EAI_ERR_PROTOCOL;
    }

    EAI_LOG_INFO(LOG_MOD, "subscribed to topic='%s'", topic);
    return EAI_OK;
}

const eai_connector_ops_t eai_connector_mqtt_ops = {
    .name       = "mqtt",
    .type       = EAI_CONN_MQTT,
    .connect    = mqtt_connect,
    .disconnect = mqtt_disconnect,
    .read       = mqtt_read,
    .write      = mqtt_write,
    .subscribe  = mqtt_subscribe,
};
#endif
