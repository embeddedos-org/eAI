// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eai/common.h"
#include "eai_bci/eai_bci.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static int observer_call_count = 0;
static eai_bci_intent_t last_observed_intent;

static void test_observer(const eai_bci_intent_t *intent, void *user_data)
{
    (void)user_data;
    observer_call_count++;
    last_observed_intent = *intent;
}

static void test_pipeline_init(void)
{
    TEST(pipeline_init);
    eai_bci_device_t dev;
    eai_bci_decoder_t dec;
    eai_bci_output_t out;
    eai_bci_pipeline_t pipe;

    eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, NULL, 0);
    eai_bci_decoder_init(&dec, &eai_bci_decoder_threshold_ops, NULL, 0);
    eai_bci_output_init(&out, &eai_bci_output_log_ops, NULL, 0);

    eai_status_t st = eai_bci_pipeline_init(&pipe, &dev, &dec, &out, 1.0f, 50.0f, 50.0f);
    if (st != EAI_OK) { FAIL("pipeline init failed"); return; }
    if (pipe.running) { eai_bci_pipeline_shutdown(&pipe); FAIL("should not be running"); return; }

    eai_bci_pipeline_shutdown(&pipe);
    PASS();
}

static void test_pipeline_start_stop(void)
{
    TEST(pipeline_start_stop);
    eai_bci_device_t dev;
    eai_bci_decoder_t dec;
    eai_bci_output_t out;
    eai_bci_pipeline_t pipe;

    eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, NULL, 0);
    eai_bci_decoder_init(&dec, &eai_bci_decoder_threshold_ops, NULL, 0);
    eai_bci_output_init(&out, &eai_bci_output_log_ops, NULL, 0);
    eai_bci_pipeline_init(&pipe, &dev, &dec, &out, 1.0f, 50.0f, 50.0f);

    eai_status_t st = eai_bci_pipeline_start(&pipe);
    if (st != EAI_OK) { eai_bci_pipeline_shutdown(&pipe); FAIL("start failed"); return; }
    if (!pipe.running) { eai_bci_pipeline_shutdown(&pipe); FAIL("should be running"); return; }

    st = eai_bci_pipeline_stop(&pipe);
    if (st != EAI_OK) { eai_bci_pipeline_shutdown(&pipe); FAIL("stop failed"); return; }
    if (pipe.running) { eai_bci_pipeline_shutdown(&pipe); FAIL("should not be running"); return; }

    eai_bci_pipeline_shutdown(&pipe);
    PASS();
}

static void test_pipeline_step(void)
{
    TEST(pipeline_step);
    eai_bci_device_t dev;
    eai_bci_decoder_t dec;
    eai_bci_output_t out;
    eai_bci_pipeline_t pipe;

    eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, NULL, 0);
    eai_bci_decoder_init(&dec, &eai_bci_decoder_threshold_ops, NULL, 0);
    eai_bci_output_init(&out, &eai_bci_output_log_ops, NULL, 0);
    eai_bci_pipeline_init(&pipe, &dev, &dec, &out, 1.0f, 50.0f, 50.0f);
    eai_bci_pipeline_start(&pipe);

    /* Run several pipeline steps */
    for (int i = 0; i < 10; i++) {
        eai_status_t st = eai_bci_pipeline_step(&pipe);
        if (st != EAI_OK) { eai_bci_pipeline_shutdown(&pipe); FAIL("step failed"); return; }
    }

    if (pipe.samples_processed == 0) { eai_bci_pipeline_shutdown(&pipe); FAIL("no samples processed"); return; }
    if (pipe.intents_decoded == 0) { eai_bci_pipeline_shutdown(&pipe); FAIL("no intents decoded"); return; }

    const eai_bci_intent_t *intent = eai_bci_pipeline_last_intent(&pipe);
    if (!intent) { eai_bci_pipeline_shutdown(&pipe); FAIL("no last intent"); return; }
    if (intent->label[0] == '\0') { eai_bci_pipeline_shutdown(&pipe); FAIL("empty intent label"); return; }

    eai_bci_pipeline_shutdown(&pipe);
    PASS();
}

