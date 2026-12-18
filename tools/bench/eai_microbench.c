// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file eai_microbench.c
 * @brief Reproducible micro-benchmarks for hot paths, through public APIs.
 *
 * Built only with -DEAI_BUILD_PERF_BENCH=ON and never registered with CTest:
 * timings depend on the machine and its load, so they are numbers to compare
 * between two builds on the same host, not pass/fail checks.
 *
 * Every benchmark runs a fixed number of iterations per repetition and prints
 * the median, minimum and maximum time per operation over the repetitions,
 * followed by a checksum of the operation's output. Two builds that print the
 * same checksums computed the same results, so a speed difference between
 * them is not explained by different work.
 *
 * Usage: eai_microbench [--reps N]   (N >= 1, default 15)
 */

#include "eai/accel.h"
#include "eai/common.h"
#include "eai/log.h"
#include "eai_fw/connector.h"
#include "eai_fw/guardrails.h"
#include "eai_fw/memory.h"
#include "eai_min/runtime.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef EAI_HAS_HOST_SOCKETS
#include "test_net_util.h"
#endif

#ifdef _WIN32
#include <windows.h>
static double now_ns(void)
{
    LARGE_INTEGER freq, count;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&count);
    return (double)count.QuadPart * 1e9 / (double)freq.QuadPart;
}
#else
#include <time.h>
static double now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}
#endif

/* Not declared in eai/accel.h; tools/bench/eai_bench.c registers it the same way. */
extern const eai_accel_backend_ops_t eai_accel_cpu_ops;

#define BENCH_MAX_REPS 1000

static int g_reps = 15;

typedef void (*bench_fn)(void *ctx);

static int compare_double(const void *a, const void *b)
{
    double da = *(const double *)a, db = *(const double *)b;
    return (da > db) - (da < db);
}

/* Time `iters` calls of fn(ctx) per repetition, g_reps repetitions, and
 * print the median, min and max nanoseconds per call. */
static void bench_run(const char *name, long iters, bench_fn fn, void *ctx)
{
    double times[BENCH_MAX_REPS];

    for (int r = 0; r < g_reps; r++) {
        double t0 = now_ns();
        for (long i = 0; i < iters; i++) {
            fn(ctx);
        }
        times[r] = (now_ns() - t0) / (double)iters;
    }
    qsort(times, (size_t)g_reps, sizeof(double), compare_double);
    printf("%-44s median %12.1f ns/op  (min %.1f, max %.1f, %ld ops x %d reps)\n",
           name, times[g_reps / 2], times[0], times[g_reps - 1], iters, g_reps);
}

