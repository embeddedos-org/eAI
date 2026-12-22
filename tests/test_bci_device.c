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

static void test_simulator_init(void)
{
    TEST(simulator_init);
    eai_bci_device_t dev;
    eai_status_t st = eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, NULL, 0);
    if (st != EAI_OK) { FAIL("init failed"); return; }
    if (dev.num_channels != 4) { FAIL("expected 4 channels"); return; }
    if (dev.sample_rate_hz != 250) { FAIL("expected 250 Hz"); return; }
    if (dev.state != EAI_BCI_STATE_DISCONNECTED) { FAIL("wrong initial state"); return; }
    eai_bci_device_shutdown(&dev);
    PASS();
}

static void test_simulator_with_params(void)
{
    TEST(simulator_with_params);
    eai_kv_t params[] = {
        {"channels", "8"},
        {"sample_rate", "500"},
        {"paradigm", "1"},
    };
    eai_bci_device_t dev;
    eai_status_t st = eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, params, 3);
    if (st != EAI_OK) { FAIL("init with params failed"); return; }
    if (dev.num_channels != 8) { FAIL("expected 8 channels"); return; }
    if (dev.sample_rate_hz != 500) { FAIL("expected 500 Hz"); return; }
    eai_bci_device_shutdown(&dev);
    PASS();
}

static void test_simulator_stream(void)
{
    TEST(simulator_stream);
    eai_bci_device_t dev;
    eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, NULL, 0);

    eai_status_t st = eai_bci_device_start(&dev);
    if (st != EAI_OK) { FAIL("start failed"); return; }
    if (dev.state != EAI_BCI_STATE_STREAMING) { FAIL("not streaming"); return; }

    eai_bci_sample_t samples[8];
    int read_count = 0;
    st = eai_bci_device_read(&dev, samples, 8, &read_count);
    if (st != EAI_OK) { FAIL("read failed"); return; }
    if (read_count != 8) { FAIL("expected 8 samples"); return; }

    /* Verify samples have non-zero data */
    int has_data = 0;
    for (int i = 0; i < read_count; i++) {
        if (samples[i].channels[0] != 0.0f) has_data++;
    }
    if (has_data == 0) { FAIL("all samples zero"); return; }

    st = eai_bci_device_stop(&dev);
    if (st != EAI_OK) { FAIL("stop failed"); return; }

    eai_bci_device_shutdown(&dev);
    PASS();
}

static void test_simulator_read_without_stream(void)
{
    TEST(simulator_read_without_stream);
    eai_bci_device_t dev;
    eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, NULL, 0);

    eai_bci_sample_t samples[4];
    int read_count = 0;
    eai_status_t st = eai_bci_device_read(&dev, samples, 4, &read_count);
    if (st != EAI_ERR_BCI_SIGNAL) { FAIL("expected BCI_SIGNAL error"); return; }

    eai_bci_device_shutdown(&dev);
    PASS();
}

static void test_simulator_impedance(void)
{
    TEST(simulator_impedance);
    eai_bci_device_t dev;
    eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, NULL, 0);

    float impedance[4];
    eai_status_t st = dev.ops->get_impedance(&dev, impedance, 4);
    if (st != EAI_OK) { FAIL("get_impedance failed"); return; }
    if (impedance[0] < 1000.0f) { FAIL("impedance too low"); return; }

    eai_bci_device_shutdown(&dev);
    PASS();
}

static void test_simulator_calibrate(void)
{
    TEST(simulator_calibrate);
    eai_bci_device_t dev;
    eai_bci_device_init(&dev, &eai_bci_device_simulator_ops, NULL, 0);
    eai_bci_device_start(&dev);

    eai_status_t st = dev.ops->calibrate(&dev);
    if (st != EAI_OK) { FAIL("calibrate failed"); return; }

    eai_bci_device_shutdown(&dev);
    PASS();
}

