// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_min/router.h"
#include "eai/log.h"
#include <ctype.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(EAI_HAS_HOST_SOCKETS) && defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
typedef SOCKET sock_t;
#define SOCK_INVALID INVALID_SOCKET
#define sock_close closesocket
#define sock_timed_out() (WSAGetLastError() == WSAETIMEDOUT)
#elif defined(EAI_HAS_HOST_SOCKETS)
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/time.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
typedef int sock_t;
#define SOCK_INVALID (-1)
#define sock_close close
#define sock_timed_out() (errno == EAGAIN || errno == EWOULDBLOCK)
#endif

#define LOG_MOD "min-router"

/* Escape a string for safe embedding in a JSON quoted value.
 * Returns the number of bytes written to dst (excluding NUL). */
static size_t json_escape(const char *src, size_t src_len,
                           char *dst, size_t dst_size)
{
    size_t si = 0, di = 0;
    if (!src || !dst || dst_size == 0) return 0;

    while (si < src_len && src[si] && di < dst_size - 1) {
        char c = src[si];
        switch (c) {
        case '"':  case '\\':
            if (di + 2 >= dst_size) goto done;
            dst[di++] = '\\'; dst[di++] = c;   break;
        case '\n':
            if (di + 2 >= dst_size) goto done;
            dst[di++] = '\\'; dst[di++] = 'n'; break;
        case '\r':
            if (di + 2 >= dst_size) goto done;
            dst[di++] = '\\'; dst[di++] = 'r'; break;
        case '\t':
            if (di + 2 >= dst_size) goto done;
            dst[di++] = '\\'; dst[di++] = 't'; break;
        default:
            dst[di++] = c;                      break;
        }
        si++;
    }
done:
    dst[di] = '\0';
    return di;
}

eai_status_t eai_min_router_init(eai_min_router_t *router, eai_route_target_t default_target)
{
    if (!router) return EAI_ERR_INVALID;
    memset(router, 0, sizeof(*router));
    router->default_target  = default_target;
    router->timeout_ms      = 5000;
    router->cloud_available = false;
    return EAI_OK;
}

eai_status_t eai_min_router_set_cloud(eai_min_router_t *router,
                                       const char *endpoint, const char *api_key)
{
    if (!router || !endpoint) return EAI_ERR_INVALID;
    router->cloud_endpoint  = endpoint;
    router->api_key         = api_key;
    router->cloud_available = true;
    EAI_LOG_INFO(LOG_MOD, "cloud endpoint set: %s", endpoint);
    return EAI_OK;
}

eai_route_target_t eai_min_router_decide(const eai_min_router_t *router,
                                          const eai_inference_input_t *input)
{
    if (!router) return EAI_ROUTE_LOCAL;

    if (router->default_target == EAI_ROUTE_LOCAL)
        return EAI_ROUTE_LOCAL;

    if (router->default_target == EAI_ROUTE_CLOUD) {
        if (router->cloud_available) return EAI_ROUTE_CLOUD;
        EAI_LOG_WARN(LOG_MOD, "cloud requested but unavailable, falling back to local");
        return EAI_ROUTE_LOCAL;
    }

    /* AUTO mode: decide based on input complexity */
    if (input && input->text_len > 2048 && router->cloud_available) {
        EAI_LOG_DEBUG(LOG_MOD, "auto-routing to cloud (large input: %zu bytes)", input->text_len);
        return EAI_ROUTE_CLOUD;
    }

    return EAI_ROUTE_LOCAL;
}

#ifdef EAI_HAS_HOST_SOCKETS
/* Value of the four hex digits at s, or -1. Stops at a NUL. */
static int json_hex4(const char *s)
{
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i];
        int d;
        if (c >= '0' && c <= '9')      d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return -1;
        v = v * 16 + d;
    }
    return v;
}

static size_t utf8_encode(uint32_t cp, char out[4])
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