static void test_pipeline_observer(void)
{
    TEST(pipeline_observer);
    eai_bci_device_t dev;
    eai_bci_decoder_t dec;
    eai_bci_output_t out;
    eai_bci_pipeline_t pipe;

    eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, NULL, 0);
    eai_bci_decoder_init(&dec, &eai_bci_decoder_threshold_ops, NULL, 0);
    eai_bci_output_init(&out, &eai_bci_output_log_ops, NULL, 0);
    eai_bci_pipeline_init(&pipe, &dev, &dec, &out, 1.0f, 50.0f, 50.0f);

    observer_call_count = 0;
    eai_bci_pipeline_set_observer(&pipe, test_observer, NULL);

    eai_bci_pipeline_start(&pipe);
    for (int i = 0; i < 5; i++) {
        eai_bci_pipeline_step(&pipe);
    }

    if (observer_call_count != 5) { eai_bci_pipeline_shutdown(&pipe); FAIL("observer not called 5 times"); return; }
    if (last_observed_intent.label[0] == '\0') { eai_bci_pipeline_shutdown(&pipe); FAIL("observer got empty intent"); return; }

    eai_bci_pipeline_shutdown(&pipe);
    PASS();
}

static void test_pipeline_no_output(void)
{
    TEST(pipeline_no_output);
    eai_bci_device_t dev;
    eai_bci_decoder_t dec;
    eai_bci_pipeline_t pipe;

    eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, NULL, 0);
    eai_bci_decoder_init(&dec, &eai_bci_decoder_threshold_ops, NULL, 0);
    eai_bci_pipeline_init(&pipe, &dev, &dec, NULL, 1.0f, 50.0f, 50.0f);

    eai_bci_pipeline_start(&pipe);
    eai_status_t st = eai_bci_pipeline_step(&pipe);
    if (st != EAI_OK) { eai_bci_pipeline_shutdown(&pipe); FAIL("step without output should succeed"); return; }

    eai_bci_pipeline_shutdown(&pipe);
    PASS();
}

static void test_pipeline_end_to_end(void)
{
    TEST(pipeline_end_to_end);
    eai_bci_device_t dev;
    eai_bci_decoder_t dec;
    eai_bci_output_t out;
    eai_bci_pipeline_t pipe;

    /* Motor imagery paradigm */
    eai_kv_t params[] = {{"paradigm", "1"}, {"channels", "4"}};
    eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, params, 2);
    eai_bci_decoder_init(&dec, &eai_bci_decoder_threshold_ops, NULL, 0);
    eai_bci_output_init(&out, &eai_bci_output_log_ops, NULL, 0);
    eai_bci_pipeline_init(&pipe, &dev, &dec, &out, 1.0f, 50.0f, 50.0f);

    eai_bci_pipeline_start(&pipe);

    /* Run enough steps for stable classification */
    for (int i = 0; i < 20; i++) {
        eai_bci_pipeline_step(&pipe);
    }

    const eai_bci_intent_t *intent = eai_bci_pipeline_last_intent(&pipe);
    if (!intent) { FAIL("no intent after 20 steps"); return; }
    if (intent->confidence < 0.0f || intent->confidence > 1.0f) {
        FAIL("confidence out of range");
        return;
    }
    if (intent->class_id >= EAI_BCI_MAX_CLASSES) {
        FAIL("class_id out of range");
        return;
    }

    eai_bci_pipeline_shutdown(&pipe);
    PASS();
}

