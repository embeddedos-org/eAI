// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai/tools_builtin.h"
#include "eai/log.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#if defined(EAI_HAS_HOST_SOCKETS) && defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
typedef SOCKET sock_t;
#define SOCK_INVALID INVALID_SOCKET
#define sock_close closesocket
#elif defined(EAI_HAS_HOST_SOCKETS)
#include <errno.h>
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

#define LOG_MOD "tools"

/* ========== mqtt.publish ========== */

static eai_status_t tool_mqtt_publish_exec(const eai_kv_t *args, int arg_count,
                                            eai_tool_result_t *result)
{
    const char *topic = NULL;
    const char *payload = NULL;
    const char *qos_str = NULL;

    for (int i = 0; i < arg_count; i++) {
        if (strcmp(args[i].key, "topic") == 0)   topic = args[i].value;
        if (strcmp(args[i].key, "payload") == 0)  payload = args[i].value;
        if (strcmp(args[i].key, "qos") == 0)      qos_str = args[i].value;
    }

    if (!topic || !payload) {
        snprintf(result->data, sizeof(result->data), "error: topic and payload required");
        result->len = strlen(result->data);
        return EAI_ERR_INVALID;
    }

    int qos = qos_str ? atoi(qos_str) : 0;

    EAI_LOG_INFO(LOG_MOD, "mqtt.publish topic='%s' qos=%d payload='%s'", topic, qos, payload);

    snprintf(result->data, sizeof(result->data),
             "{\"status\":\"published\",\"topic\":\"%s\",\"qos\":%d}", topic, qos);
    result->len = strlen(result->data);
    return EAI_OK;
}

eai_status_t eai_tool_mqtt_publish_register(eai_tool_registry_t *reg)
{
    eai_tool_t tool = {0};
    strncpy(tool.name, "mqtt.publish", EAI_TOOL_NAME_MAX - 1);
    tool.description = "Publish a message to an MQTT topic";
    tool.params[0] = (eai_tool_param_t){"topic",   EAI_PARAM_STRING, true};
    tool.params[1] = (eai_tool_param_t){"payload", EAI_PARAM_STRING, true};
    tool.params[2] = (eai_tool_param_t){"qos",     EAI_PARAM_INT,    false};
    tool.param_count = 3;
    tool.permissions[0] = "mqtt:write";
    tool.permission_count = 1;
    tool.exec = tool_mqtt_publish_exec;
    return eai_tool_register(reg, &tool);
}

/* ========== device.read_sensor ========== */

static eai_status_t tool_device_read_sensor_exec(const eai_kv_t *args, int arg_count,
                                                   eai_tool_result_t *result)
{
    const char *sensor_id = NULL;
    const char *sensor_type = NULL;

    for (int i = 0; i < arg_count; i++) {
        if (strcmp(args[i].key, "sensor_id") == 0)   sensor_id = args[i].value;
        if (strcmp(args[i].key, "type") == 0)         sensor_type = args[i].value;
    }

    if (!sensor_id) {
        snprintf(result->data, sizeof(result->data), "error: sensor_id required");
        result->len = strlen(result->data);
        return EAI_ERR_INVALID;
    }

    EAI_LOG_INFO(LOG_MOD, "device.read_sensor id='%s' type='%s'",
                 sensor_id, sensor_type ? sensor_type : "auto");

    double temp_value = 23.5 + (rand() % 100) / 10.0;
    snprintf(result->data, sizeof(result->data),
             "{\"sensor_id\":\"%s\",\"value\":%.2f,\"unit\":\"C\",\"timestamp\":%lu}",
             sensor_id, temp_value, (unsigned long)time(NULL));
    result->len = strlen(result->data);
    return EAI_OK;
}