/* Decode the JSON string whose opening quote is just before src, up to its
 * closing quote. Text that does not fit in dst is dropped, without splitting
 * a character. Returns false, with dst unspecified, when the string
 * is not terminated or has an invalid escape. */
static bool json_unescape(const char *src, char *dst, size_t dst_size, size_t *out_len)
{
    size_t di = 0;
    bool full = false;

    while (*src != '"') {
        char ch[4];
        size_t n = 1;

        if (*src == '\0') return false;
        if (*src != '\\') {
            ch[0] = *src++;
            /* Take a raw UTF-8 sequence as one unit, so it is not split. */
            if ((unsigned char)ch[0] >= 0xC0) {
                while (n < sizeof(ch) && ((unsigned char)*src & 0xC0) == 0x80)
                    ch[n++] = *src++;
            }
        } else {
            src++;
            switch (*src++) {
            case '"':  ch[0] = '"';  break;
            case '\\': ch[0] = '\\'; break;
            case '/':  ch[0] = '/';  break;
            case 'b':  ch[0] = '\b'; break;
            case 'f':  ch[0] = '\f'; break;
            case 'n':  ch[0] = '\n'; break;
            case 'r':  ch[0] = '\r'; break;
            case 't':  ch[0] = '\t'; break;
            case 'u': {
                int hi = json_hex4(src);
                if (hi < 0) return false;
                src += 4;
                uint32_t cp = (uint32_t)hi;
                if (cp >= 0xD800 && cp <= 0xDBFF && src[0] == '\\' && src[1] == 'u') {
                    int lo = json_hex4(src + 2);
                    if (lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + ((uint32_t)lo - 0xDC00);
                        src += 6;
                    }
                }
                /* A lone surrogate is not a character, and a NUL would end
                 * the C string early: use U+FFFD for both. */
                if (cp == 0 || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
                n = utf8_encode(cp, ch);
                break;
            }
            default:
                return false;
            }
        }

        if (!full && di + n < dst_size) {
            memcpy(dst + di, ch, n);
            di += n;
        } else {
            full = true;
        }
    }
    dst[di] = '\0';
    *out_len = di;
    return true;
}

/* Parse host and port from endpoint URL */
static void parse_endpoint(const char *endpoint, char *host, size_t host_size,
                           int *port, char *path, size_t path_size, int *use_https)
{
    *port = 80;
    *use_https = 0;
    const char *p = endpoint;

    if (strncmp(p, "https://", 8) == 0) {
        *use_https = 1;
        *port = 443;
        p += 8;
    } else if (strncmp(p, "http://", 7) == 0) {
        p += 7;
    }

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

    if (slash) {
        strncpy(path, slash, path_size - 1);
        path[path_size - 1] = '\0';
    } else {
        strncpy(path, "/v1/chat/completions", path_size - 1);
    }
}

static uint64_t router_now_ms(void)
{
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
#endif
}

/* Limit each blocking send and recv to timeout_ms; 0 means no limit. */
static bool set_socket_timeout(sock_t sock, uint32_t timeout_ms)
{
#ifdef _WIN32
    DWORD tv = (DWORD)timeout_ms;
#else
    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
#endif
    return setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, sizeof(tv)) == 0 &&
           setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, sizeof(tv)) == 0;
}

/* True if the response has a Content-Length and that much of the body arrived.
 * A server may keep the connection open after a complete reply. No other
 * framing is known, chunked included: such a body counts as incomplete. */
static bool body_complete(const char *response, const char *body, size_t body_len)
{
    static const char name[] = "content-length:";
    const char *p = response;
    while ((p = strstr(p, "\r\n")) != NULL && p + 2 < body) {
        p += 2;
        size_t i = 0;
        while (name[i] && tolower((unsigned char)p[i]) == name[i]) i++;
        if (name[i]) continue;
        p += i;
        p += strspn(p, " \t");
        if (!isdigit((unsigned char)*p)) return false;
        char *end;
        unsigned long length = strtoul(p, &end, 10);
        end += strspn(end, " \t");
        return *end == '\r' && length <= body_len;
    }
    return false;
}