static void test_threshold_decoder(void)
{
    TEST(threshold_decoder);
    eai_bci_decoder_t dec;
    eai_status_t st = eai_bci_decoder_init(&dec, &eai_bci_decoder_threshold_ops, NULL, 0);
    if (st != EAI_OK) { FAIL("decoder init failed"); return; }
    if (!dec.initialized) { FAIL("not initialized"); return; }

    /* Create signal with known power */
    eai_bci_signal_t sig;
    eai_bci_signal_init(&sig, 2, 250);
    eai_bci_sample_t sample = {0};
    for (int i = 0; i < 64; i++) {
        sample.channels[0] = 2.0f;
        sample.channels[1] = 2.0f;
        eai_bci_signal_push(&sig, &sample);
    }

    eai_bci_intent_t intent;
    st = eai_bci_decoder_decode(&dec, &sig, &intent);
    if (st != EAI_OK) { FAIL("decode failed"); return; }
    if (intent.label[0] == '\0') { FAIL("empty label"); return; }

    eai_bci_decoder_shutdown(&dec);
    PASS();
}

static void test_threshold_decoder_isolation_and_validation(void)
{
    TEST(threshold_decoder_isolation);
    eai_kv_t params_a[] = {
        { "num_classes", "8" },
        { "window_size", "64" },
        { "channel", "3" },
    };
    eai_kv_t params_b[] = {
        { "num_classes", "2" },
    };
    eai_bci_decoder_t dec_a, dec_b;
    if (eai_bci_decoder_init(&dec_a, &eai_bci_decoder_threshold_ops, params_a, 3) != EAI_OK ||
        eai_bci_decoder_init(&dec_b, &eai_bci_decoder_threshold_ops, params_b, 1) != EAI_OK) {
        FAIL("threshold init failed");
        return;
    }
    if (dec_a.ctx == dec_b.ctx) {
        eai_bci_decoder_shutdown(&dec_a);
        eai_bci_decoder_shutdown(&dec_b);
        FAIL("two threshold decoders share the same context");
        return;
    }

    eai_bci_decoder_shutdown(&dec_b);

    eai_bci_signal_t sig;
    eai_bci_signal_init(&sig, 4, 250);
    eai_bci_sample_t sample = {0};
    for (int i = 0; i < 64; i++) {
        for (int c = 0; c < 4; c++) sample.channels[c] = 10.0f;
        eai_bci_signal_push(&sig, &sample);
    }

    eai_bci_intent_t intent;
    eai_status_t st = eai_bci_decoder_decode(&dec_a, &sig, &intent);
    eai_status_t rst_ok = eai_bci_decoder_reset(&dec_a);
    eai_bci_decoder_shutdown(&dec_a);
    /* Power ~100 matches class 5 ("mental_math"); proves dec_b did not reset num_classes to 2 */
    if (st != EAI_OK || rst_ok != EAI_OK || intent.class_id < 2 ||
        eai_bci_decoder_reset(&dec_a) != EAI_ERR_INVALID) {
        FAIL("dec_a configuration was clobbered or freed by dec_b");
        return;
    }

    eai_bci_decoder_t bad;
    memset(&bad, 0, sizeof(bad));
    eai_kv_t bad_cls = { "num_classes", "0" };
    eai_kv_t bad_win = { "window_size", "0" };
    eai_kv_t bad_ch  = { "channel", "-1" };
    eai_kv_t bad_txt = { "num_classes", "abc" };
    if (eai_bci_decoder_init(&bad, &eai_bci_decoder_threshold_ops, NULL, 1) != EAI_ERR_INVALID ||
        eai_bci_decoder_init(&bad, &eai_bci_decoder_threshold_ops, &bad_cls, -1) != EAI_ERR_INVALID ||
        eai_bci_decoder_init(&bad, &eai_bci_decoder_threshold_ops, &bad_cls, 1) != EAI_ERR_INVALID ||
        eai_bci_decoder_init(&bad, &eai_bci_decoder_threshold_ops, &bad_win, 1) != EAI_ERR_INVALID ||
        eai_bci_decoder_init(&bad, &eai_bci_decoder_threshold_ops, &bad_ch, 1) != EAI_ERR_INVALID ||
        eai_bci_decoder_init(&bad, &eai_bci_decoder_threshold_ops, &bad_txt, 1) != EAI_ERR_INVALID) {
        FAIL("invalid threshold params were not rejected");
        return;
    }

    PASS();
}