static void test_device_mgr_and_plugin_registry_guards(void)
{
    TEST(device_mgr_and_plugin_registry_guards);
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);

    char long_name[EAI_BCI_DEV_NAME_MAX + 8];
    memset(long_name, 'd', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';

    if (eai_bci_dev_mgr_add(&mgr, "", &eai_bci_device_simulator_ops, NULL, 0) != EAI_ERR_INVALID ||
        eai_bci_dev_mgr_add(&mgr, long_name, &eai_bci_device_simulator_ops, NULL, 0) != EAI_ERR_INVALID ||
        eai_bci_dev_mgr_count(&mgr) != 0) {
        FAIL("device manager accepted empty or oversized name");
        return;
    }

    if (eai_bci_dev_mgr_add(&mgr, "sim0", &eai_bci_device_simulator_ops, NULL, 0) != EAI_OK ||
        eai_bci_dev_mgr_find(&mgr, "sim0") == NULL ||
        eai_bci_dev_mgr_remove(&mgr, "sim0") != EAI_OK ||
        eai_bci_dev_mgr_count(&mgr) != 0) {
        FAIL("valid device manager add/find/remove failed");
        return;
    }

    /* Corrupted count bounds must fail closed. */
    mgr.count = -1;
    if (eai_bci_dev_mgr_count(&mgr) != 0 ||
        eai_bci_dev_mgr_find(&mgr, "sim0") != NULL ||
        eai_bci_dev_mgr_add(&mgr, "sim0", &eai_bci_device_simulator_ops, NULL, 0) != EAI_ERR_INVALID) {
        FAIL("corrupted device manager count not rejected");
        return;
    }

    /* Plugin registry must reject non-NUL-terminated names and corrupted counts. */
    eai_bci_plugin_registry_t reg;
    eai_bci_plugin_registry_init(&reg);

    eai_bci_plugin_t bad_p;
    memset(&bad_p, 'p', sizeof(bad_p));
    bad_p.version = "1.0";
    bad_p.description = "unterminated";
    bad_p.device_ops = NULL;
    bad_p.decoder_ops = NULL;
    bad_p.output_ops = NULL;

    if (eai_bci_plugin_register(&reg, &bad_p) != EAI_ERR_INVALID ||
        eai_bci_plugin_count(&reg) != 0) {
        FAIL("plugin registry accepted non-NUL-terminated name");
        return;
    }

    eai_bci_device_ops_t missing_init_ops = { .name = "no-init", .init = NULL };
    eai_bci_plugin_t bad_ops_p;
    memset(&bad_ops_p, 0, sizeof(bad_ops_p));
    strncpy(bad_ops_p.name, "bad-ops-plugin", sizeof(bad_ops_p.name) - 1);
    bad_ops_p.device_ops = &missing_init_ops;
    if (eai_bci_plugin_register(&reg, &bad_ops_p) != EAI_ERR_INVALID ||
        eai_bci_plugin_count(&reg) != 0) {
        FAIL("plugin registry accepted device_ops with NULL init");
        return;
    }

    eai_bci_plugin_t ok_p;
    memset(&ok_p, 0, sizeof(ok_p));
    strncpy(ok_p.name, "sim-plugin", sizeof(ok_p.name) - 1);
    ok_p.version = "1.0";
    if (eai_bci_plugin_register(&reg, &ok_p) != EAI_OK ||
        eai_bci_plugin_find(&reg, "sim-plugin") == NULL ||
        eai_bci_plugin_count(&reg) != 1) {
        FAIL("valid plugin registration failed");
        return;
    }

    reg.count = EAI_BCI_PLUGIN_MAX + 5;
    if (eai_bci_plugin_count(&reg) != 0 ||
        eai_bci_plugin_find(&reg, "sim-plugin") != NULL ||
        eai_bci_plugin_register(&reg, &ok_p) != EAI_ERR_INVALID) {
        FAIL("corrupted plugin registry count not rejected");
        return;
    }
    PASS();
}