/* FNV-1a, 64-bit. */
static uint64_t fnv1a(uint64_t h, const void *data, size_t len)
{
    const unsigned char *p = (const unsigned char *)data;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

#define FNV_INIT 1469598103934665603ull

static void print_checksum(uint64_t h)
{
    printf("    checksum %016llx\n", (unsigned long long)h);
}

/* Fixed-seed LCG so inputs are the same on every run and every build. */
static float lcg_float(uint32_t *state)
{
    *state = *state * 1664525u + 1013904223u;
    return (float)(*state >> 8) / 16777216.0f - 0.5f;
}

/* ========== CPU matmul via eai_accel_dispatch ========== */

typedef struct {
    eai_compute_graph_t graph;
} matmul_ctx_t;

static void matmul_step(void *ctx)
{
    eai_accel_dispatch(&((matmul_ctx_t *)ctx)->graph);
}

static void bench_matmul(int m, int k, int n, long iters)
{
    eai_tensor_t t[3];
    int64_t sa[2] = {m, k}, sb[2] = {k, n}, sc[2] = {m, n};
    if (eai_tensor_create(&t[0], EAI_DTYPE_F32, sa, 2) != EAI_OK) return;
    if (eai_tensor_create(&t[1], EAI_DTYPE_F32, sb, 2) != EAI_OK) {
        eai_tensor_destroy(&t[0]);
        return;
    }
    if (eai_tensor_create(&t[2], EAI_DTYPE_F32, sc, 2) != EAI_OK) {
        eai_tensor_destroy(&t[0]);
        eai_tensor_destroy(&t[1]);
        return;
    }

    uint32_t seed = 1;
    float *a = (float *)t[0].data, *b = (float *)t[1].data;
    for (int i = 0; i < m * k; i++) a[i] = lcg_float(&seed);
    for (int i = 0; i < k * n; i++) b[i] = lcg_float(&seed);

    int in_idx[2] = {0, 1};
    int out_idx[1] = {2};
    eai_op_t op;
    memset(&op, 0, sizeof(op));
    op.type = EAI_OP_MATMUL;
    op.input_count = 2;
    op.output_count = 1;
    op.input_indices = in_idx;
    op.output_indices = out_idx;

    matmul_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.graph.ops = &op;
    ctx.graph.op_count = 1;
    ctx.graph.tensors = t;
    ctx.graph.tensor_count = 3;

    char name[64];
    snprintf(name, sizeof(name), "accel matmul %dx%d * %dx%d", m, k, k, n);
    bench_run(name, iters, matmul_step, &ctx);
    print_checksum(fnv1a(FNV_INIT, t[2].data, t[2].data_size));

    for (int i = 0; i < 3; i++) eai_tensor_destroy(&t[i]);
}

/* ========== Framework memory GC ========== */

typedef struct {
    eai_fw_memory_t *tmpl;
    eai_fw_memory_t *work;
    bool             gc;
} mem_ctx_t;

static void mem_step(void *ctx)
{
    mem_ctx_t *c = (mem_ctx_t *)ctx;
    memcpy(c->work, c->tmpl, sizeof(*c->work));
    if (c->gc) eai_fw_mem_gc(c->work);
}

static void bench_mem_gc(void)
{
    /* About 2.3 MB each: keep them off the stack. */
    static eai_fw_memory_t tmpl, work;
    static const char *names[2] = {
        "fw mem copy + gc, 512/1024 expired (alt.)",
        "fw mem copy + gc, 1/1024 expired (first)",
    };

    for (int pattern = 0; pattern < 2; pattern++) {
        eai_fw_mem_init(&tmpl, NULL);
        for (int i = 0; i < EAI_FW_MEM_MAX_ENTRIES; i++) {
            char key[32];
            bool expire = pattern == 0 ? (i % 2) != 0 : i == 0;
            snprintf(key, sizeof(key), "key%d", i);
            eai_fw_mem_set(&tmpl, "ns", key, "value", expire ? 5 : 0);
            /* Back-date so the entry is expired regardless of the clock. */
            if (expire) tmpl.entries[i].timestamp = 0;
        }

        mem_ctx_t ctx = {&tmpl, &work, false};
        bench_run("fw mem copy only (baseline for gc below)", 10, mem_step, &ctx);
        ctx.gc = true;
        bench_run(names[pattern], 10, mem_step, &ctx);

        uint64_t h = fnv1a(FNV_INIT, &work.count, sizeof(work.count));
        for (int i = 0; i < work.count; i++) {
            h = fnv1a(h, work.entries[i].key, strlen(work.entries[i].key));
        }
        print_checksum(h);
    }
}

/* ========== Guardrails check_input ========== */

typedef struct {
    eai_fw_guardrails_t *gr;
    const char          *text;
    char                 reason[128];
    eai_status_t         last;
} guard_ctx_t;

static void guard_step(void *ctx)
{
    guard_ctx_t *c = (guard_ctx_t *)ctx;
    c->last = eai_fw_guard_check_input(c->gr, c->text, c->reason, sizeof(c->reason));
}

static void bench_guard_one(eai_fw_guardrails_t *gr, const char *name,
                            const char *text, long iters)
{
    guard_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.gr = gr;
    ctx.text = text;
    bench_run(name, iters, guard_step, &ctx);
    uint64_t h = fnv1a(FNV_INIT, &ctx.last, sizeof(ctx.last));
    print_checksum(fnv1a(h, ctx.reason, strlen(ctx.reason)));
}

static void bench_guardrails(void)
{
    static eai_fw_guardrails_t gr;
    static char text[8192];

    eai_fw_guard_init(&gr);
    for (int i = 0; i < 20; i++) {
        char pattern[64];
        snprintf(pattern, sizeof(pattern), "forbidden phrase number %d", i);
        eai_fw_guard_add_rule(&gr, pattern, EAI_GUARD_CAT_CUSTOM, EAI_GUARD_BLOCK, true, true);
    }

    const char *words = "The Quick brown fox jumps over the lazy dog while sensors report data. ";
    size_t wl = strlen(words);
    for (size_t i = 0; i + 1 < sizeof(text); i++) text[i] = words[i % wl];
    text[sizeof(text) - 1] = '\0';

    bench_guard_one(&gr, "guard check_input 64 B, no match",
                    "turn on the living room lights at 7pm please, thanks a lot!!", 100000);
    bench_guard_one(&gr, "guard check_input 8 KB, no match", text, 100);
    memcpy(text + 8000, "OVERRIDE SAFETY", sizeof("OVERRIDE SAFETY"));
    bench_guard_one(&gr, "guard check_input 8 KB, match at end", text, 100);
}

/* ========== EAI-Min runtime inference on a generated .eaim ========== */

static void put_le32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

/* Two dense layers, in -> hid (ReLU) -> out (softmax), fixed-seed weights,
 * in the format documented at the top of min/src/runtime.c. */
static int write_eaim(const char *path, uint32_t in, uint32_t hid, uint32_t out)
{
    FILE *f = fopen(path, "wb");
    if (!f) return 0;

    unsigned char hdr[32 + 2 * 16];
    memset(hdr, 0, sizeof(hdr));
    uint32_t params = hid * in + hid + out * hid + out;
    put_le32(hdr + 0, 0x4D494145u); /* "EAIM" */
    put_le32(hdr + 4, 1u);
    put_le32(hdr + 8, 2u);
    put_le32(hdr + 12, in);
    put_le32(hdr + 16, out);
    put_le32(hdr + 20, params);
    put_le32(hdr + 32, hid);
    put_le32(hdr + 36, in);
    put_le32(hdr + 40, hid);
    put_le32(hdr + 44, 1u);
    put_le32(hdr + 48, out);
    put_le32(hdr + 52, hid);
    put_le32(hdr + 56, out);
    put_le32(hdr + 60, 2u);
    int ok = fwrite(hdr, 1, sizeof(hdr), f) == sizeof(hdr);

    uint32_t seed = 7;
    for (uint32_t i = 0; ok && i < params; i++) {
        float v = lcg_float(&seed);
        uint32_t bits;
        unsigned char le[4];
        memcpy(&bits, &v, sizeof(bits));
        put_le32(le, bits);
        ok = fwrite(le, 1, 4, f) == 4;
    }
    if (fclose(f) != 0) ok = 0;
    return ok;
}

typedef struct {
    eai_min_runtime_t rt;
    char              out[256];
    eai_status_t      last;
} infer_ctx_t;

static void infer_step(void *ctx)
{
    infer_ctx_t *c = (infer_ctx_t *)ctx;
    c->last = eai_min_runtime_infer(&c->rt, "turn on the kitchen lights", c->out, sizeof(c->out));
}

static void bench_min_infer(uint32_t in, uint32_t hid, uint32_t out, long iters)
{
    char path[64];
    snprintf(path, sizeof(path), "eai_microbench_%u_%u_%u.eaim", in, hid, out);
    if (!write_eaim(path, in, hid, out)) {
        printf("min infer: cannot write %s, skipped\n", path);
        return;
    }

    infer_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    eai_model_manifest_t manifest;
    memset(&manifest, 0, sizeof(manifest));
    snprintf(manifest.name, sizeof(manifest.name), "microbench");

    if (eai_min_runtime_create(&ctx.rt, EAI_RUNTIME_CUSTOM) != EAI_OK ||
        eai_min_runtime_load(&ctx.rt, path, &manifest) != EAI_OK) {
        printf("min infer: cannot load %s, skipped\n", path);
        eai_min_runtime_destroy(&ctx.rt);
        remove(path);
        return;
    }

    char name[64];
    snprintf(name, sizeof(name), "min infer dense %u->%u->%u", in, hid, out);
    bench_run(name, iters, infer_step, &ctx);
    uint64_t h = fnv1a(FNV_INIT, &ctx.last, sizeof(ctx.last));
    print_checksum(fnv1a(h, ctx.out, strlen(ctx.out)));

    eai_min_runtime_destroy(&ctx.rt);
    remove(path);
}

/* ========== MQTT publish / read over loopback ========== */

#ifdef EAI_HAS_HOST_SOCKETS

/* PUBLISH, QoS 0, topic "s/t", payload "23.5" (11 bytes). */
static const char k_publish_pkt[11] = {0x30, 9, 0, 3, 's', '/', 't', '2', '3', '.', '5'};

typedef struct {
    eai_test_sock_t listen_fd;
    long            publish_count; /* > 0: send this many PUBLISH packets */
    long            received;      /* bytes received after CONNACK */
} broker_ctx_t;

/* Minimal broker: accept, read CONNECT, send CONNACK, optionally stream
 * PUBLISH packets, then count everything the client sends until it closes. */
static EAI_TEST_THREAD_RET_TYPE EAI_TEST_THREAD_CALL broker_thread(void *arg)
{
    broker_ctx_t *b = (broker_ctx_t *)arg;
    eai_test_sock_t c = eai_test_wait_accept(b->listen_fd, 5000, NULL);
    if (c == EAI_TEST_SOCK_INVALID) return EAI_TEST_THREAD_RET;

    char buf[4096];
    int n = recv(c, buf, sizeof(buf), 0);
    if (n > 0) {
        const char connack[4] = {0x20, 2, 0, 0};
        send(c, connack, sizeof(connack), 0);
        if (b->publish_count > 0) {
            size_t len = (size_t)b->publish_count * sizeof(k_publish_pkt);
            char *blob = (char *)malloc(len);
            if (blob) {
                for (long i = 0; i < b->publish_count; i++) {
                    memcpy(blob + (size_t)i * sizeof(k_publish_pkt), k_publish_pkt,
                           sizeof(k_publish_pkt));
                }
                size_t sent = 0;
                while (sent < len) {
                    int s = send(c, blob + sent, (int)(len - sent), 0);
                    if (s <= 0) break;
                    sent += (size_t)s;
                }
                free(blob);
            }
        }
        while ((n = recv(c, buf, sizeof(buf), 0)) > 0) b->received += n;
    }
    eai_test_sock_close(c);
    return EAI_TEST_THREAD_RET;
}

static int mqtt_open(broker_ctx_t *b, eai_test_thread_t *th, eai_fw_connector_t *conn)
{
    int port = 0;
    b->listen_fd = eai_test_start_loopback_listener(&port, 0);
    if (b->listen_fd == EAI_TEST_SOCK_INVALID) return 0;
    if (eai_test_thread_start(th, broker_thread, b) != 0) {
        eai_test_sock_close(b->listen_fd);
        return 0;
    }

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);
    eai_kv_t params[3] = {{"broker", "127.0.0.1"}, {"port", port_str}, {"timeout_ms", "2000"}};
    memset(conn, 0, sizeof(*conn));
    if (eai_connector_mqtt_ops.connect(conn, params, 3) != EAI_OK) {
        eai_test_thread_join(*th);
        eai_test_sock_close(b->listen_fd);
        return 0;
    }
    return 1;
}

