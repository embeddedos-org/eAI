// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eai/common.h"
#include "eai_bci/eai_bci.h"
#if defined(EAI_EIPC_ENABLED) && defined(EAI_HAS_HOST_SOCKETS)
#include <stdint.h>
#include <stdlib.h>
#include "eai_bci/eipc.h"
#include "test_net_util.h"
#endif

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static void test_signal_init(void)
{
    TEST(signal_init);
    eai_bci_signal_t sig;
    eai_status_t st = eai_bci_signal_init(&sig, 4, 250);
    if (st != EAI_OK) { FAIL("init failed"); return; }
    if (sig.num_channels != 4) { FAIL("wrong channel count"); return; }
    if (sig.sample_rate_hz != 250) { FAIL("wrong sample rate"); return; }
    if (eai_bci_signal_count(&sig) != 0) { FAIL("should be empty"); return; }
    PASS();
}

static void test_signal_push_and_count(void)
{
    TEST(signal_push_and_count);
    eai_bci_signal_t sig;
    eai_bci_signal_init(&sig, 2, 250);

    eai_bci_sample_t sample = {0};
    sample.channels[0] = 1.0f;
    sample.channels[1] = 2.0f;
    sample.timestamp_us = 1000;

    for (int i = 0; i < 10; i++) {
        eai_bci_signal_push(&sig, &sample);
    }

    if (eai_bci_signal_count(&sig) != 10) { FAIL("expected count 10"); return; }
    PASS();
}

static void test_signal_ring_wrap(void)
{
    TEST(signal_ring_wrap);
    eai_bci_signal_t sig;
    eai_bci_signal_init(&sig, 1, 250);

    eai_bci_sample_t sample = {0};
    for (int i = 0; i < EAI_BCI_RING_SIZE + 50; i++) {
        sample.channels[0] = (float)i;
        eai_bci_signal_push(&sig, &sample);
    }

    if (eai_bci_signal_count(&sig) != EAI_BCI_RING_SIZE) {
        FAIL("count should be capped at ring size");
        return;
    }

    eai_bci_sample_t window[1];
    int got = eai_bci_signal_get_window(&sig, window, 1);
    if (got != 1) { FAIL("expected 1 sample in window"); return; }
    if (window[0].channels[0] != (float)(EAI_BCI_RING_SIZE + 49)) {
        FAIL("latest sample mismatch");
        return;
    }
    PASS();
}

static void test_signal_get_window(void)
{
    TEST(signal_get_window);
    eai_bci_signal_t sig;
    eai_bci_signal_init(&sig, 1, 250);

    eai_bci_sample_t sample = {0};
    for (int i = 0; i < 20; i++) {
        sample.channels[0] = (float)i;
        eai_bci_signal_push(&sig, &sample);
    }

    eai_bci_sample_t window[5];
    int got = eai_bci_signal_get_window(&sig, window, 5);
    if (got != 5) { FAIL("expected 5 samples"); return; }
    if (window[0].channels[0] != 15.0f) { FAIL("window start wrong"); return; }
    if (window[4].channels[0] != 19.0f) { FAIL("window end wrong"); return; }
    PASS();
}

static void test_band_power(void)
{
    TEST(band_power);
    eai_bci_signal_t sig;
    eai_bci_signal_init(&sig, 1, 250);

    eai_bci_sample_t sample = {0};
    for (int i = 0; i < 64; i++) {
        sample.channels[0] = 3.0f;
        eai_bci_signal_push(&sig, &sample);
    }

    float power = eai_bci_band_power(&sig, 0, 64);
    if (fabsf(power - 9.0f) > 0.01f) { FAIL("expected power ~9.0"); return; }
    PASS();
}

