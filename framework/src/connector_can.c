// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_fw/connector.h"
#include "eai/log.h"
#include <errno.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef __linux__
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <time.h>
#include <net/if.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <unistd.h>
#define CAN_SOCKET_SUPPORT 1
#else
#define CAN_SOCKET_SUPPORT 0
#endif

#define LOG_MOD "conn-can"
#define CAN_DEFAULT_BITRATE    500000
#define CAN_MAX_BITRATE        8000000
#define CAN_DEFAULT_TIMEOUT_MS 5000
#define CAN_IFNAME_MAX         16

typedef struct {
    char interface_name[CAN_IFNAME_MAX];  /* e.g., "can0", "vcan0" */
    int  bitrate;
    int  timeout_ms;
    bool connected;
#if CAN_SOCKET_SUPPORT
    int      sock;
    bool     filter_configured;
    bool     has_filter;
    uint32_t active_filter_id;
#endif
} can_ctx_t;

#if CAN_SOCKET_SUPPORT
/* sock = -1 prevents can_connect() entry teardown from closing fd 0 (stdin). */
static can_ctx_t g_can_ctx = { .sock = -1 };
#else
static can_ctx_t g_can_ctx;
#endif

static bool can_parse_positive_int(const char *s, int min_v, int max_v, int *out)
{
    if (!s || s[0] < '0' || s[0] > '9') return false;
    errno = 0;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (errno == ERANGE || !end || *end != '\0' || v < min_v || v > max_v) {
        return false;
    }
    *out = (int)v;
    return true;
}

static bool can_parse_id(const char *s, uint32_t *out)
{
    if (!s || s[0] < '0' || s[0] > '9') return false;
    errno = 0;
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 0);
    if (errno == ERANGE || !end || *end != '\0' || v > 0x1FFFFFFFUL) {
        return false;
    }
    *out = (uint32_t)v;
    return true;
}

#if CAN_SOCKET_SUPPORT
/* One timeout budget per connector call (eAI#158 review).
   SO_RCVTIMEO/SO_SNDTIMEO bound each individual read()/write(), not the
   sequence of them, so a bare `while (errno == EINTR)` retry restarts the
   full wait on every signal and a stream of signals can outlast timeout_ms
   indefinitely. These helpers take one monotonic deadline at the start of a
   call and shrink the socket timeout to the remaining time before each retry,
   so the documented per-call bound holds however many signals arrive. */
static void can_deadline_from_now(const can_ctx_t *ctx, struct timespec *deadline)
{
    clock_gettime(CLOCK_MONOTONIC, deadline);
    deadline->tv_sec  += ctx->timeout_ms / 1000;
    deadline->tv_nsec += (long)(ctx->timeout_ms % 1000) * 1000000L;
    if (deadline->tv_nsec >= 1000000000L) {
        deadline->tv_sec  += 1;
        deadline->tv_nsec -= 1000000000L;
    }
}

/* Returns false when the budget is spent; otherwise arms `opt` with what is
   left. A remaining time of zero would mean "block forever" to the kernel, so
   it is clamped to 1 us. */
static bool can_arm_remaining(const can_ctx_t *ctx, const struct timespec *deadline, int opt)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    long long us = (long long)(deadline->tv_sec - now.tv_sec) * 1000000LL
                 + (long long)(deadline->tv_nsec - now.tv_nsec) / 1000LL;
    if (us <= 0) return false;
    struct timeval tv;
    tv.tv_sec  = (time_t)(us / 1000000LL);
    tv.tv_usec = (suseconds_t)(us % 1000000LL);
    if (tv.tv_sec == 0 && tv.tv_usec == 0) tv.tv_usec = 1;
    (void)setsockopt(ctx->sock, SOL_SOCKET, opt, &tv, sizeof(tv));
    return true;
}

/* Restore the full per-call timeout the connector was configured with. */
static void can_restore_timeout(const can_ctx_t *ctx, int opt)
{
    struct timeval tv;
    tv.tv_sec  = ctx->timeout_ms / 1000;
    tv.tv_usec = (ctx->timeout_ms % 1000) * 1000;
    (void)setsockopt(ctx->sock, SOL_SOCKET, opt, &tv, sizeof(tv));
}
#endif