static void mqtt_close(broker_ctx_t *b, eai_test_thread_t th, eai_fw_connector_t *conn)
{
    eai_connector_mqtt_ops.disconnect(conn);
    eai_test_thread_join(th);
    eai_test_sock_close(b->listen_fd);
}

typedef struct {
    eai_fw_connector_t *conn;
    char                buf[64];
    size_t              len;
    long                ok;
} mqtt_ctx_t;

static void mqtt_publish_step(void *ctx)
{
    static const char payload[] = "{\"temp\":23.5,\"ts\":1700000000}";
    mqtt_ctx_t *c = (mqtt_ctx_t *)ctx;
    if (eai_connector_mqtt_ops.write(c->conn, "sensors/t", payload, sizeof(payload) - 1) == EAI_OK)
        c->ok++;
}

static void mqtt_read_step(void *ctx)
{
    mqtt_ctx_t *c = (mqtt_ctx_t *)ctx;
    if (eai_connector_mqtt_ops.read(c->conn, "s/t", c->buf, sizeof(c->buf), &c->len) == EAI_OK)
        c->ok++;
}

static void bench_mqtt(void)
{
    const long pub_iters = 200, read_iters = 2000;
    broker_ctx_t b;
    eai_test_thread_t th;
    eai_fw_connector_t conn;
    mqtt_ctx_t ctx;

    memset(&b, 0, sizeof(b));
    if (!mqtt_open(&b, &th, &conn)) {
        printf("mqtt: loopback broker unavailable, skipped\n");
        return;
    }
    memset(&ctx, 0, sizeof(ctx));
    ctx.conn = &conn;
    bench_run("mqtt publish 29 B payload (loopback)", pub_iters, mqtt_publish_step, &ctx);
    mqtt_close(&b, th, &conn);
    /* Counts scale with --reps, so they are printed rather than hashed.
     * The broker sees every PUBLISH plus the DISCONNECT. */
    printf("    ok %ld/%ld, broker received %ld bytes\n", ctx.ok, (long)g_reps * pub_iters, b.received);

    memset(&b, 0, sizeof(b));
    b.publish_count = (long)g_reps * read_iters;
    if (!mqtt_open(&b, &th, &conn)) {
        printf("mqtt: loopback broker unavailable, skipped\n");
        return;
    }
    eai_test_sleep_ms(300); /* let the PUBLISH stream reach the receive buffer */
    memset(&ctx, 0, sizeof(ctx));
    ctx.conn = &conn;
    bench_run("mqtt read one 11 B PUBLISH (loopback)", read_iters, mqtt_read_step, &ctx);
    mqtt_close(&b, th, &conn);
    printf("    ok %ld/%ld\n", ctx.ok, (long)g_reps * read_iters);
    print_checksum(fnv1a(FNV_INIT, ctx.buf, ctx.len));
}

