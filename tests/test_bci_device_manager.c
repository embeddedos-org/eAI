// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eai/common.h"
#include "eai_bci/eai_bci.h"
#include "eai_bci/device_manager.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* ---- Probe driver: a test-owned device driver that records every call ----
 * Params: "slot" selects which probe_t the device reports into,
 *         "init_fail" = "1" makes init fail with EAI_ERR_IO,
 *         "start_fail" = "1" makes start_stream fail with EAI_ERR_CONNECT. */

#define PROBE_SLOTS (EAI_BCI_DEVICE_MAX + 2)

typedef struct {
    int  init_calls;
    int  start_calls;
    int  stop_calls;
    int  shutdown_calls;
    bool start_fail;
} probe_t;

static probe_t probes[PROBE_SLOTS];

static void probes_reset(void)
{
    memset(probes, 0, sizeof(probes));
}

static const char *kv_get(const eai_kv_t *params, int n, const char *key)
{
    for (int i = 0; params && i < n; i++)
        if (strcmp(params[i].key, key) == 0) return params[i].value;
    return NULL;
}

static eai_status_t probe_init(eai_bci_device_t *dev, const eai_kv_t *params, int n)
{
    const char *slot = kv_get(params, n, "slot");
    int idx = slot ? atoi(slot) : 0;
    if (idx < 0 || idx >= PROBE_SLOTS) return EAI_ERR_INVALID;
    probe_t *p = &probes[idx];
    p->init_calls++;
    const char *f = kv_get(params, n, "init_fail");
    if (f && strcmp(f, "1") == 0) return EAI_ERR_IO;
    const char *sf = kv_get(params, n, "start_fail");
    p->start_fail = (sf && strcmp(sf, "1") == 0);
    dev->ctx          = p;
    dev->num_channels = 2;
    dev->sample_rate_hz = 100;
    return EAI_OK;
}

static eai_status_t probe_start(eai_bci_device_t *dev)
{
    probe_t *p = (probe_t *)dev->ctx;
    p->start_calls++;
    if (p->start_fail) return EAI_ERR_CONNECT;
    dev->state = EAI_BCI_STATE_STREAMING;
    return EAI_OK;
}

static eai_status_t probe_stop(eai_bci_device_t *dev)
{
    probe_t *p = (probe_t *)dev->ctx;
    p->stop_calls++;
    dev->state = EAI_BCI_STATE_DISCONNECTED;
    return EAI_OK;
}

static void probe_shutdown(eai_bci_device_t *dev)
{
    probe_t *p = (probe_t *)dev->ctx;
    p->shutdown_calls++;
}

static const eai_bci_device_ops_t probe_ops = {
    .name         = "probe",
    .type         = EAI_BCI_DEV_CUSTOM,
    .init         = probe_init,
    .start_stream = probe_start,
    .stop_stream  = probe_stop,
    .shutdown     = probe_shutdown,
};

/* Add a probe device named `name` reporting into probes[slot]. */
static eai_status_t add_probe(eai_bci_device_mgr_t *mgr, const char *name, int slot,
                              const char *extra_key)
{
    char slot_str[8];
    snprintf(slot_str, sizeof(slot_str), "%d", slot);
    eai_kv_t params[2] = { {"slot", slot_str}, {extra_key, "1"} };
    return eai_bci_dev_mgr_add(mgr, name, &probe_ops, params, extra_key ? 2 : 1);
}

/* ---- Functionality ---- */

