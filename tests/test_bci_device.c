// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef _GNU_SOURCE
#define _GNU_SOURCE  /* posix_openpt() and friends */
#endif

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "eai/common.h"
#include "eai_bci/eai_bci.h"

#if defined(EAI_BCI_OPENBCI_ENABLED) && !defined(_WIN32)
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#endif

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

#ifndef _WIN32
/* Cyton counts are 4.5 V / gain 24 / (2^23 - 1), about 0.02235 uV each. A
 * pseudo-terminal stands in for the serial port and delivers one packet. */
static void test_openbci_read_reports_microvolts(void)
{
    TEST(openbci_read_reports_microvolts);
    static const struct { int32_t counts; float uv; } cases[] = {
        {        0,       0.0f },
        {    44739,    1000.0f },
        {   -44739,   -1000.0f },
        {  8388607,  187500.0f },
        { -8388607, -187500.0f },
    };
    const int num_cases = (int)(sizeof(cases) / sizeof(cases[0]));

    int board = posix_openpt(O_RDWR | O_NOCTTY);
    const char *port = NULL;
    if (board >= 0 && grantpt(board) == 0 && unlockpt(board) == 0)
        port = ptsname(board);
    if (!port) {
        if (board >= 0) close(board);
        FAIL("could not open a pseudo-terminal");
        return;
    }

    eai_kv_t params[] = { {"port", port} };
    eai_bci_device_t dev;
    if (eai_bci_device_init(&dev, &eai_bci_device_openbci_ops, params, 1) != EAI_OK) {
        close(board);
        FAIL("init failed");
        return;
    }
    if (eai_bci_device_start(&dev) != EAI_OK) {
        eai_bci_device_shutdown(&dev);
        close(board);
        FAIL("start failed");
        return;
    }

    uint8_t packet[33] = {0};
    packet[0]  = 0xA0;
    packet[32] = 0xC0;
    for (int ch = 0; ch < num_cases; ch++) {
        uint32_t raw = (uint32_t)cases[ch].counts;
        packet[2 + ch * 3] = (uint8_t)(raw >> 16);
        packet[3 + ch * 3] = (uint8_t)(raw >> 8);
        packet[4 + ch * 3] = (uint8_t)raw;
    }
    ssize_t written = write(board, packet, sizeof(packet));

    eai_bci_sample_t sample;
    int nread = 0;
    eai_status_t st = eai_bci_device_read(&dev, &sample, 1, &nread);
    eai_bci_device_shutdown(&dev);
    close(board);

    if (written != (ssize_t)sizeof(packet)) { FAIL("short write to the port"); return; }
    if (st != EAI_OK || nread != 1) { FAIL("expected one sample"); return; }
    for (int ch = 0; ch < num_cases; ch++) {
        float tolerance = 0.001f * fabsf(cases[ch].uv);
        if (fabsf(sample.channels[ch] - cases[ch].uv) > tolerance) {
            char msg[96];
            snprintf(msg, sizeof(msg), "%d counts: expected %.1f uV, got %.4f uV",
                     (int)cases[ch].counts, (double)cases[ch].uv,
                     (double)sample.channels[ch]);
            FAIL(msg);
            return;
        }
    }
    PASS();
}
#endif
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
#ifdef EAI_BCI_OPENBCI_ENABLED
    test_openbci_independent_contexts();
    test_openbci_invalid_params_fail_cleanly();
#ifndef _WIN32
    test_openbci_read_reports_microvolts();
#endif
#endif

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