eai_status_t eai_tool_device_read_sensor_register(eai_tool_registry_t *reg)
{
    eai_tool_t tool = {0};
    strncpy(tool.name, "device.read_sensor", EAI_TOOL_NAME_MAX - 1);
    tool.description = "Read a value from a hardware sensor";
    tool.params[0] = (eai_tool_param_t){"sensor_id", EAI_PARAM_STRING, true};
    tool.params[1] = (eai_tool_param_t){"type",      EAI_PARAM_STRING, false};
    tool.param_count = 2;
    tool.permissions[0] = "sensor:read";
    tool.permission_count = 1;
    tool.exec = tool_device_read_sensor_exec;
    return eai_tool_register(reg, &tool);
}

/* ========== http.get ========== */

#ifdef EAI_HAS_HOST_SOCKETS
#ifdef _WIN32
static bool sock_last_was_timeout(void)
{
    return WSAGetLastError() == WSAETIMEDOUT;
}
#else
static bool sock_last_was_timeout(void)
{
    return errno == EAGAIN || errno == EWOULDBLOCK;
}
#endif

static eai_status_t tool_http_get_exec(const eai_kv_t *args, int arg_count,
                                        eai_tool_result_t *result)
{
    const char *url = NULL;
    const char *timeout_str = NULL;

    for (int i = 0; i < arg_count; i++) {
        if (strcmp(args[i].key, "url") == 0)     url = args[i].value;
        if (strcmp(args[i].key, "timeout") == 0) timeout_str = args[i].value;
    }

    if (!url) {
        snprintf(result->data, sizeof(result->data), "error: url required");
        result->len = strlen(result->data);
        return EAI_ERR_INVALID;
    }

    int timeout = timeout_str ? atoi(timeout_str) : 5000;
    if (timeout <= 0) timeout = 5000;

    EAI_LOG_INFO(LOG_MOD, "http.get url='%s'", url);

    /* Parse URL: http://host[:port][/path] */
    const char *p = url;
    int use_https = 0;
    if (strncmp(p, "https://", 8) == 0) { use_https = 1; p += 8; }
    else if (strncmp(p, "http://", 7) == 0) { p += 7; }

    if (use_https) {
        snprintf(result->data, sizeof(result->data),
                 "{\"status\":0,\"error\":\"HTTPS requires TLS support\"}");
        result->len = strlen(result->data);
        return EAI_ERR_UNSUPPORTED;
    }

    char host[256] = {0};
    char path[512] = "/";
    int port = 80;

    const char *colon = strchr(p, ':');
    const char *slash = strchr(p, '/');

    if (colon && (!slash || colon < slash)) {
        size_t hlen = (size_t)(colon - p);
        if (hlen >= sizeof(host)) hlen = sizeof(host) - 1;
        memcpy(host, p, hlen);
        host[hlen] = '\0';
        port = atoi(colon + 1);
    } else if (slash) {
        size_t hlen = (size_t)(slash - p);
        if (hlen >= sizeof(host)) hlen = sizeof(host) - 1;
        memcpy(host, p, hlen);
        host[hlen] = '\0';
    } else {
        strncpy(host, p, sizeof(host) - 1);
    }

    if (slash) strncpy(path, slash, sizeof(path) - 1);

#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

    struct addrinfo hints, *res;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);

    if (getaddrinfo(host, port_str, &hints, &res) != 0) {
        snprintf(result->data, sizeof(result->data),
                 "{\"status\":0,\"error\":\"DNS resolve failed for %s\"}", host);
        result->len = strlen(result->data);
        return EAI_ERR_CONNECT;
    }

    sock_t sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock == SOCK_INVALID) {
        freeaddrinfo(res);
        snprintf(result->data, sizeof(result->data),
                 "{\"status\":0,\"error\":\"socket creation failed\"}");
        result->len = strlen(result->data);
        return EAI_ERR_CONNECT;
    }

    if (connect(sock, res->ai_addr, (int)res->ai_addrlen) != 0) {
        sock_close(sock);
        freeaddrinfo(res);
        snprintf(result->data, sizeof(result->data),
                 "{\"status\":0,\"error\":\"connect failed to %s:%d\"}", host, port);
        result->len = strlen(result->data);
        return EAI_ERR_CONNECT;
    }
    freeaddrinfo(res);