static void test_preprocess_init(void)
{
    TEST(preprocess_init);
    eai_bci_preprocessor_t pp;
    eai_status_t st = eai_bci_preprocess_init(&pp, 4, 250.0f, 1.0f, 50.0f, 50.0f);
    if (st != EAI_OK) { FAIL("init failed"); return; }
    if (!pp.initialized) { FAIL("not marked initialized"); return; }
    if (pp.num_channels != 4) { FAIL("wrong channel count"); return; }
    PASS();
}

/* |H(e^jw)| of a biquad at freq_hz, from its stored coefficients. */
static double biquad_gain(const eai_bci_iir_filter_t *f, double freq_hz, double fs_hz)
{
    double w  = 2.0 * 3.14159265358979323846 * freq_hz / fs_hz;
    double c1 = cos(w), s1 = sin(w), c2 = cos(2.0 * w), s2 = sin(2.0 * w);
    double nr = f->b[0] + f->b[1] * c1 + f->b[2] * c2;
    double ni = -(f->b[1] * s1 + f->b[2] * s2);
    double dr = f->a[0] + f->a[1] * c1 + f->a[2] * c2;
    double di = -(f->a[1] * s1 + f->a[2] * s2);
    return sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
}

static void test_bandpass_edges(void)
{
    /* The band-pass must be about -3 dB (gain 0.707) at low_hz and high_hz
     * and unity at the centre sqrt(low_hz * high_hz). */
    static const float bands[][3] = {
        /* sample rate, low, high */
        { 250.0f,  1.0f, 50.0f },   /* the eai_bci_config defaults */
        { 250.0f,  8.0f, 30.0f },   /* mu + beta */
        { 1000.0f, 8.0f, 30.0f },
    };
    int bad = 0;
    TEST(bandpass_edges);
    for (size_t i = 0; i < sizeof(bands) / sizeof(bands[0]); i++) {
        float fs = bands[i][0], lo = bands[i][1], hi = bands[i][2];
        eai_bci_preprocessor_t pp;
        if (eai_bci_preprocess_init(&pp, 1, fs, lo, hi, 50.0f) != EAI_OK) {
            FAIL("init failed");
            return;
        }
        double g_lo = biquad_gain(&pp.bandpass, lo, fs);
        double g_hi = biquad_gain(&pp.bandpass, hi, fs);
        double g_c  = biquad_gain(&pp.bandpass, sqrt((double)lo * hi), fs);
        int ok = fabs(g_lo - 0.7071) <= 0.02 && fabs(g_hi - 0.7071) <= 0.02 && fabs(g_c - 1.0) <= 0.01;
        printf("\n    fs=%g band %g-%g Hz: gain %.3f at %g Hz, %.3f at %g Hz, %.3f at centre%s",
               fs, lo, hi, g_lo, lo, g_hi, hi, g_c, ok ? "" : "  <- want 0.707, 0.707, 1.000");
        if (!ok) bad++;
    }
    printf("\n  %-46s", "");
    if (bad) { FAIL("band-pass edges are not at low_hz and high_hz"); return; }
    PASS();
}

static void test_preprocess_sample(void)
{
    TEST(preprocess_sample);
    eai_bci_preprocessor_t pp;
    eai_bci_preprocess_init(&pp, 2, 250.0f, 1.0f, 50.0f, 50.0f);

    eai_bci_sample_t sample = {0};
    sample.channels[0] = 100.0f;
    sample.channels[1] = 200.0f;

    eai_status_t st = eai_bci_preprocess_sample(&pp, &sample);
    if (st != EAI_OK) { FAIL("preprocess failed"); return; }
    /* After first sample through filter, output should be finite */
    if (isnan(sample.channels[0]) || isinf(sample.channels[0])) {
        FAIL("output is NaN/Inf");
        return;
    }
    PASS();
}

static void test_signal_clear(void)
{
    TEST(signal_clear);
    eai_bci_signal_t sig;
    eai_bci_signal_init(&sig, 1, 250);

    eai_bci_sample_t sample = {0};
    for (int i = 0; i < 10; i++) eai_bci_signal_push(&sig, &sample);

    eai_bci_signal_clear(&sig);
    if (eai_bci_signal_count(&sig) != 0) { FAIL("should be empty after clear"); return; }
    PASS();
}