static void test_snn_decoder_isolation_and_validation(void)
{
    TEST(snn_decoder_isolation);
    eai_kv_t params_a[] = { { "hidden", "24" }, { "classes", "6" } };
    eai_kv_t params_b[] = { { "hidden", "4" },  { "classes", "2" } };
    eai_bci_decoder_t snn_a, snn_b;

    if (eai_bci_decoder_init(&snn_a, &eai_bci_decoder_snn_ops, params_a, 2) != EAI_OK ||
        eai_bci_decoder_init(&snn_b, &eai_bci_decoder_snn_ops, params_b, 2) != EAI_OK) {
        FAIL("snn init failed");
        return;
    }
    if (snn_a.ctx == snn_b.ctx) {
        eai_bci_decoder_shutdown(&snn_a);
        eai_bci_decoder_shutdown(&snn_b);
        FAIL("two SNN decoders share the same context");
        return;
    }

    eai_bci_decoder_shutdown(&snn_b);

    eai_bci_signal_t sig;
    eai_bci_signal_init(&sig, 4, 250);
    eai_bci_sample_t sample = {0};
    for (int i = 0; i < 32; i++) {
        sample.channels[0] = 5.0f;
        eai_bci_signal_push(&sig, &sample);
    }

    eai_bci_intent_t intent;
    eai_status_t st = eai_bci_decoder_decode(&snn_a, &sig, &intent);
    eai_status_t rst = eai_bci_decoder_reset(&snn_a);
    eai_bci_decoder_shutdown(&snn_a);
    if (st != EAI_OK || rst != EAI_OK || intent.class_id >= 6) {
        FAIL("snn_a failed after snn_b shutdown");
        return;
    }

    eai_bci_decoder_t bad;
    memset(&bad, 0, sizeof(bad));
    eai_kv_t bad_hid_zero = { "hidden", "0" };
    eai_kv_t bad_hid_max  = { "hidden", "99" };
    eai_kv_t bad_cls_zero = { "classes", "0" };
    eai_kv_t bad_cls_txt  = { "classes", "bad" };
    if (eai_bci_decoder_init(&bad, &eai_bci_decoder_snn_ops, NULL, 1) != EAI_ERR_INVALID ||
        eai_bci_decoder_init(&bad, &eai_bci_decoder_snn_ops, &bad_hid_zero, 1) != EAI_ERR_INVALID ||
        eai_bci_decoder_init(&bad, &eai_bci_decoder_snn_ops, &bad_hid_max, 1) != EAI_ERR_INVALID ||
        eai_bci_decoder_init(&bad, &eai_bci_decoder_snn_ops, &bad_cls_zero, 1) != EAI_ERR_INVALID ||
        eai_bci_decoder_init(&bad, &eai_bci_decoder_snn_ops, &bad_cls_txt, 1) != EAI_ERR_INVALID) {
        FAIL("invalid SNN params were not rejected");
        return;
    }

    PASS();
}

