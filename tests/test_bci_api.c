// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
//
// eai_bci_create() backend selection. The handle is opaque, so these tests
// check the observable contract: a name the build can satisfy creates a
// handle, and a name it cannot is refused rather than quietly served with a
// default backend.

#include <stdio.h>
#include <string.h>
#include "eai/common.h"
#include "eai_bci/api.h"
#include "eai_bci/eai_bci.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static void test_default_device_is_the_simulator(void)
{
    TEST(default_device_is_the_simulator);
    eai_bci_handle_t *h = eai_bci_create(NULL, NULL, NULL);
    if (!h) { FAIL("NULL names should select the defaults"); return; }
    eai_bci_destroy(h);
    PASS();
}

static void test_named_simulator_is_accepted(void)
{
    TEST(named_simulator_is_accepted);
    eai_bci_handle_t *h = eai_bci_create("simulator", "threshold", "log");
    if (!h) { FAIL("the simulator is always built in"); return; }
    eai_bci_destroy(h);
    PASS();
}

// The regression this file exists for: eai_bci_create used to (void) its
// device_name and always install eai_bci_device_simulator_ops, so a caller
// asking for a headset received fabricated simulator data that looked real.
static void test_unknown_device_is_refused(void)
{
    TEST(unknown_device_is_refused);
    eai_bci_handle_t *h = eai_bci_create("no-such-device", "threshold", "log");
    if (h) {
        eai_bci_destroy(h);
        FAIL("an unknown device name must not fall back to the simulator");
        return;
    }
    PASS();
}

static void test_unknown_decoder_is_refused(void)
{
    TEST(unknown_decoder_is_refused);
    eai_bci_handle_t *h = eai_bci_create("simulator", "no-such-decoder", "log");
    if (h) { eai_bci_destroy(h); FAIL("unknown decoder must be refused"); return; }
    PASS();
}

static void test_unknown_output_is_refused(void)
{
    TEST(unknown_output_is_refused);
    eai_bci_handle_t *h = eai_bci_create("simulator", "threshold", "no-such-output");
    if (h) { eai_bci_destroy(h); FAIL("unknown output must be refused"); return; }
    PASS();
}

static void test_known_alternate_decoder_is_accepted(void)
{
    TEST(known_alternate_decoder_is_accepted);
    eai_bci_handle_t *h = eai_bci_create("simulator", "snn", "gpio");
    if (!h) { FAIL("snn/gpio are built in and must be selectable"); return; }
    eai_bci_destroy(h);
    PASS();
}

// A device whose backend is compiled out is as unavailable as one that does
// not exist, and must be refused for the same reason. When the backend IS
// compiled in the name must be accepted, which is what proves the name is
// read rather than ignored.
static void test_optional_device_matches_its_build_flag(void)
{
    TEST(optional_device_matches_its_build_flag);
    eai_bci_handle_t *h = eai_bci_create("openbci", "threshold", "log");
#ifdef EAI_BCI_OPENBCI_ENABLED
    if (!h) { FAIL("openbci is enabled in this build and must be selectable"); return; }
    eai_bci_handle_t *h2 = eai_bci_create("openbci", "threshold", "log");
    if (!h2 || h2 == h) {
        if (h2) eai_bci_destroy(h2);
        eai_bci_destroy(h);
        FAIL("second openbci handle should succeed independently");
        return;
    }
    eai_bci_destroy(h2);
    if (eai_bci_get_channel_count(h) != 8 || eai_bci_get_sample_rate(h) != 250) {
        eai_bci_destroy(h);
        FAIL("destroying second openbci handle corrupted first handle");
        return;
    }
    eai_bci_destroy(h);
#else
    if (h) {
        eai_bci_destroy(h);
        FAIL("openbci is not in this build; it must not yield a simulator");
        return;
    }
#endif
    PASS();
}

// emotiv_read and muse_read memset the caller's buffer and return EAI_OK with
// a non-zero samples_read. Serving those under a hardware name is the failure
// this API change exists to end, so the names stay unavailable even when the
// adapters are compiled in.
static void test_acquisition_stubs_are_not_selectable(void)
{
    TEST(acquisition_stubs_are_not_selectable);
    const char *stubs[] = { "emotiv", "muse" };
    for (unsigned i = 0; i < sizeof(stubs) / sizeof(stubs[0]); i++) {
        eai_bci_handle_t *h = eai_bci_create(stubs[i], "threshold", "log");
        if (h) {
            eai_bci_destroy(h);
            FAIL("an acquisition stub must not be selectable by name");
            return;
        }
    }
    PASS();
}

// EAI_BCI_TINYML defines EAI_BCI_TINYML_ENABLED, but no source defines
// eai_bci_decoder_tinyml_ops. The name must resolve to NULL rather than be
// referenced, or the link fails for every caller under that flag.
static void test_tinyml_decoder_is_unavailable(void)
{
    TEST(tinyml_decoder_is_unavailable);
    eai_bci_handle_t *h = eai_bci_create("simulator", "tinyml", "log");
    if (h) { eai_bci_destroy(h); FAIL("tinyml has no implementation to select"); return; }
    PASS();
}