static void test_init_and_add_find(void)
{
    TEST(init_and_add_find);
    probes_reset();
    eai_bci_device_mgr_t mgr;
    memset(&mgr, 0xA5, sizeof(mgr)); /* init must clear garbage */
    if (eai_bci_dev_mgr_init(&mgr) != EAI_OK) { FAIL("init failed"); return; }
    if (eai_bci_dev_mgr_count(&mgr) != 0) { FAIL("count not 0 after init"); return; }

    if (add_probe(&mgr, "alpha", 0, NULL) != EAI_OK) { FAIL("add alpha"); return; }
    if (add_probe(&mgr, "beta", 1, NULL) != EAI_OK) { FAIL("add beta"); return; }
    if (eai_bci_dev_mgr_count(&mgr) != 2) { FAIL("count != 2"); return; }
    if (probes[0].init_calls != 1 || probes[1].init_calls != 1) {
        FAIL("driver init not called once per add"); return;
    }

    eai_bci_device_t *a = eai_bci_dev_mgr_find(&mgr, "alpha");
    eai_bci_device_t *b = eai_bci_dev_mgr_find(&mgr, "beta");
    if (!a || !b || a == b) { FAIL("find did not return distinct devices"); return; }
    if (a->ctx != &probes[0] || b->ctx != &probes[1]) { FAIL("find returned wrong device"); return; }
    if (a->ops != &probe_ops || a->state != EAI_BCI_STATE_DISCONNECTED) {
        FAIL("device not initialised through eai_bci_device_init"); return;
    }
    if (eai_bci_dev_mgr_find(&mgr, "gamma") != NULL) { FAIL("found unknown name"); return; }
    if (eai_bci_dev_mgr_find(&mgr, "alph") != NULL) { FAIL("prefix matched"); return; }
    if (mgr.devices[0].active || mgr.devices[1].active) { FAIL("new device marked active"); return; }

    eai_bci_dev_mgr_shutdown(&mgr);
    PASS();
}

static void test_start_stop_all(void)
{
    TEST(start_stop_all);
    probes_reset();
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);
    add_probe(&mgr, "a", 0, NULL);
    add_probe(&mgr, "b", 1, NULL);

    if (eai_bci_dev_mgr_start_all(&mgr) != EAI_OK) { FAIL("start_all"); return; }
    if (probes[0].start_calls != 1 || probes[1].start_calls != 1) { FAIL("not all started"); return; }
    if (!mgr.devices[0].active || !mgr.devices[1].active) { FAIL("started device not active"); return; }
    if (eai_bci_dev_mgr_find(&mgr, "b")->state != EAI_BCI_STATE_STREAMING) {
        FAIL("device not streaming"); return;
    }

    if (eai_bci_dev_mgr_stop_all(&mgr) != EAI_OK) { FAIL("stop_all"); return; }
    if (probes[0].stop_calls != 1 || probes[1].stop_calls != 1) { FAIL("not all stopped"); return; }
    if (mgr.devices[0].active || mgr.devices[1].active) { FAIL("stopped device still active"); return; }

    /* A second stop_all must not stop already-stopped devices again. */
    eai_bci_dev_mgr_stop_all(&mgr);
    if (probes[0].stop_calls != 1 || probes[1].stop_calls != 1) { FAIL("stop_all stopped inactive device"); return; }

    eai_bci_dev_mgr_shutdown(&mgr);
    PASS();
}

static void test_shutdown_stops_active_and_releases_all(void)
{
    TEST(shutdown_stops_active_and_releases_all);
    probes_reset();
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);
    add_probe(&mgr, "a", 0, NULL);
    add_probe(&mgr, "b", 1, "start_fail");
    eai_bci_dev_mgr_start_all(&mgr);

    eai_bci_dev_mgr_shutdown(&mgr);
    if (probes[0].stop_calls != 1) { FAIL("active device not stopped"); return; }
    if (probes[1].stop_calls != 0) { FAIL("inactive device was stopped"); return; }
    if (probes[0].shutdown_calls != 1 || probes[1].shutdown_calls != 1) {
        FAIL("not every device shut down once"); return;
    }
    if (eai_bci_dev_mgr_count(&mgr) != 0) { FAIL("count not 0 after shutdown"); return; }
    if (eai_bci_dev_mgr_find(&mgr, "a") != NULL) { FAIL("find after shutdown"); return; }
    PASS();
}