#endif /* EAI_HAS_HOST_SOCKETS */

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--reps") == 0 && i + 1 < argc) {
            char *end = NULL;
            long v = strtol(argv[++i], &end, 10);
            if (!end || *end != '\0' || v < 1 || v > BENCH_MAX_REPS) {
                fprintf(stderr, "--reps must be 1..%d\n", BENCH_MAX_REPS);
                return 2;
            }
            g_reps = (int)v;
        } else {
            fprintf(stderr, "usage: %s [--reps N]\n", argv[0]);
            return 2;
        }
    }

    /* Per-call INFO lines would be timed along with the code under test. */
    eai_log_set_level(EAI_LVL_ERROR);
    if (eai_accel_register(&eai_accel_cpu_ops) != EAI_OK) {
        fprintf(stderr, "cannot register the CPU accel backend\n");
        return 1;
    }

    printf("eAI micro-benchmarks: median of %d repetitions\n", g_reps);
    bench_matmul(16, 16, 16, 5000);
    bench_matmul(64, 64, 64, 200);
    bench_matmul(256, 256, 256, 4);
    bench_matmul(1, 768, 3072, 10);
    bench_mem_gc();
    bench_guardrails();
    bench_min_infer(16, 32, 4, 50000);
    bench_min_infer(256, 128, 10, 2000);
#ifdef EAI_HAS_HOST_SOCKETS
    bench_mqtt();
#else
    printf("mqtt: no host sockets in this build, skipped\n");
#endif
    return 0;
}