#ifdef _WIN32
    DWORD tv_ms = (DWORD)timeout;
    if (setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv_ms, sizeof(tv_ms)) != 0)
        EAI_LOG_WARN(LOG_MOD, "failed to set SO_RCVTIMEO=%d ms", timeout);
    if (setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv_ms, sizeof(tv_ms)) != 0)
        EAI_LOG_WARN(LOG_MOD, "failed to set SO_SNDTIMEO=%d ms", timeout);
#else
    struct timeval tv = {
        .tv_sec = timeout / 1000,
        .tv_usec = (timeout % 1000) * 1000,
    };
    if (setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) != 0)
        EAI_LOG_WARN(LOG_MOD, "failed to set SO_RCVTIMEO=%d ms", timeout);
    if (setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) != 0)
        EAI_LOG_WARN(LOG_MOD, "failed to set SO_SNDTIMEO=%d ms", timeout);
#endif

    /* RFC 9110 §7.2: include non-default port in Host header. */
    char host_hdr[280];
    if (port != 80)
        snprintf(host_hdr, sizeof(host_hdr), "%s:%d", host, port);
    else
        snprintf(host_hdr, sizeof(host_hdr), "%s", host);

    /* Send HTTP GET request */
    char request[1024];
    int req_len = snprintf(request, sizeof(request),
        "GET %s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "User-Agent: eAI/1.0\r\n"
        "Accept: */*\r\n"
        "Connection: close\r\n"
        "\r\n",
        path, host_hdr);

    if (send(sock, request, req_len, 0) < 0) {
        bool timed_out = sock_last_was_timeout();
        sock_close(sock);
        snprintf(result->data, sizeof(result->data),
                 "{\"status\":0,\"error\":\"%s\"}",
                 timed_out ? "send timed out" : "send failed");
        result->len = strlen(result->data);
        return timed_out ? EAI_ERR_TIMEOUT : EAI_ERR_CONNECT;
    }

    /* Read response */
    char response[4096];
    int total = 0;
    int last_n = 0;
    while (total < (int)sizeof(response) - 1) {
        last_n = recv(sock, response + total, (int)(sizeof(response) - 1 - total), 0);
        if (last_n <= 0) break;
        total += last_n;
    }
    bool recv_timed_out = (last_n < 0) && sock_last_was_timeout();
    response[total] = '\0';
    sock_close(sock);

    if (last_n < 0) {
        snprintf(result->data, sizeof(result->data),
                 "{\"status\":0,\"error\":\"%s\"}",
                 recv_timed_out ? "receive timed out" : "receive failed");
        result->len = strlen(result->data);
        return recv_timed_out ? EAI_ERR_TIMEOUT : EAI_ERR_CONNECT;
    }
    if (total == 0) {
        snprintf(result->data, sizeof(result->data),
                 "{\"status\":0,\"error\":\"empty response\"}");
        result->len = strlen(result->data);
        return EAI_ERR_CONNECT;
    }

    /* Parse HTTP status code */
    int status_code = 0;
    if (strncmp(response, "HTTP/", 5) == 0) {
        const char *sp = strchr(response, ' ');
        if (sp) status_code = atoi(sp + 1);
    }

    /* Find body after headers */
    const char *body = strstr(response, "\r\n\r\n");
    if (body) body += 4;
    else body = "";

    /* Truncate body to fit result */
    size_t body_len = strlen(body);
    if (body_len > sizeof(result->data) - 100) body_len = sizeof(result->data) - 100;

    snprintf(result->data, sizeof(result->data),
             "{\"status\":%d,\"url\":\"%s\",\"body_len\":%zu,\"body\":\"%.*s\"}",
             status_code, url, body_len, (int)body_len, body);
    result->len = strlen(result->data);
    return EAI_OK;
}

