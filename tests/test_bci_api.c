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

// strncpy(label, src, label_size - 1) leaves the buffer unterminated when the
// label is truncated, and writes nothing at all for label_size == 1. The
// caller's buffer must always come back as a NUL-terminated string.
static void test_get_intent_label_is_always_terminated(void)
{
    TEST(get_intent_label_is_always_terminated);
    eai_bci_handle_t *h = eai_bci_create("simulator", "threshold", NULL);
    if (!h) { FAIL("create failed"); return; }
    if (eai_bci_start(h) != 0) { eai_bci_destroy(h); FAIL("start failed"); return; }
    int polled = -1;
    for (int i = 0; i < 16 && polled != 0; i++) polled = eai_bci_poll(h);
    eai_bci_stop(h);
    if (polled != 0) { eai_bci_destroy(h); FAIL("no intent decoded"); return; }

    char full[64];
    if (eai_bci_get_intent(h, full, (int)sizeof(full), NULL, NULL) != 0 ||
        strlen(full) < 2) {
        eai_bci_destroy(h);
        FAIL("expected a decoded label of at least 2 chars");
        return;
    }

    char small[8];
    memset(small, 'X', sizeof(small));
    if (eai_bci_get_intent(h, small, 2, NULL, NULL) != 0 ||
        small[0] != full[0] || small[1] != '\0' || small[2] != 'X') {
        eai_bci_destroy(h);
        FAIL("truncated label must be NUL-terminated within label_size");
        return;
    }

    memset(small, 'X', sizeof(small));
    if (eai_bci_get_intent(h, small, 1, NULL, NULL) != 0 ||
        small[0] != '\0' || small[1] != 'X') {
        eai_bci_destroy(h);
        FAIL("label_size == 1 must yield an empty string");
        return;
    }
    eai_bci_destroy(h);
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
    test_get_intent_label_is_always_terminated();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