static void test_signal_and_preprocess_guards(void)
{
    TEST(signal_and_preprocess_guards);
    eai_bci_signal_t sig;
    eai_bci_signal_init(&sig, 2, 250);
    eai_bci_sample_t sample = {0};
    sample.channels[0] = 4.0f;
    sample.channels[1] = 2.0f;
    eai_bci_signal_push(&sig, &sample);

    /* window_size <= 0 must return 0.0f without dividing by zero (NaN) */
    float p_zero = eai_bci_band_power(&sig, 0, 0);
    float p_neg  = eai_bci_band_power(&sig, 0, -5);
    if (isnan(p_zero) || p_zero != 0.0f || isnan(p_neg) || p_neg != 0.0f) {
        FAIL("band_power should return 0.0f for window_size <= 0");
        return;
    }

    /* Corrupted ring metadata must fail closed instead of OOB indexing */
    eai_bci_signal_t bad_sig = sig;
    bad_sig.count = EAI_BCI_RING_SIZE + 5;
    if (eai_bci_signal_push(&bad_sig, &sample) != EAI_ERR_INVALID ||
        eai_bci_signal_get_window(&bad_sig, &sample, 1) != 0 ||
        eai_bci_band_power(&bad_sig, 0, 1) != 0.0f) {
        FAIL("corrupted signal metadata not rejected");
        return;
    }

    /* Invalid filter/sample-rate parameters must fail without mutating pp or producing NaN */
    eai_bci_preprocessor_t pp;
    if (eai_bci_preprocess_init(&pp, 2, 250.0f, 1.0f, 50.0f, 50.0f) != EAI_OK) {
        FAIL("baseline preprocess_init failed");
        return;
    }
    if (eai_bci_preprocess_init(&pp, 2, 0.0f, 1.0f, 50.0f, 50.0f) != EAI_ERR_INVALID ||
        eai_bci_preprocess_init(&pp, 2, 250.0f, 0.0f, 50.0f, 50.0f) != EAI_ERR_INVALID ||
        eai_bci_preprocess_init(&pp, 2, 250.0f, 50.0f, 10.0f, 50.0f) != EAI_ERR_INVALID ||
        eai_bci_preprocess_init(&pp, 2, 250.0f, 1.0f, 125.0f, 50.0f) != EAI_ERR_INVALID ||
        eai_bci_preprocess_init(&pp, 2, 250.0f, 1.0f, 50.0f, 0.0f) != EAI_ERR_INVALID ||
        eai_bci_preprocess_init(&pp, 2, 250.0f, 1.0f, 50.0f, 125.0f) != EAI_ERR_INVALID ||
        eai_bci_preprocess_init(&pp, 2, NAN, 1.0f, 50.0f, 50.0f) != EAI_ERR_INVALID) {
        FAIL("invalid preprocess parameters accepted");
        return;
    }

    /* Failed re-init must not leave pp with NaN coefficients */
    if (eai_bci_preprocess_sample(&pp, &sample) != EAI_OK ||
        isnan(sample.channels[0]) || isinf(sample.channels[0])) {
        FAIL("preprocess output corrupted after failed re-init");
        return;
    }

    /* Uninitialized / out-of-range channel count preprocessor must be rejected */
    eai_bci_preprocessor_t bad_pp = pp;
    bad_pp.num_channels = EAI_BCI_MAX_CHANNELS + 1;
    if (eai_bci_preprocess_sample(&bad_pp, &sample) != EAI_ERR_INVALID) {
        FAIL("oversized preprocessor channel count not rejected");
        return;
    }
    PASS();
}