static void test_remove_middle_keeps_order(void)
{
    TEST(remove_middle_keeps_order);
    probes_reset();
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);
    add_probe(&mgr, "a", 0, NULL);
    add_probe(&mgr, "b", 1, NULL);
    add_probe(&mgr, "c", 2, NULL);
    eai_bci_dev_mgr_start_all(&mgr);

    if (eai_bci_dev_mgr_remove(&mgr, "b") != EAI_OK) { FAIL("remove b"); return; }
    if (probes[1].stop_calls != 1) { FAIL("active device not stopped on remove"); return; }
    if (probes[1].shutdown_calls != 1) { FAIL("device not shut down on remove"); return; }
    if (probes[0].stop_calls || probes[2].stop_calls ||
        probes[0].shutdown_calls || probes[2].shutdown_calls) {
        FAIL("remove touched other devices"); return;
    }
    if (eai_bci_dev_mgr_count(&mgr) != 2) { FAIL("count != 2"); return; }
    if (eai_bci_dev_mgr_find(&mgr, "b") != NULL) { FAIL("removed device still found"); return; }
    eai_bci_device_t *c = eai_bci_dev_mgr_find(&mgr, "c");
    if (!c || c->ctx != &probes[2]) { FAIL("entry after removed one lost"); return; }
    if (strcmp(mgr.devices[1].name, "c") != 0 || !mgr.devices[1].active) {
        FAIL("shifted entry lost name or active flag"); return;
    }

    /* Removing the last entry and the first entry also works. */
    if (eai_bci_dev_mgr_remove(&mgr, "c") != EAI_OK) { FAIL("remove last"); return; }
    if (eai_bci_dev_mgr_remove(&mgr, "a") != EAI_OK) { FAIL("remove first"); return; }
    if (eai_bci_dev_mgr_count(&mgr) != 0) { FAIL("count != 0"); return; }

    /* A removed name can be added again. */
    if (add_probe(&mgr, "b", 3, NULL) != EAI_OK) { FAIL("re-add removed name"); return; }
    eai_bci_dev_mgr_shutdown(&mgr);
    PASS();
}

static void test_remove_inactive_does_not_stop(void)
{
    TEST(remove_inactive_does_not_stop);
    probes_reset();
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);
    add_probe(&mgr, "idle", 0, NULL);
    if (eai_bci_dev_mgr_remove(&mgr, "idle") != EAI_OK) { FAIL("remove"); return; }
    if (probes[0].stop_calls != 0) { FAIL("inactive device was stopped"); return; }
    if (probes[0].shutdown_calls != 1) { FAIL("device not shut down"); return; }
    PASS();
}

/* ---- Edge cases ---- */

static void test_duplicate_name_rejected(void)
{
    TEST(duplicate_name_rejected);
    probes_reset();
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);
    add_probe(&mgr, "dup", 0, NULL);
    if (add_probe(&mgr, "dup", 1, NULL) != EAI_ERR_INVALID) { FAIL("duplicate accepted"); return; }
    if (eai_bci_dev_mgr_count(&mgr) != 1) { FAIL("count changed"); return; }
    if (probes[1].init_calls != 0) { FAIL("driver initialised for rejected duplicate"); return; }
    if (eai_bci_dev_mgr_find(&mgr, "dup")->ctx != &probes[0]) { FAIL("original replaced"); return; }
    eai_bci_dev_mgr_shutdown(&mgr);
    PASS();
}

