// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "eai/common.h"
#include "eai_bci/eai_bci.h"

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

/* Window copy and band power over a wrapped ring, for windows that end
 * before, at and after the physical end of the buffer, must match a plain
 * oldest-first modulo walk: same samples, and the same float sum (same
 * summation order) bit for bit. */
static void test_ring_window_and_power_wrapped(void)
{
    TEST(ring_window_and_power_wrapped);
    static eai_bci_signal_t sig;
    eai_bci_signal_init(&sig, 3, 250);

    eai_bci_sample_t sample;
    memset(&sample, 0, sizeof(sample));
    uint32_t x = 2463534242u;
    const int pushed = EAI_BCI_RING_SIZE + 44;   /* head ends at 44 */
    for (int i = 0; i < pushed; i++) {
        for (int c = 0; c < 3; c++) {
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            sample.channels[c] = (float)(x & 0xFFFFF) / 1000.0f - 500.0f;
        }
        sample.timestamp_us = (uint64_t)i;
        sample.quality = (uint8_t)i;
        eai_bci_signal_push(&sig, &sample);
    }

    static const int sizes[] = {1, 16, 44, 45, 100, EAI_BCI_RING_SIZE - 44,
                                EAI_BCI_RING_SIZE - 43, EAI_BCI_RING_SIZE,
                                EAI_BCI_RING_SIZE + 10};
    static eai_bci_sample_t window[EAI_BCI_RING_SIZE];
    for (size_t k = 0; k < sizeof(sizes) / sizeof(sizes[0]); k++) {
        int want_n = sizes[k] < EAI_BCI_RING_SIZE ? sizes[k] : EAI_BCI_RING_SIZE;
        int start = (sig.head - want_n + EAI_BCI_RING_SIZE) % EAI_BCI_RING_SIZE;
        int got = eai_bci_signal_get_window(&sig, window, sizes[k]);
        if (got != want_n) { FAIL("window length"); return; }
        for (int i = 0; i < got; i++) {
            const eai_bci_sample_t *ref = &sig.samples[(start + i) % EAI_BCI_RING_SIZE];
            if (memcmp(window[i].channels, ref->channels, sizeof(ref->channels)) != 0 ||
                window[i].timestamp_us != ref->timestamp_us ||
                window[i].quality != ref->quality) {
                FAIL("window sample differs");
                return;
            }
        }
        for (int c = 0; c < 3; c++) {
            float sum_sq = 0.0f;
            for (int i = 0; i < want_n; i++) {
                float v = sig.samples[(start + i) % EAI_BCI_RING_SIZE].channels[c];
                sum_sq += v * v;
            }
            float want = sum_sq / (float)want_n;
            float power = eai_bci_band_power(&sig, c, sizes[k]);
            if (memcmp(&want, &power, sizeof(float)) != 0) {
                FAIL("band power differs");
                return;
            }
        }
    }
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

int main(void)
{
    printf("=== EAI BCI Signal Tests ===\n");

    test_signal_init();
    test_signal_push_and_count();
    test_signal_ring_wrap();
    test_signal_get_window();
    test_band_power();
    test_ring_window_and_power_wrapped();
    test_preprocess_init();
    test_bandpass_edges();
    test_preprocess_sample();
    test_signal_clear();
    test_signal_and_preprocess_guards();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