#if defined(EAI_EIPC_ENABLED) && defined(EAI_HAS_HOST_SOCKETS)
/* Append one EIPC BCI frame: type, version 1, host-order uint16 length, payload. */
static size_t eipc_encode_frame(uint8_t *out, uint8_t type, const void *payload, uint16_t len)
{
    out[0] = type;
    out[1] = 1;
    memcpy(out + 2, &len, sizeof(len));
    memcpy(out + 4, payload, len);
    return 4u + len;
}

/* The bytes a loopback peer receives must be exactly header + payload for an
 * intent, a small signal frame and one too big for the single-send buffer. */
static void test_eipc_wire_bytes(void)
{
    TEST(eipc_wire_bytes);
    int port = 0;
    eai_test_sock_t lfd = eai_test_start_loopback_listener(&port, 2000);
    if (lfd == EAI_TEST_SOCK_INVALID) { FAIL("listener"); return; }

    char endpoint[64];
    snprintf(endpoint, sizeof(endpoint), "127.0.0.1:%d", port);
    eai_bci_eipc_t eipc;
    if (eai_bci_eipc_init(&eipc, endpoint) != EAI_OK || !eipc.connected) {
        eai_test_sock_close(lfd);
        FAIL("eipc connect");
        return;
    }
    eai_test_sock_t peer = eai_test_wait_accept(lfd, 2000, NULL);
    if (peer == EAI_TEST_SOCK_INVALID) {
        eai_bci_eipc_shutdown(&eipc);
        eai_test_sock_close(lfd);
        FAIL("accept");
        return;
    }

    static eai_bci_sample_t small[4], big[40];
    for (size_t i = 0; i < sizeof(small); i++) ((uint8_t *)small)[i] = (uint8_t)(i * 13 + 1);
    for (size_t i = 0; i < sizeof(big); i++) ((uint8_t *)big)[i] = (uint8_t)(i * 7 + 3);
    eai_bci_intent_t intent;
    memset(&intent, 0, sizeof(intent));
    intent.class_id = 3;
    intent.confidence = 0.5f;
    strcpy(intent.label, "left");

    int ok = eai_bci_eipc_send_intent(&eipc, &intent) == EAI_OK &&
             eai_bci_eipc_stream_signal(&eipc, small, 4) == EAI_OK &&
             eai_bci_eipc_stream_signal(&eipc, big, 40) == EAI_OK;
    eai_bci_eipc_shutdown(&eipc);

    static uint8_t got[4096], want[4096];
    size_t got_len = 0;
    for (;;) {
        int n = recv(peer, (char *)got + got_len, (int)(sizeof(got) - got_len), 0);
        if (n <= 0) break;
        got_len += (size_t)n;
        if (got_len == sizeof(got)) break;
    }
    eai_test_sock_close(peer);
    eai_test_sock_close(lfd);

    static const char json[] = "{\"class\":3,\"label\":\"left\",\"confidence\":0.500}";
    size_t n = eipc_encode_frame(want, 0x01, json, (uint16_t)(sizeof(json) - 1));
    n += eipc_encode_frame(want + n, 0x02, small, (uint16_t)sizeof(small));
    n += eipc_encode_frame(want + n, 0x02, big, (uint16_t)sizeof(big));

    if (!ok) FAIL("send failed");
    else if (got_len != n || memcmp(got, want, n) != 0) FAIL("bytes on the wire differ");
    else PASS();
}
#endif

int main(void)
{
    printf("=== EAI BCI Signal Tests ===\n");

    test_signal_init();
    test_signal_push_and_count();
    test_signal_ring_wrap();
    test_signal_get_window();
    test_band_power();
    test_preprocess_init();
    test_bandpass_edges();
    test_preprocess_sample();
    test_signal_clear();
    test_signal_and_preprocess_guards();
#if defined(EAI_EIPC_ENABLED) && defined(EAI_HAS_HOST_SOCKETS)
    test_eipc_wire_bytes();
#endif

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
