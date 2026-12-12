// SPDX-License-Identifier: MIT
// HAL Network implementation for Windows (Winsock2)

#include "eai/platform.h"
#include <string.h>
#include <stdio.h>

#ifdef _WIN32

#include <winsock2.h>
#include <ws2tcpip.h>
#include <limits.h>
#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#endif

static int winsock_initialized = 0;

static bool ensure_winsock(void)
{
    if (!winsock_initialized) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            return false;
        }
        winsock_initialized = 1;
    }
    return true;
}

static eai_status_t win_socket_create(eai_socket_t *sock, eai_socket_type_t type)
{
    if (!sock) return EAI_ERR_INVALID;
    if (type != EAI_SOCK_TCP && type != EAI_SOCK_UDP) return EAI_ERR_INVALID;
    *sock = NULL;
    if (!ensure_winsock()) return EAI_ERR_IO;

    int stype = (type == EAI_SOCK_UDP) ? SOCK_DGRAM : SOCK_STREAM;
    SOCKET s = socket(AF_INET, stype, 0);
    if (s == INVALID_SOCKET) return EAI_ERR_IO;
    *sock = (eai_socket_t)(intptr_t)(s + 1);
    return EAI_OK;
}

static SOCKET sock_s(eai_socket_t sock)
{
    return (SOCKET)((intptr_t)sock - 1);
}

static eai_status_t win_connect(eai_socket_t sock, const char *host, uint16_t port)
{
    if (!sock || !host || host[0] == '\0') return EAI_ERR_INVALID;
    if (!ensure_winsock()) return EAI_ERR_CONNECT;

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    char port_str[8];
    snprintf(port_str, sizeof(port_str), "%u", port);

    if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res)
        return EAI_ERR_CONNECT;
    if (!res->ai_addr) {
        freeaddrinfo(res);
        return EAI_ERR_CONNECT;
    }

    int rc = connect(sock_s(sock), res->ai_addr, (int)res->ai_addrlen);
    freeaddrinfo(res);
    return (rc == 0) ? EAI_OK : EAI_ERR_CONNECT;
}

static eai_status_t win_send(eai_socket_t sock, const void *data, size_t len, size_t *sent)
{
    if (sent) *sent = 0;
    if (!sock || !data) return EAI_ERR_INVALID;
    int chunk = len > (size_t)INT_MAX ? INT_MAX : (int)len;
    int n = send(sock_s(sock), (const char *)data, chunk, 0);
    if (n == SOCKET_ERROR) return EAI_ERR_IO;
    if (sent) *sent = (size_t)n;
    return EAI_OK;
}

static eai_status_t win_recv(eai_socket_t sock, void *buf, size_t buf_size, size_t *received)
{
    if (received) *received = 0;
    if (!sock || !buf) return EAI_ERR_INVALID;
    int chunk = buf_size > (size_t)INT_MAX ? INT_MAX : (int)buf_size;
    int n = recv(sock_s(sock), (char *)buf, chunk, 0);
    if (n == SOCKET_ERROR) return EAI_ERR_IO;
    if (received) *received = (size_t)n;
    return EAI_OK;
}

static void win_close(eai_socket_t sock)
{
    if (!sock) return;
    closesocket(sock_s(sock));
}

static eai_status_t win_dns_resolve(const char *hostname, char *ip_buf, size_t ip_buf_size)
{
    if (ip_buf && ip_buf_size > 0) ip_buf[0] = '\0';
    if (!hostname || hostname[0] == '\0' || !ip_buf || ip_buf_size == 0) {
        return EAI_ERR_INVALID;
    }
    if (!ensure_winsock()) return EAI_ERR_IO;

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;

    if (getaddrinfo(hostname, NULL, &hints, &res) != 0 || !res)
        return EAI_ERR_NOT_FOUND;
    if (!res->ai_addr || res->ai_addrlen < sizeof(struct sockaddr_in)) {
        freeaddrinfo(res);
        return EAI_ERR_NOT_FOUND;
    }

    struct sockaddr_in *addr = (struct sockaddr_in *)res->ai_addr;
    const char *ok = inet_ntop(AF_INET, &addr->sin_addr, ip_buf, ip_buf_size);
    freeaddrinfo(res);
    if (!ok) {
        ip_buf[0] = '\0';
        return EAI_ERR_INVALID;
    }
    return EAI_OK;
}

const eai_hal_net_ops_t eai_hal_windows_net_ops = {
    .socket_create = win_socket_create,
    .connect       = win_connect,
    .send          = win_send,
    .recv          = win_recv,
    .close         = win_close,
    .dns_resolve   = win_dns_resolve,
};

#endif /* _WIN32 */