static void test_snn_decoder_reference_outputs(void)
{
    TEST(snn_decoder_reference_outputs);
    /* Pins the decode outputs for a varied input sequence. With the built-in
     * weights the output layer does not reach threshold within one decode
     * window, so every intent is "rest" with confidence 0; the label,
     * class, confidence bits and timestamp must stay exactly that. */
    static const char *hidden[] = { "1", "4", "16", "32" };
    uint32_t seed = 1u;
    for (int hi = 0; hi < 4; hi++) {
        eai_kv_t params[] = { { "hidden", hidden[hi] }, { "classes", "8" } };
        eai_bci_decoder_t dec;
        if (eai_bci_decoder_init(&dec, &eai_bci_decoder_snn_ops, params, 2) != EAI_OK) {
            FAIL("snn init failed");
            return;
        }
        for (int k = 0; k < 200; k++) {
            int nch = 1 + k % 8;
            int n = 4 + k % 60;
            eai_bci_signal_t sig;
            eai_bci_signal_init(&sig, (uint8_t)nch, 250);
            eai_bci_sample_t sample = {0};
            for (int i = 0; i < n; i++) {
                for (int ch = 0; ch < nch; ch++) {
                    seed = seed * 1664525u + 1013904223u;
                    sample.channels[ch] = (float)(seed >> 8) / 16777216.0f * 2000.0f - 1000.0f;
                }
                sample.timestamp_us = (uint64_t)(k * 1000 + i);
                eai_bci_signal_push(&sig, &sample);
            }
            eai_bci_intent_t intent;
            memset(&intent, 0xAA, sizeof(intent));
            float zero = 0.0f;
            if (eai_bci_decoder_decode(&dec, &sig, &intent) != EAI_OK ||
                strcmp(intent.label, "rest") != 0 || intent.class_id != 0 ||
                memcmp(&intent.confidence, &zero, sizeof(zero)) != 0 ||
                intent.timestamp_us != (uint64_t)(k * 1000 + n - 1)) {
                eai_bci_decoder_shutdown(&dec);
                FAIL("snn decode output differs from reference");
                return;
            }
            if (k % 50 == 49) eai_bci_decoder_reset(&dec);
        }
        eai_bci_decoder_shutdown(&dec);
    }
    PASS();
}

static void test_gpio_output_isolation_and_validation(void)
{
    TEST(gpio_output_isolation);
    eai_kv_t params_a[] = { { "num_pins", "6" }, { "gpio_0", "25" }, { "gpio_5", "26" } };
    eai_kv_t params_b[] = { { "num_pins", "2" }, { "gpio_0", "4" } };
    eai_bci_output_t out_a, out_b;

    if (eai_bci_output_init(&out_a, &eai_bci_output_gpio_ops, params_a, 3) != EAI_OK ||
        eai_bci_output_init(&out_b, &eai_bci_output_gpio_ops, params_b, 2) != EAI_OK) {
        FAIL("gpio init failed");
        return;
    }
    if (out_a.ctx == out_b.ctx) {
        eai_bci_output_shutdown(&out_a);
        eai_bci_output_shutdown(&out_b);
        FAIL("two GPIO outputs share the same context");
        return;
    }

    eai_bci_output_shutdown(&out_b);

    eai_bci_intent_t intent;
    memset(&intent, 0, sizeof(intent));
    intent.class_id = 5;
    strncpy(intent.label, "mental_math", sizeof(intent.label) - 1);
    eai_status_t st_ok  = eai_bci_output_execute(&out_a, &intent);
    intent.class_id = 6;
    eai_status_t st_oob = eai_bci_output_execute(&out_a, &intent);
    eai_bci_output_shutdown(&out_a);

    if (st_ok != EAI_OK || st_oob != EAI_ERR_INVALID) {
        FAIL("out_a num_pins was clobbered or freed by out_b");
        return;
    }

    eai_bci_output_t bad;
    memset(&bad, 0, sizeof(bad));
    eai_kv_t bad_pins = { "num_pins", "0" };
    eai_kv_t bad_pin  = { "gpio_0", "-1" };
    eai_kv_t bad_idx  = { "gpio_9", "12" };
    if (eai_bci_output_init(&bad, &eai_bci_output_gpio_ops, NULL, 1) != EAI_ERR_INVALID ||
        eai_bci_output_init(&bad, &eai_bci_output_gpio_ops, &bad_pins, 1) != EAI_ERR_INVALID ||
        eai_bci_output_init(&bad, &eai_bci_output_gpio_ops, &bad_pin, 1) != EAI_ERR_INVALID ||
        eai_bci_output_init(&bad, &eai_bci_output_gpio_ops, &bad_idx, 1) != EAI_ERR_INVALID) {
        FAIL("invalid GPIO params were not rejected");
        return;
    }

    PASS();
}

