// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Shared loopback socket and thread helpers for C unit tests.

#ifndef EAI_TEST_NET_UTIL_H
#define EAI_TEST_NET_UTIL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef EAI_HAS_HOST_SOCKETS
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <process.h>

typedef SOCKET eai_test_sock_t;
typedef int eai_test_socklen_t;
typedef HANDLE eai_test_thread_t;
typedef unsigned(__stdcall *eai_test_thread_fn)(void *);
#define EAI_TEST_SOCK_INVALID INVALID_SOCKET
#define eai_test_sock_close closesocket
#define eai_test_sleep_ms(ms) Sleep(ms)
#define EAI_TEST_THREAD_CALL __stdcall
#define EAI_TEST_THREAD_RET_TYPE unsigned
#define EAI_TEST_THREAD_RET 0
#else
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <pthread.h>

typedef int eai_test_sock_t;
typedef socklen_t eai_test_socklen_t;
typedef pthread_t eai_test_thread_t;
typedef void *(*eai_test_thread_fn)(void *);
#define EAI_TEST_SOCK_INVALID (-1)
#define eai_test_sock_close close
#define EAI_TEST_THREAD_CALL
#define EAI_TEST_THREAD_RET_TYPE void *
#define EAI_TEST_THREAD_RET NULL

static inline void eai_test_sleep_ms(int ms)
{
    struct timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    select(0, NULL, NULL, NULL, &tv);
}
#endif

#if !defined(__STDC_NO_ATOMICS__) && !defined(_MSC_VER)
#include <stdatomic.h>
typedef atomic_int eai_test_stop_t;
#define eai_test_stop_load(p) atomic_load((p))
#define eai_test_stop_set(p) atomic_store((p), 1)
#elif defined(_MSC_VER) && defined(_WIN32)
typedef volatile LONG eai_test_stop_t;
#define eai_test_stop_load(p) (InterlockedCompareExchange((p), 0, 0) != 0)
#define eai_test_stop_set(p) ((void)InterlockedExchange((p), 1))
#else
typedef volatile int eai_test_stop_t;
#define eai_test_stop_load(p) (*(p))
#define eai_test_stop_set(p) (*(p) = 1)
#endif

static inline int eai_test_thread_start(eai_test_thread_t *th,
                                        eai_test_thread_fn fn, void *arg)
{
#ifdef _WIN32
    uintptr_t h = _beginthreadex(NULL, 0, fn, arg, 0, NULL);
    if (h == 0) return -1;
    *th = (HANDLE)h;
    return 0;
#else
    return pthread_create(th, NULL, fn, arg) == 0 ? 0 : -1;
#endif
}

static inline void eai_test_thread_join(eai_test_thread_t th)
{
#ifdef _WIN32
    WaitForSingleObject(th, INFINITE);
    CloseHandle(th);
#else
    pthread_join(th, NULL);
#endif
}

static inline void eai_test_write_le32(uint8_t *buf, uint32_t v)
{
    buf[0] = (uint8_t)(v);
    buf[1] = (uint8_t)(v >> 8);
    buf[2] = (uint8_t)(v >> 16);
    buf[3] = (uint8_t)(v >> 24);
}

static inline uint32_t eai_test_read_le32(const uint8_t *buf)
{
    return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
           ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

static inline int eai_test_recv_exact(eai_test_sock_t s, uint8_t *buf, size_t len)
{
    size_t recvd = 0;
    while (recvd < len) {
        int n = recv(s, (char *)(buf + recvd), (int)(len - recvd), 0);
        if (n <= 0) return -1;
        recvd += (size_t)n;
    }
    return 0;
}

static inline eai_test_sock_t eai_test_start_loopback_listener(int *out_port,
                                                                 int accept_timeout_ms)
{
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return EAI_TEST_SOCK_INVALID;
#endif
    eai_test_sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == EAI_TEST_SOCK_INVALID) return EAI_TEST_SOCK_INVALID;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(fd, 1) != 0) {
        eai_test_sock_close(fd);
        return EAI_TEST_SOCK_INVALID;
    }

    if (accept_timeout_ms > 0) {
#ifdef _WIN32
        DWORD tv_ms = (DWORD)accept_timeout_ms;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO,
                   (const char *)&tv_ms, sizeof(tv_ms));
#else
        struct timeval tv;
        tv.tv_sec = accept_timeout_ms / 1000;
        tv.tv_usec = (accept_timeout_ms % 1000) * 1000;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif
    }

    eai_test_socklen_t len = sizeof(addr);
    if (getsockname(fd, (struct sockaddr *)&addr, &len) != 0) {
        eai_test_sock_close(fd);
        return EAI_TEST_SOCK_INVALID;
    }
    *out_port = (int)ntohs(addr.sin_port);
    return fd;
}

static inline eai_test_sock_t eai_test_wait_accept(eai_test_sock_t listen_fd,
                                                     int max_wait_ms,
                                                     eai_test_stop_t *stop_flag)
{
    int elapsed = 0;
    while (elapsed < max_wait_ms && (!stop_flag || !eai_test_stop_load(stop_flag))) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(listen_fd, &rfds);
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 50000;
#ifdef _WIN32
        int ready = select(0, &rfds, NULL, NULL, &tv);
#else
        int ready = select(listen_fd + 1, &rfds, NULL, NULL, &tv);
#endif
        if (ready > 0 && FD_ISSET(listen_fd, &rfds)) {
            return accept(listen_fd, NULL, NULL);
        }
        if (ready < 0) break;
        elapsed += 50;
    }
    return EAI_TEST_SOCK_INVALID;
}

static inline uint64_t eai_test_now_ms(void)
{
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000u + (uint64_t)(tv.tv_usec / 1000);
#endif
}
#endif /* EAI_HAS_HOST_SOCKETS */

#endif /* EAI_TEST_NET_UTIL_H */