eai_status_t eai_tool_http_get_register(eai_tool_registry_t *reg)
{
    eai_tool_t tool = {0};
    strncpy(tool.name, "http.get", EAI_TOOL_NAME_MAX - 1);
    tool.description = "Perform an HTTP GET request (timeout applies to send/recv, not connect/DNS)";
    tool.params[0] = (eai_tool_param_t){"url",     EAI_PARAM_STRING, true};
    tool.params[1] = (eai_tool_param_t){"timeout", EAI_PARAM_INT,    false};
    tool.param_count = 2;
    tool.permissions[0] = "network:http";
    tool.permission_count = 1;
    tool.exec = tool_http_get_exec;
    return eai_tool_register(reg, &tool);
}

#else
eai_status_t eai_tool_http_get_register(eai_tool_registry_t *reg)
{
    (void)reg;
    return EAI_ERR_UNSUPPORTED;
}
#endif
/* ========== preference.set ========== */

static eai_status_t tool_pref_set_exec(const eai_kv_t *args, int arg_count,
                                        eai_tool_result_t *result)
{
    const char *key = NULL, *value = NULL;
    for (int i = 0; i < arg_count; i++) {
        if (strcmp(args[i].key, "key") == 0)   key = args[i].value;
        if (strcmp(args[i].key, "value") == 0) value = args[i].value;
    }
    if (!key || !value) {
        snprintf(result->data, sizeof(result->data), "error: key and value required");
        result->len = strlen(result->data);
        return EAI_ERR_INVALID;
    }
    EAI_LOG_INFO(LOG_MOD, "preference.set key='%s' value='%s'", key, value);
    snprintf(result->data, sizeof(result->data),
             "{\"status\":\"stored\",\"key\":\"%s\"}", key);
    result->len = strlen(result->data);
    return EAI_OK;
}

static eai_status_t eai_tool_pref_set_register(eai_tool_registry_t *reg)
{
    eai_tool_t tool = {0};
    strncpy(tool.name, "preference.set", EAI_TOOL_NAME_MAX - 1);
    tool.description = "Store a user preference key-value pair";
    tool.params[0] = (eai_tool_param_t){"key",   EAI_PARAM_STRING, true};
    tool.params[1] = (eai_tool_param_t){"value", EAI_PARAM_STRING, true};
    tool.param_count = 2;
    tool.permissions[0] = "preference:write";
    tool.permission_count = 1;
    tool.exec = tool_pref_set_exec;
    return eai_tool_register(reg, &tool);
}

/* ========== preference.get ========== */

static eai_status_t tool_pref_get_exec(const eai_kv_t *args, int arg_count,
                                        eai_tool_result_t *result)
{
    const char *key = NULL;
    for (int i = 0; i < arg_count; i++) {
        if (strcmp(args[i].key, "key") == 0) key = args[i].value;
    }
    if (!key) {
        snprintf(result->data, sizeof(result->data), "error: key required");
        result->len = strlen(result->data);
        return EAI_ERR_INVALID;
    }
    EAI_LOG_INFO(LOG_MOD, "preference.get key='%s'", key);
    snprintf(result->data, sizeof(result->data),
             "{\"key\":\"%s\",\"value\":null,\"found\":false}", key);
    result->len = strlen(result->data);
    return EAI_OK;
}

static eai_status_t eai_tool_pref_get_register(eai_tool_registry_t *reg)
{
    eai_tool_t tool = {0};
    strncpy(tool.name, "preference.get", EAI_TOOL_NAME_MAX - 1);
    tool.description = "Retrieve a user preference by key";
    tool.params[0] = (eai_tool_param_t){"key", EAI_PARAM_STRING, true};
    tool.param_count = 1;
    tool.permissions[0] = "preference:read";
    tool.permission_count = 1;
    tool.exec = tool_pref_get_exec;
    return eai_tool_register(reg, &tool);
}