static void test_a_created_handle_still_runs(void)
{
    TEST(a_created_handle_still_runs);
    eai_bci_handle_t *h = eai_bci_create("simulator", "threshold", "log");
    if (!h) { FAIL("create failed"); return; }
    if (eai_bci_start(h) != 0) { eai_bci_destroy(h); FAIL("start failed"); return; }
    if (eai_bci_get_channel_count(h) <= 0) {
        eai_bci_stop(h); eai_bci_destroy(h);
        FAIL("no channels"); return;
    }
    eai_bci_stop(h);
    eai_bci_destroy(h);
    PASS();
}

/* Run a handle for `steps` pipeline steps, then rebuild the same ring with a
 * separately driven pipeline (the simulator restarts from the same seed) and
 * check that eai_bci_get_signal returns the newest samples, oldest first,
 * channel-major per sample, for a range of sizes. */
static int get_signal_matches_ring(int steps)
{
    static const int sizes[][2] = {
        {256, 4}, {300, 4}, {100, 4}, {100, 2}, {1, 3}, {17, 8},
        {40, 1}, {0, 4}, {-3, 4}, {50, 0}, {50, -2},
    };
    enum { NSIZES = sizeof(sizes) / sizeof(sizes[0]),
           BUF_LEN = EAI_BCI_RING_SIZE * EAI_BCI_MAX_CHANNELS + 8 };
    const float sentinel = -12345.0f;
    int results[NSIZES];
    static float results_buf[NSIZES][BUF_LEN];

    eai_bci_handle_t *h = eai_bci_create("simulator", "threshold", NULL);
    if (!h || eai_bci_start(h) != 0) { if (h) eai_bci_destroy(h); return 0; }
    for (int i = 0; i < steps; i++) {
        if (eai_bci_poll(h) != 0) { eai_bci_destroy(h); return 0; }
    }
    int nch = eai_bci_get_channel_count(h);
    for (int k = 0; k < NSIZES; k++) {
        for (int i = 0; i < BUF_LEN; i++) results_buf[k][i] = sentinel;
        results[k] = -99;
        if (eai_bci_get_signal(h, results_buf[k], sizes[k][0], sizes[k][1], &results[k]) != 0) {
            eai_bci_destroy(h);
            return 0;
        }
    }
    eai_bci_stop(h);
    eai_bci_destroy(h);

    eai_bci_device_t dev;
    eai_bci_decoder_t dec;
    eai_bci_pipeline_t pipe;
    if (eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, NULL, 0) != EAI_OK ||
        eai_bci_decoder_init(&dec, &eai_bci_decoder_threshold_ops, NULL, 0) != EAI_OK ||
        eai_bci_pipeline_init(&pipe, &dev, &dec, NULL, 1.0f, 50.0f, 50.0f) != EAI_OK ||
        eai_bci_pipeline_start(&pipe) != EAI_OK)
        return 0;
    for (int i = 0; i < steps; i++) {
        if (eai_bci_pipeline_step(&pipe) != EAI_OK) return 0;
    }
    static eai_bci_sample_t ring[EAI_BCI_RING_SIZE];
    int filled = pipe.signal_buf.count;
    /* Oldest-first copy of the ring, read by index from the public struct. */
    for (int i = 0; i < filled; i++)
        ring[i] = pipe.signal_buf.samples[(pipe.signal_buf.head - filled + i + EAI_BCI_RING_SIZE) %
                                          EAI_BCI_RING_SIZE];
    eai_bci_pipeline_shutdown(&pipe);

    for (int k = 0; k < NSIZES; k++) {
        int want_n = sizes[k][0] <= 0 ? 0 : (sizes[k][0] < filled ? sizes[k][0] : filled);
        int ch = sizes[k][1] < nch ? sizes[k][1] : nch;
        if (results[k] != want_n) return 0;
        int written = ch > 0 ? want_n * ch : 0;
        for (int s = 0; s < want_n && ch > 0; s++) {
            for (int c = 0; c < ch; c++) {
                float want = ring[filled - want_n + s].channels[c];
                if (memcmp(&want, &results_buf[k][s * ch + c], sizeof(float)) != 0) return 0;
            }
        }
        for (int i = written; i < BUF_LEN; i++) {
            if (results_buf[k][i] != sentinel) return 0;
        }
    }
    return 1;
}

static void test_get_signal_wrapped_ring(void)
{
    TEST(get_signal_wrapped_ring);
    /* 2 steps = 32 samples (partial ring); 20 steps = 320 samples, so the
     * ring has wrapped and head sits mid-buffer. */
    if (!get_signal_matches_ring(2)) { FAIL("partial ring mismatch"); return; }
    if (!get_signal_matches_ring(20)) { FAIL("wrapped ring mismatch"); return; }
    PASS();
}

int main(void)
{
    printf("=== EAI BCI C API Tests ===\n");

    test_default_device_is_the_simulator();
    test_named_simulator_is_accepted();
    test_unknown_device_is_refused();
    test_unknown_decoder_is_refused();
    test_unknown_output_is_refused();
    test_known_alternate_decoder_is_accepted();
    test_optional_device_matches_its_build_flag();
    test_acquisition_stubs_are_not_selectable();
    test_tinyml_decoder_is_unavailable();
    test_a_created_handle_still_runs();
    test_get_signal_wrapped_ring();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