static void test_capacity_limit(void)
{
    TEST(capacity_limit);
    probes_reset();
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);
    char name[16];
    for (int i = 0; i < EAI_BCI_DEVICE_MAX; i++) {
        snprintf(name, sizeof(name), "dev%d", i);
        if (add_probe(&mgr, name, i, NULL) != EAI_OK) { FAIL("add within capacity"); return; }
    }
    if (eai_bci_dev_mgr_count(&mgr) != EAI_BCI_DEVICE_MAX) { FAIL("count != max"); return; }
    if (add_probe(&mgr, "overflow", EAI_BCI_DEVICE_MAX, NULL) != EAI_ERR_NOMEM) {
        FAIL("add past capacity not EAI_ERR_NOMEM"); return;
    }
    if (probes[EAI_BCI_DEVICE_MAX].init_calls != 0) { FAIL("driver initialised past capacity"); return; }
    if (eai_bci_dev_mgr_count(&mgr) != EAI_BCI_DEVICE_MAX) { FAIL("count changed"); return; }

    snprintf(name, sizeof(name), "dev%d", EAI_BCI_DEVICE_MAX - 1);
    if (!eai_bci_dev_mgr_find(&mgr, name)) { FAIL("last slot not findable"); return; }

    /* Freeing one slot makes room again. */
    eai_bci_dev_mgr_remove(&mgr, "dev0");
    if (add_probe(&mgr, "overflow", EAI_BCI_DEVICE_MAX, NULL) != EAI_OK) {
        FAIL("add after remove at capacity"); return;
    }
    eai_bci_dev_mgr_shutdown(&mgr);
    PASS();
}

/* ---- Error paths ---- */

static void test_null_args(void)
{
    TEST(null_args);
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);
    if (eai_bci_dev_mgr_init(NULL) != EAI_ERR_INVALID) { FAIL("init NULL"); return; }
    if (eai_bci_dev_mgr_add(NULL, "x", &probe_ops, NULL, 0) != EAI_ERR_INVALID) { FAIL("add NULL mgr"); return; }
    if (eai_bci_dev_mgr_add(&mgr, NULL, &probe_ops, NULL, 0) != EAI_ERR_INVALID) { FAIL("add NULL name"); return; }
    if (eai_bci_dev_mgr_add(&mgr, "x", NULL, NULL, 0) != EAI_ERR_INVALID) { FAIL("add NULL ops"); return; }
    if (eai_bci_dev_mgr_count(&mgr) != 0) { FAIL("invalid add changed count"); return; }
    if (eai_bci_dev_mgr_remove(NULL, "x") != EAI_ERR_INVALID) { FAIL("remove NULL mgr"); return; }
    if (eai_bci_dev_mgr_remove(&mgr, NULL) != EAI_ERR_INVALID) { FAIL("remove NULL name"); return; }
    if (eai_bci_dev_mgr_find(NULL, "x") != NULL) { FAIL("find NULL mgr"); return; }
    if (eai_bci_dev_mgr_find(&mgr, NULL) != NULL) { FAIL("find NULL name"); return; }
    if (eai_bci_dev_mgr_start_all(NULL) != EAI_ERR_INVALID) { FAIL("start_all NULL"); return; }
    if (eai_bci_dev_mgr_stop_all(NULL) != EAI_ERR_INVALID) { FAIL("stop_all NULL"); return; }
    if (eai_bci_dev_mgr_count(NULL) != 0) { FAIL("count NULL"); return; }
    eai_bci_dev_mgr_shutdown(NULL); /* must not crash */
    PASS();
}

static void test_remove_unknown_not_found(void)
{
    TEST(remove_unknown_not_found);
    probes_reset();
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);
    if (eai_bci_dev_mgr_remove(&mgr, "ghost") != EAI_ERR_NOT_FOUND) { FAIL("remove on empty"); return; }
    add_probe(&mgr, "real", 0, NULL);
    if (eai_bci_dev_mgr_remove(&mgr, "ghost") != EAI_ERR_NOT_FOUND) { FAIL("remove unknown"); return; }
    if (eai_bci_dev_mgr_count(&mgr) != 1 || probes[0].shutdown_calls != 0) {
        FAIL("remove of unknown name changed state"); return;
    }
    eai_bci_dev_mgr_shutdown(&mgr);
    PASS();
}