#ifdef EAI_BCI_OPENBCI_ENABLED
static void test_openbci_independent_contexts(void)
{
    TEST(openbci_independent_contexts);
    eai_kv_t params_a[] = {
        {"port", "/dev/ttyUSB0"},
        {"baud_rate", "115200"},
    };
    eai_kv_t params_b[] = {
        {"port", "/dev/ttyUSB1"},
        {"baud_rate", "230400"},
    };
    eai_bci_device_t dev_a;
    eai_bci_device_t dev_b;

    if (eai_bci_device_init(&dev_a, &eai_bci_device_openbci_ops, params_a, 2) != EAI_OK ||
        eai_bci_device_init(&dev_b, &eai_bci_device_openbci_ops, params_b, 2) != EAI_OK) {
        FAIL("openbci init failed");
        return;
    }

    if (!dev_a.ctx || !dev_b.ctx || dev_a.ctx == dev_b.ctx) {
        eai_bci_device_shutdown(&dev_b);
        eai_bci_device_shutdown(&dev_a);
        FAIL("expected distinct per-handle contexts");
        return;
    }

    void *ctx_a_before = dev_a.ctx;
    if (dev_a.num_channels != 8 || dev_b.num_channels != 8 ||
        dev_a.sample_rate_hz != 250 || dev_b.sample_rate_hz != 250) {
        eai_bci_device_shutdown(&dev_b);
        eai_bci_device_shutdown(&dev_a);
        FAIL("unexpected device metadata");
        return;
    }

    /* Shutting down handle B must not clear or free handle A's context. */
    eai_bci_device_shutdown(&dev_b);
    if (dev_b.ctx != NULL || dev_a.ctx != ctx_a_before) {
        eai_bci_device_shutdown(&dev_a);
        FAIL("shutdown of handle B affected handle A");
        return;
    }

    /* Double shutdown must be safe; reading from a shut-down handle returns INVALID,
     * while reading from an unstarted handle returns EAI_ERR_BCI_SIGNAL. */
    eai_bci_device_shutdown(&dev_b);
    eai_bci_sample_t sample;
    int nread = 7;
    if (eai_bci_device_read(&dev_b, &sample, 1, &nread) != EAI_ERR_INVALID || nread != 0) {
        eai_bci_device_shutdown(&dev_a);
        FAIL("read on shut-down handle should return EAI_ERR_INVALID");
        return;
    }
    nread = 7;
#ifdef _WIN32
    if (eai_bci_device_start(&dev_a) != EAI_ERR_UNSUPPORTED ||
        eai_bci_device_read(&dev_a, &sample, 1, &nread) != EAI_ERR_UNSUPPORTED || nread != 0) {
        eai_bci_device_shutdown(&dev_a);
        FAIL("openbci on Windows should report EAI_ERR_UNSUPPORTED");
        return;
    }
#else
    if (eai_bci_device_read(&dev_a, &sample, 1, &nread) != EAI_ERR_BCI_SIGNAL || nread != 0) {
        eai_bci_device_shutdown(&dev_a);
        FAIL("read on unstarted handle A should return EAI_ERR_BCI_SIGNAL");
        return;
    }
#endif

    eai_bci_device_shutdown(&dev_a);
    if (dev_a.ctx != NULL) { FAIL("shutdown did not clear handle A ctx"); return; }
    PASS();
}

static void test_openbci_invalid_params_fail_cleanly(void)
{
    TEST(openbci_invalid_params_fail_cleanly);
    eai_bci_device_t dev;
    char long_port[80];
    memset(long_port, 'a', sizeof(long_port) - 1);
    long_port[sizeof(long_port) - 1] = '\0';

    eai_kv_t bad_empty = {"port", ""};
    eai_kv_t bad_long  = {"port", long_port};
    eai_kv_t bad_null  = {"port", NULL};
    eai_kv_t bad_baud  = {"baud_rate", "0"};
    eai_kv_t bad_bneg  = {"baud_rate", "-1"};
    eai_kv_t bad_bovf  = {"baud_rate", "99999999999"};
    eai_kv_t bad_btxt  = {"baud_rate", "115200abc"};

    if (eai_bci_device_init(&dev, &eai_bci_device_openbci_ops, NULL, 1) != EAI_ERR_INVALID ||
        dev.ctx != NULL ||
        eai_bci_device_init(&dev, &eai_bci_device_openbci_ops, &bad_empty, -1) != EAI_ERR_INVALID ||
        eai_bci_device_init(&dev, &eai_bci_device_openbci_ops, &bad_empty, 1) != EAI_ERR_INVALID ||
        eai_bci_device_init(&dev, &eai_bci_device_openbci_ops, &bad_long, 1) != EAI_ERR_INVALID ||
        eai_bci_device_init(&dev, &eai_bci_device_openbci_ops, &bad_null, 1) != EAI_ERR_INVALID ||
        eai_bci_device_init(&dev, &eai_bci_device_openbci_ops, &bad_baud, 1) != EAI_ERR_INVALID ||
        eai_bci_device_init(&dev, &eai_bci_device_openbci_ops, &bad_bneg, 1) != EAI_ERR_INVALID ||
        eai_bci_device_init(&dev, &eai_bci_device_openbci_ops, &bad_bovf, 1) != EAI_ERR_INVALID ||
        eai_bci_device_init(&dev, &eai_bci_device_openbci_ops, &bad_btxt, 1) != EAI_ERR_INVALID ||
        dev.ctx != NULL) {
        FAIL("invalid OpenBCI params should return EAI_ERR_INVALID with NULL ctx");
        return;
    }
    PASS();
}
#endif

int main(void)
{
    printf("=== EAI BCI Device Tests ===\n");

    test_simulator_init();
    test_simulator_with_params();
    test_simulator_stream();
    test_simulator_read_without_stream();
    test_simulator_impedance();
    test_simulator_calibrate();
    test_device_mgr_and_plugin_registry_guards();
#ifdef EAI_BCI_OPENBCI_ENABLED
    test_openbci_independent_contexts();
    test_openbci_invalid_params_fail_cleanly();
#endif

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