static eai_status_t stub_dev_init(eai_bci_device_t *dev, const eai_kv_t *params, int n)
{
    (void)params; (void)n;
    dev->num_channels = 2;
    dev->sample_rate_hz = 250;
    return EAI_OK;
}
static eai_status_t stub_dev_noop(eai_bci_device_t *dev) { (void)dev; return EAI_OK; }
static void         stub_dev_shutdown(eai_bci_device_t *dev) { (void)dev; }
static eai_status_t stub_dev_read_oob(eai_bci_device_t *dev, eai_bci_sample_t *out,
                                      int max_samples, int *samples_read)
{
    (void)dev; (void)out;
    *samples_read = max_samples + 40;
    return EAI_OK;
}
static eai_status_t stub_dev_read_neg(eai_bci_device_t *dev, eai_bci_sample_t *out,
                                      int max_samples, int *samples_read)
{
    (void)dev; (void)out; (void)max_samples;
    *samples_read = -1;
    return EAI_OK;
}

static void test_pipeline_step_rejects_bad_batch_count(void)
{
    TEST(pipeline_step_rejects_bad_batch_count);
    eai_bci_device_ops_t oob_ops = {
        .name = "oob_dev", .type = EAI_BCI_DEV_CUSTOM,
        .init = stub_dev_init, .start_stream = stub_dev_noop,
        .stop_stream = stub_dev_noop, .read_samples = stub_dev_read_oob,
        .shutdown = stub_dev_shutdown
    };
    eai_bci_device_ops_t neg_ops = oob_ops;
    neg_ops.name = "neg_dev";
    neg_ops.read_samples = stub_dev_read_neg;

    eai_bci_device_t dev;
    eai_bci_decoder_t dec;
    eai_bci_pipeline_t pipe;

    eai_bci_device_init(&dev, &oob_ops, NULL, 0);
    eai_bci_decoder_init(&dec, &eai_bci_decoder_threshold_ops, NULL, 0);
    eai_bci_pipeline_init(&pipe, &dev, &dec, NULL, 1.0f, 50.0f, 50.0f);
    eai_bci_pipeline_start(&pipe);
    if (eai_bci_pipeline_step(&pipe) != EAI_ERR_INVALID || pipe.samples_processed != 0) {
        eai_bci_pipeline_shutdown(&pipe);
        FAIL("oversized samples_read was not rejected safely");
        return;
    }
    eai_bci_pipeline_shutdown(&pipe);

    eai_bci_device_init(&dev, &neg_ops, NULL, 0);
    eai_bci_decoder_init(&dec, &eai_bci_decoder_threshold_ops, NULL, 0);
    eai_bci_pipeline_init(&pipe, &dev, &dec, NULL, 1.0f, 50.0f, 50.0f);
    eai_bci_pipeline_start(&pipe);
    if (eai_bci_pipeline_step(&pipe) != EAI_ERR_INVALID || pipe.samples_processed != 0) {
        eai_bci_pipeline_shutdown(&pipe);
        FAIL("negative samples_read was not rejected safely");
        return;
    }
    eai_bci_pipeline_shutdown(&pipe);
    PASS();
}

int main(void)
{
    printf("=== EAI BCI Pipeline Tests ===\n");

    test_pipeline_init();
    test_pipeline_start_stop();
    test_pipeline_step();
    test_pipeline_observer();
    test_pipeline_no_output();
    test_pipeline_end_to_end();
    test_threshold_decoder();
    test_threshold_decoder_isolation_and_validation();
    test_snn_decoder_isolation_and_validation();
    test_snn_decoder_reference_outputs();
    test_gpio_output_isolation_and_validation();
    test_pipeline_step_rejects_bad_batch_count();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