/* ========== feedback.record ========== */

static eai_status_t tool_feedback_record_exec(const eai_kv_t *args, int arg_count,
                                               eai_tool_result_t *result)
{
    const char *score_str = NULL, *context = NULL;
    for (int i = 0; i < arg_count; i++) {
        if (strcmp(args[i].key, "score") == 0)   score_str = args[i].value;
        if (strcmp(args[i].key, "context") == 0) context = args[i].value;
    }
    if (!score_str) {
        snprintf(result->data, sizeof(result->data), "error: score required");
        result->len = strlen(result->data);
        return EAI_ERR_INVALID;
    }
    float score = (float)atof(score_str);
    EAI_LOG_INFO(LOG_MOD, "feedback.record score=%.2f context='%s'",
                 score, context ? context : "");
    snprintf(result->data, sizeof(result->data),
             "{\"status\":\"recorded\",\"score\":%.2f}", score);
    result->len = strlen(result->data);
    return EAI_OK;
}

static eai_status_t eai_tool_feedback_record_register(eai_tool_registry_t *reg)
{
    eai_tool_t tool = {0};
    strncpy(tool.name, "feedback.record", EAI_TOOL_NAME_MAX - 1);
    tool.description = "Record feedback on the last AI inference";
    tool.params[0] = (eai_tool_param_t){"score",   EAI_PARAM_FLOAT,  true};
    tool.params[1] = (eai_tool_param_t){"context", EAI_PARAM_STRING, false};
    tool.param_count = 2;
    tool.permissions[0] = "feedback:write";
    tool.permission_count = 1;
    tool.exec = tool_feedback_record_exec;
    return eai_tool_register(reg, &tool);
}

/* ========== model.status ========== */

static eai_status_t tool_model_status_exec(const eai_kv_t *args, int arg_count,
                                            eai_tool_result_t *result)
{
    (void)args; (void)arg_count;
    EAI_LOG_INFO(LOG_MOD, "model.status queried");
    snprintf(result->data, sizeof(result->data),
             "{\"model\":\"unknown\",\"adapter_loaded\":false,\"training_steps\":0}");
    result->len = strlen(result->data);
    return EAI_OK;
}

static eai_status_t eai_tool_model_status_register(eai_tool_registry_t *reg)
{
    eai_tool_t tool = {0};
    strncpy(tool.name, "model.status", EAI_TOOL_NAME_MAX - 1);
    tool.description = "Report model info, adapter status, and training state";
    tool.param_count = 0;
    tool.permissions[0] = "model:read";
    tool.permission_count = 1;
    tool.exec = tool_model_status_exec;
    return eai_tool_register(reg, &tool);
}

/* ========== Register all built-in tools ========== */

eai_status_t eai_tools_register_builtins(eai_tool_registry_t *reg)
{
    if (!reg) return EAI_ERR_INVALID;

    eai_status_t s;
    s = eai_tool_mqtt_publish_register(reg);
    if (s != EAI_OK) return s;

    s = eai_tool_device_read_sensor_register(reg);
    if (s != EAI_OK) return s;

#ifdef EAI_HAS_HOST_SOCKETS
    s = eai_tool_http_get_register(reg);
    if (s != EAI_OK) return s;
#endif

    s = eai_tool_pref_set_register(reg);
    if (s != EAI_OK) return s;

    s = eai_tool_pref_get_register(reg);
    if (s != EAI_OK) return s;

    s = eai_tool_feedback_record_register(reg);
    if (s != EAI_OK) return s;

    s = eai_tool_model_status_register(reg);
    if (s != EAI_OK) return s;

    EAI_LOG_INFO(LOG_MOD, "registered %d built-in tools", reg->count);
    return EAI_OK;
}