eai_status_t eai_min_router_infer_cloud(eai_min_router_t *router,
                                         const eai_inference_input_t *in,
                                         eai_inference_output_t *out)
{
    if (!out) return EAI_ERR_INVALID;
    /* The caller may reuse the struct: leave no field from an earlier call. */
    memset(out, 0, sizeof(*out));

    if (!in) return EAI_ERR_INVALID;
    if (!router || !router->cloud_available) return EAI_ERR_CONNECT;

    EAI_LOG_INFO(LOG_MOD, "cloud inference: endpoint=%s, input_len=%zu",
                 router->cloud_endpoint, in->text_len);

    char host[256] = {0};
    char path[256] = {0};
    int port = 80;
    int use_https = 0;
    parse_endpoint(router->cloud_endpoint, host, sizeof(host),
                   &port, path, sizeof(path), &use_https);

    if (use_https) {
        /* No TLS in the minimal build. Never fall back to plain HTTP for an
         * https:// endpoint: the request carries the Bearer API key. */
        EAI_LOG_ERROR(LOG_MOD, "HTTPS endpoint requested but the minimal build has no TLS; "
                      "refusing to send the request over plain HTTP");
        return EAI_ERR_UNSUPPORTED;
    }
    EAI_LOG_WARN(LOG_MOD, "Using unencrypted HTTP for cloud inference (INSECURE)");

#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

    uint64_t start_ms = router_now_ms();

    /* Resolve and connect */
    struct addrinfo hints, *res;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);

    if (getaddrinfo(host, port_str, &hints, &res) != 0) {
        EAI_LOG_ERROR(LOG_MOD, "DNS resolve failed for %s", host);
        return EAI_ERR_CONNECT;
    }

    sock_t sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock == SOCK_INVALID) {
        freeaddrinfo(res);
        return EAI_ERR_CONNECT;
    }

    if (!set_socket_timeout(sock, router->timeout_ms)) {
        EAI_LOG_ERROR(LOG_MOD, "cannot set the socket timeout");
        sock_close(sock);
        freeaddrinfo(res);
        return EAI_ERR_CONNECT;
    }

    if (connect(sock, res->ai_addr, (int)res->ai_addrlen) != 0) {
        EAI_LOG_ERROR(LOG_MOD, "TCP connect failed to %s:%d", host, port);
        sock_close(sock);
        freeaddrinfo(res);
        return EAI_ERR_CONNECT;
    }
    freeaddrinfo(res);

    /* Build JSON request body — the user text must be escaped so that
     * quotes, backslashes, and control characters do not break the JSON. */
    char escaped[3072];
    size_t esc_len = in->text_len < 3000 ? in->text_len : 3000;
    json_escape(in->text, esc_len, escaped, sizeof(escaped));

    char body[8192];
    int body_len = snprintf(body, sizeof(body),
        "{\"model\":\"default\",\"messages\":[{\"role\":\"user\",\"content\":\"%s\"}],"
        "\"max_tokens\":256,\"temperature\":0.7}",
        escaped);

    /* Build HTTP POST request */
    char request[8192];
    int req_len = snprintf(request, sizeof(request),
        "POST %s HTTP/1.1\r\n"
        "Host: %s\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %d\r\n"
        "%s%s%s"
        "Connection: close\r\n"
        "\r\n"
        "%s",
        path, host, body_len,
        router->api_key ? "Authorization: Bearer " : "",
        router->api_key ? router->api_key : "",
        router->api_key ? "\r\n" : "",
        body);

    /* Send request */
    size_t sent = 0;
    while (sent < (size_t)req_len) {
        int n = send(sock, request + sent, req_len - (int)sent, 0);
        if (n <= 0) {
            eai_status_t st = (n < 0 && sock_timed_out()) ? EAI_ERR_TIMEOUT : EAI_ERR_CONNECT;
            sock_close(sock);
            return st;
        }
        sent += (size_t)n;
    }

    /* Read response */
    enum { RESPONSE_MAX = 8191 };
    char response[RESPONSE_MAX + 2]; /* one byte more, to see that a reply is too large */
    int total = 0;
    bool timed_out = false;
    while (total < (int)sizeof(response) - 1) {
        int n = recv(sock, response + total, (int)(sizeof(response) - 1 - total), 0);
        if (n <= 0) {
            timed_out = n < 0 && sock_timed_out();
            break;
        }
        total += n;
    }
    response[total] = '\0';
    sock_close(sock);
    out->latency_ms = (uint32_t)(router_now_ms() - start_ms);

    /* Parse HTTP response: find body after \r\n\r\n */
    const char *body_start = strstr(response, "\r\n\r\n");
    if (!body_start && timed_out) {
        EAI_LOG_ERROR(LOG_MOD, "no response from %s:%d within %u ms",
                      host, port, (unsigned)router->timeout_ms);
        return EAI_ERR_TIMEOUT;
    }
    if (!body_start) {
        EAI_LOG_ERROR(LOG_MOD, "malformed HTTP response from %s:%d", host, port);
        return EAI_ERR_RUNTIME;
    }
    body_start += 4;

    /* Extract "content" from JSON response (minimal parser) */
    const char *content = body_start;
    while ((content = strstr(content, "\"content\"")) != NULL) {
        /* An escaped quote is part of another string, not the start of one. */
        bool escaped_quote = content > body_start && content[-1] == '\\';
        content += 9;
        content += strspn(content, " \t\r\n");
        if (*content == ':' && !escaped_quote) break; /* the key, not a value */
    }
    if (content) {
        content++;
        content += strspn(content, " \t\r\n");
        if (*content == '"') {
            content++;
            size_t clen = 0;
            if (json_unescape(content, out->text, sizeof(out->text), &clen)) {
                out->text_len = clen;
                out->confidence = 0.9f;
                out->tokens_used = (uint32_t)(clen / 4);
                EAI_LOG_INFO(LOG_MOD, "cloud inference completed: %zu bytes", clen);
                return EAI_OK;
            }
        }
    }

    bool too_large = total > RESPONSE_MAX;
    if ((timed_out || too_large) &&
        !body_complete(response, body_start,
                       (size_t)total - (size_t)(body_start - response))) {
        /* The rest of the body is missing: do not pass a part of it on. */
        out->text[0] = '\0';
        if (too_large) {
            EAI_LOG_ERROR(LOG_MOD, "response from %s:%d is larger than %d bytes",
                          host, port, (int)RESPONSE_MAX);
            return EAI_ERR_RUNTIME;
        }
        EAI_LOG_ERROR(LOG_MOD, "response from %s:%d stopped for %u ms",
                      host, port, (unsigned)router->timeout_ms);
        return EAI_ERR_TIMEOUT;
    }

    /* Fallback: return raw body */
    size_t raw_len = strlen(body_start);
    if (raw_len >= sizeof(out->text)) {
        raw_len = sizeof(out->text) - 1;
        /* Back up to the start of a UTF-8 character the limit would split. */
        for (int i = 0; i < 3 && ((unsigned char)body_start[raw_len] & 0xC0) == 0x80; i++)
            raw_len--;
        EAI_LOG_WARN(LOG_MOD, "raw response body cut to %zu bytes", raw_len);
    }
    memcpy(out->text, body_start, raw_len);
    out->text[raw_len] = '\0';
    out->text_len = raw_len;
    out->confidence = 0.5f;

    return EAI_OK;
}
#else
eai_status_t eai_min_router_infer_cloud(eai_min_router_t *router,
                                        const eai_inference_input_t *in,
                                        eai_inference_output_t *out)
{
    (void)router;
    if (!out) return EAI_ERR_INVALID;
    memset(out, 0, sizeof(*out));
    if (!in) return EAI_ERR_INVALID;
    return EAI_ERR_UNSUPPORTED;
}
#endif