static void can_drop_connection(eai_fw_connector_t *conn, can_ctx_t *ctx)
{
#if CAN_SOCKET_SUPPORT
    if (ctx && ctx->sock >= 0) {
        close(ctx->sock);
        ctx->sock = -1;
    }
#endif
    if (ctx) ctx->connected = false;
    if (conn) conn->state = EAI_CONN_DISCONNECTED;
}

static eai_status_t can_connect(eai_fw_connector_t *conn,
                                 const eai_kv_t *params, int param_count)
{
    if (!conn) return EAI_ERR_INVALID;

    can_ctx_t *ctx = &g_can_ctx;
#if CAN_SOCKET_SUPPORT
    if (ctx->sock >= 0) {
        close(ctx->sock);
        ctx->sock = -1;
    }
#endif
    ctx->connected = false;
    conn->ctx = NULL;

    if (param_count < 0 || (param_count > 0 && !params)) {
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_INVALID;
    }

    char interface_name[CAN_IFNAME_MAX];
    memset(interface_name, 0, sizeof(interface_name));
    memcpy(interface_name, "can0", 5);
    int bitrate = CAN_DEFAULT_BITRATE;
    int timeout_ms = CAN_DEFAULT_TIMEOUT_MS;

    for (int i = 0; i < param_count; i++) {
        if (!params[i].key || !params[i].value) {
            conn->state = EAI_CONN_ERROR;
            return EAI_ERR_INVALID;
        }
        if (strcmp(params[i].key, "interface") == 0) {
            size_t ilen = strlen(params[i].value);
            size_t max_len = sizeof(interface_name) - 1;
#if CAN_SOCKET_SUPPORT
            if ((size_t)(IFNAMSIZ - 1) < max_len) {
                max_len = (size_t)(IFNAMSIZ - 1);
            }
#endif
            if (ilen == 0 || ilen > max_len) {
                EAI_LOG_ERROR(LOG_MOD, "invalid CAN interface name");
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
            memcpy(interface_name, params[i].value, ilen + 1);
        } else if (strcmp(params[i].key, "bitrate") == 0) {
            if (!can_parse_positive_int(params[i].value, 1, CAN_MAX_BITRATE, &bitrate)) {
                EAI_LOG_ERROR(LOG_MOD, "invalid CAN bitrate: %s", params[i].value);
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
        } else if (strcmp(params[i].key, "timeout_ms") == 0) {
            if (!can_parse_positive_int(params[i].value, 1, 600000, &timeout_ms)) {
                EAI_LOG_ERROR(LOG_MOD, "invalid CAN timeout_ms: %s", params[i].value);
                conn->state = EAI_CONN_ERROR;
                return EAI_ERR_INVALID;
            }
        }
    }

#if !CAN_SOCKET_SUPPORT
    (void)bitrate;
    (void)timeout_ms;
    EAI_LOG_ERROR(LOG_MOD, "SocketCAN is not supported on this platform");
    conn->state = EAI_CONN_ERROR;
    return EAI_ERR_UNSUPPORTED;
#else
    memset(ctx, 0, sizeof(*ctx));
    ctx->sock = -1;
    memcpy(ctx->interface_name, interface_name, sizeof(ctx->interface_name));
    ctx->bitrate = bitrate;
    ctx->timeout_ms = timeout_ms;

    /* Create SocketCAN raw socket */
    ctx->sock = socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (ctx->sock < 0) {
        EAI_LOG_ERROR(LOG_MOD, "failed to create CAN socket");
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }

    struct timeval tv;
    tv.tv_sec = ctx->timeout_ms / 1000;
    tv.tv_usec = (ctx->timeout_ms % 1000) * 1000;
    if (setsockopt(ctx->sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) != 0 ||
        setsockopt(ctx->sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) != 0) {
        EAI_LOG_ERROR(LOG_MOD, "failed to set CAN socket timeouts");
        close(ctx->sock);
        ctx->sock = -1;
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }

    /* Bind to CAN interface */
    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ctx->interface_name, IFNAMSIZ - 1);
    if (ioctl(ctx->sock, SIOCGIFINDEX, &ifr) < 0) {
        EAI_LOG_ERROR(LOG_MOD, "CAN interface '%s' not found", ctx->interface_name);
        close(ctx->sock);
        ctx->sock = -1;
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }

    struct sockaddr_can addr;
    memset(&addr, 0, sizeof(addr));
    addr.can_family = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;

    if (bind(ctx->sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        EAI_LOG_ERROR(LOG_MOD, "CAN bind failed on %s", ctx->interface_name);
        close(ctx->sock);
        ctx->sock = -1;
        conn->state = EAI_CONN_ERROR;
        return EAI_ERR_CONNECT;
    }

    ctx->connected = true;
    conn->ctx = ctx;
    conn->state = EAI_CONN_CONNECTED;
    EAI_LOG_INFO(LOG_MOD, "connected to %s at %d bps", ctx->interface_name, ctx->bitrate);
    return EAI_OK;
#endif
}

static eai_status_t can_disconnect(eai_fw_connector_t *conn)
{
    if (!conn) return EAI_ERR_INVALID;
    can_ctx_t *ctx = (can_ctx_t *)conn->ctx;
    can_drop_connection(conn, ctx);
    conn->ctx = NULL;
    EAI_LOG_INFO(LOG_MOD, "disconnected");
    return EAI_OK;
}

static eai_status_t can_read(eai_fw_connector_t *conn, const char *can_id,
                              void *buf, size_t buf_size, size_t *bytes_read)
{
    if (bytes_read) *bytes_read = 0;
    if (!conn || !buf || buf_size == 0) return EAI_ERR_INVALID;

    bool has_filter = (can_id && can_id[0] != '\0');
    uint32_t filter_id = 0;
    if (has_filter && !can_parse_id(can_id, &filter_id)) {
        EAI_LOG_ERROR(LOG_MOD, "invalid CAN ID filter: %s", can_id);
        return EAI_ERR_INVALID;
    }

#if !CAN_SOCKET_SUPPORT
    (void)filter_id;
    return EAI_ERR_UNSUPPORTED;
#else
    can_ctx_t *ctx = (can_ctx_t *)conn->ctx;
    if (!ctx || !ctx->connected || ctx->sock < 0) return EAI_ERR_CONNECT;

    if (!ctx->filter_configured || ctx->has_filter != has_filter ||
        (has_filter && ctx->active_filter_id != filter_id)) {
        struct can_filter rfilter;
        if (has_filter) {
            bool filter_eff = (filter_id > 0x7FFu);
            rfilter.can_id = (canid_t)(filter_eff ? (filter_id | CAN_EFF_FLAG) : filter_id);
            rfilter.can_mask = (canid_t)((filter_eff ? CAN_EFF_MASK : CAN_SFF_MASK) |
                                         CAN_EFF_FLAG | CAN_RTR_FLAG);
        } else {
            /* Exclude remote-request and error frames on unfiltered bus reads */
            rfilter.can_id = 0;
            rfilter.can_mask = CAN_RTR_FLAG | CAN_ERR_FLAG;
        }
        if (setsockopt(ctx->sock, SOL_CAN_RAW, CAN_RAW_FILTER,
                       &rfilter, sizeof(rfilter)) != 0) {
            EAI_LOG_ERROR(LOG_MOD, "failed to configure CAN_RAW_FILTER");
            can_drop_connection(conn, ctx);
            return EAI_ERR_CONNECT;
        }
        ctx->filter_configured = true;
        ctx->has_filter = has_filter;
        ctx->active_filter_id = filter_id;
    }

    struct can_frame frame;
    ssize_t nbytes;
    /* A signal that interrupts the blocking read leaves the socket healthy, so
       retry rather than drop it -- but against ONE deadline for the whole call,
       not a fresh SO_RCVTIMEO per retry. */
    struct timespec deadline;
    can_deadline_from_now(ctx, &deadline);
    for (;;) {
        nbytes = read(ctx->sock, &frame, sizeof(frame));
        if (nbytes >= 0 || errno != EINTR) break;
        if (!can_arm_remaining(ctx, &deadline, SO_RCVTIMEO)) {
            can_restore_timeout(ctx, SO_RCVTIMEO);
            EAI_LOG_WARN(LOG_MOD, "CAN read timed out");
            return EAI_ERR_TIMEOUT;
        }
    }
    can_restore_timeout(ctx, SO_RCVTIMEO);
    if (nbytes < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            EAI_LOG_WARN(LOG_MOD, "CAN read timed out");
            return EAI_ERR_TIMEOUT;
        }
        EAI_LOG_ERROR(LOG_MOD, "CAN read error");
        can_drop_connection(conn, ctx);
        return EAI_ERR_CONNECT;
    }
    if ((size_t)nbytes < sizeof(frame)) {
        can_drop_connection(conn, ctx);
        return EAI_ERR_INVALID;
    }

    if (frame.can_id & (CAN_ERR_FLAG | CAN_RTR_FLAG)) {
        EAI_LOG_DEBUG(LOG_MOD, "ignoring non-data CAN frame (can_id=0x%08X)",
                      (unsigned)frame.can_id);
        if (bytes_read) *bytes_read = 0;
        return EAI_OK;
    }

    bool frame_eff = (frame.can_id & CAN_EFF_FLAG) != 0;
    uint32_t id_mask = frame_eff ? CAN_EFF_MASK : CAN_SFF_MASK;

    /* Enforce ID and frame-format match in userspace in addition to CAN_RAW_FILTER */
    if (has_filter) {
        bool filter_eff = (filter_id > 0x7FFu);
        if (frame_eff != filter_eff || (frame.can_id & id_mask) != filter_id) {
            if (bytes_read) *bytes_read = 0;
            return EAI_OK;
        }
    }

    if (frame.can_dlc > sizeof(frame.data)) {
        EAI_LOG_ERROR(LOG_MOD, "invalid CAN DLC: %u", (unsigned)frame.can_dlc);
        return EAI_ERR_INVALID;
    }
    size_t dlc = frame.can_dlc;
    if (buf_size < dlc) {
        EAI_LOG_ERROR(LOG_MOD, "CAN buffer too small (%zu < %zu)", buf_size, dlc);
        return EAI_ERR_INVALID;
    }
    if (dlc > 0) memcpy(buf, frame.data, dlc);
    if (bytes_read) *bytes_read = dlc;

    EAI_LOG_DEBUG(LOG_MOD, "read CAN id=0x%X dlc=%zu",
                  (unsigned)(frame.can_id & id_mask), dlc);
    return EAI_OK;
#endif
}

static eai_status_t can_write(eai_fw_connector_t *conn, const char *can_id,
                               const void *data, size_t data_len)
{
    if (!conn || !can_id || can_id[0] == '\0' || (!data && data_len > 0)) {
        return EAI_ERR_INVALID;
    }
    if (data_len > 8) {
        EAI_LOG_ERROR(LOG_MOD, "CAN frame max 8 bytes, got %zu", data_len);
        return EAI_ERR_INVALID;
    }

    uint32_t tx_id = 0;
    if (!can_parse_id(can_id, &tx_id)) {
        EAI_LOG_ERROR(LOG_MOD, "invalid CAN ID: %s", can_id);
        return EAI_ERR_INVALID;
    }

#if !CAN_SOCKET_SUPPORT
    return EAI_ERR_UNSUPPORTED;
#else
    can_ctx_t *ctx = (can_ctx_t *)conn->ctx;
    if (!ctx || !ctx->connected || ctx->sock < 0) return EAI_ERR_CONNECT;

    struct can_frame frame;
    memset(&frame, 0, sizeof(frame));
    frame.can_id = (canid_t)(tx_id > 0x7FFu ? (tx_id | CAN_EFF_FLAG) : tx_id);
    frame.can_dlc = (uint8_t)data_len;
    if (data_len > 0) memcpy(frame.data, data, data_len);

    ssize_t nbytes;
    /* As in can_read(): an interrupted write has not failed, and the retries
       share one deadline rather than restarting SO_SNDTIMEO each time. */
    struct timespec deadline;
    can_deadline_from_now(ctx, &deadline);
    for (;;) {
        nbytes = write(ctx->sock, &frame, sizeof(frame));
        if (nbytes >= 0 || errno != EINTR) break;
        if (!can_arm_remaining(ctx, &deadline, SO_SNDTIMEO)) {
            can_restore_timeout(ctx, SO_SNDTIMEO);
            EAI_LOG_WARN(LOG_MOD, "CAN write timed out");
            return EAI_ERR_TIMEOUT;
        }
    }
    can_restore_timeout(ctx, SO_SNDTIMEO);
    if (nbytes < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        EAI_LOG_WARN(LOG_MOD, "CAN write timed out");
        return EAI_ERR_TIMEOUT;
    }
    if (nbytes < 0 && errno == ENOBUFS) {
        /* SocketCAN returns ENOBUFS when the interface transmit queue is full.
           The link is up and the socket is usable; the frame simply was not
           queued. Report it like the timeout above so the caller can retry,
           instead of tearing down a working connection. */
        EAI_LOG_WARN(LOG_MOD, "CAN transmit queue full");
        return EAI_ERR_TIMEOUT;
    }
    if (nbytes != (ssize_t)sizeof(frame)) {
        EAI_LOG_ERROR(LOG_MOD, "CAN write error");
        can_drop_connection(conn, ctx);
        return EAI_ERR_CONNECT;
    }

    EAI_LOG_INFO(LOG_MOD, "write CAN id=0x%03X dlc=%d",
                 (unsigned)tx_id, frame.can_dlc);
    return EAI_OK;
#endif
}

const eai_connector_ops_t eai_connector_can_ops = {
    .name       = "can",
    .type       = EAI_CONN_CAN,
    .connect    = can_connect,
    .disconnect = can_disconnect,
    .read       = can_read,
    .write      = can_write,
    .subscribe  = NULL,
};

/* ---- Connector manager implementation ---- */

eai_status_t eai_fw_conn_mgr_init(eai_fw_connector_mgr_t *mgr)
{
    if (!mgr) return EAI_ERR_INVALID;
    memset(mgr, 0, sizeof(*mgr));
    return EAI_OK;
}

eai_status_t eai_fw_conn_add(eai_fw_connector_mgr_t *mgr, const char *name,
                              const eai_connector_ops_t *ops)
{
    if (!mgr || !name || !ops) return EAI_ERR_INVALID;
    if (mgr->count >= EAI_CONNECTOR_MAX) return EAI_ERR_NOMEM;

    eai_fw_connector_t *conn = &mgr->connectors[mgr->count];
    strncpy(conn->name, name, EAI_CONNECTOR_NAME_MAX - 1);
    conn->ops = ops;
    conn->state = EAI_CONN_DISCONNECTED;
    conn->ctx = NULL;
    mgr->count++;

    EAI_LOG_INFO("conn-mgr", "added connector: %s (%s)", name, ops->name);
    return EAI_OK;
}

eai_fw_connector_t *eai_fw_conn_find(eai_fw_connector_mgr_t *mgr, const char *name)
{
    if (!mgr || !name) return NULL;
    for (int i = 0; i < mgr->count; i++) {
        if (strcmp(mgr->connectors[i].name, name) == 0)
            return &mgr->connectors[i];
    }
    return NULL;
}

eai_status_t eai_fw_conn_connect_all(eai_fw_connector_mgr_t *mgr,
                                      const eai_kv_t *params, int param_count)
{
    if (!mgr) return EAI_ERR_INVALID;
    eai_status_t first_err = EAI_OK;
    for (int i = 0; i < mgr->count; i++) {
        if (mgr->connectors[i].ops && mgr->connectors[i].ops->connect) {
            eai_status_t s = mgr->connectors[i].ops->connect(
                &mgr->connectors[i], params, param_count);
            if (s != EAI_OK) {
                EAI_LOG_ERROR("conn-mgr", "failed to connect: %s", mgr->connectors[i].name);
                if (first_err == EAI_OK) first_err = s;
            }
        }
    }
    return first_err;
}

void eai_fw_conn_disconnect_all(eai_fw_connector_mgr_t *mgr)
{
    if (!mgr) return;
    for (int i = 0; i < mgr->count; i++) {
        if (mgr->connectors[i].ops->disconnect) {
            mgr->connectors[i].ops->disconnect(&mgr->connectors[i]);
        }
    }
}