static void test_driver_init_failure_not_added(void)
{
    TEST(driver_init_failure_not_added);
    probes_reset();
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);
    if (add_probe(&mgr, "bad", 0, "init_fail") != EAI_ERR_IO) {
        FAIL("driver init error not propagated"); return;
    }
    if (probes[0].init_calls != 1) { FAIL("driver init not called exactly once"); return; }
    if (eai_bci_dev_mgr_count(&mgr) != 0) { FAIL("failed device counted"); return; }
    if (eai_bci_dev_mgr_find(&mgr, "bad") != NULL) { FAIL("failed device findable"); return; }
    /* The name is still free after the failure. */
    if (add_probe(&mgr, "bad", 1, NULL) != EAI_OK) { FAIL("name blocked after failed add"); return; }
    if (eai_bci_dev_mgr_find(&mgr, "bad")->ctx != &probes[1]) { FAIL("wrong device"); return; }
    eai_bci_dev_mgr_shutdown(&mgr);
    PASS();
}

static void test_start_all_continues_past_failure(void)
{
    TEST(start_all_continues_past_failure);
    probes_reset();
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);
    add_probe(&mgr, "first", 0, "start_fail");
    add_probe(&mgr, "second", 1, NULL);

    /* start_all reports per-device failures by log only; it still returns OK
     * and still starts the remaining devices. */
    if (eai_bci_dev_mgr_start_all(&mgr) != EAI_OK) { FAIL("start_all status"); return; }
    if (probes[0].start_calls != 1 || probes[1].start_calls != 1) {
        FAIL("start_all stopped at failing device"); return;
    }
    if (mgr.devices[0].active) { FAIL("failed device marked active"); return; }
    if (!mgr.devices[1].active) { FAIL("good device not active"); return; }

    eai_bci_dev_mgr_stop_all(&mgr);
    if (probes[0].stop_calls != 0) { FAIL("stop_all stopped device that never started"); return; }
    if (probes[1].stop_calls != 1) { FAIL("stop_all missed active device"); return; }
    eai_bci_dev_mgr_shutdown(&mgr);
    PASS();
}

/* ---- Integration: the real simulator driver through the manager ---- */

static void test_simulator_through_manager(void)
{
    TEST(simulator_through_manager);
    eai_bci_device_mgr_t mgr;
    eai_bci_dev_mgr_init(&mgr);
    eai_kv_t params[] = { {"channels", "8"}, {"sample_rate", "500"} };
    if (eai_bci_dev_mgr_add(&mgr, "sim", &eai_bci_device_simulator_ops, params, 2) != EAI_OK) {
        FAIL("add simulator"); return;
    }
    eai_bci_device_t *dev = eai_bci_dev_mgr_find(&mgr, "sim");
    if (!dev || dev->num_channels != 8 || dev->sample_rate_hz != 500) {
        FAIL("params not passed to driver"); return;
    }
    eai_bci_dev_mgr_start_all(&mgr);
    if (dev->state != EAI_BCI_STATE_STREAMING) { FAIL("simulator not streaming"); return; }

    eai_bci_sample_t samples[4];
    int n = 0;
    if (eai_bci_device_read(dev, samples, 4, &n) != EAI_OK || n != 4) {
        FAIL("read through managed device"); return;
    }
    eai_bci_dev_mgr_stop_all(&mgr);
    if (dev->state == EAI_BCI_STATE_STREAMING) { FAIL("simulator still streaming"); return; }
    eai_bci_dev_mgr_shutdown(&mgr);
    PASS();
}

int main(void)
{
    printf("=== EAI BCI Device Manager Tests ===\n");

    test_init_and_add_find();
    test_start_stop_all();
    test_shutdown_stops_active_and_releases_all();
    test_remove_middle_keeps_order();
    test_remove_inactive_does_not_stop();
    test_duplicate_name_rejected();
    test_capacity_limit();
    test_null_args();
    test_remove_unknown_not_found();
    test_driver_init_failure_not_added();
    test_start_all_continues_past_failure();
    test_simulator_through_manager();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
