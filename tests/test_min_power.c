// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
//
// Unit tests for min/src/power.c: power state selection from battery level
// and source, thermal throttling, per-state inference limits and the
// NULL/uninitialized guards. Non-finite battery/temperature inputs, invalid
// threshold configs and invalid source enums are deliberately not pinned
// here: their behaviour is being changed by a separate fix.

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "eai/common.h"
#include "eai_min/power.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static int near(float a, float b)
{
    float d = a - b;
    if (d < 0.0f) d = -d;
    return d < 1e-5f;
}

/* Expected inference limits for each state. */
static int limits_are(const eai_min_power_t *p, uint32_t tokens, float temp, uint32_t budget)
{
    return eai_min_power_max_tokens(p) == tokens &&
           near(eai_min_power_temperature(p), temp) &&
           p->inference_budget_remaining == budget;
}

/* ---- functionality ---- */

static void test_init_defaults(void)
{
    TEST(init_defaults);
    eai_min_power_t p;
    memset(&p, 0xA5, sizeof(p));
    if (eai_min_power_init(&p, NULL) != EAI_OK) { FAIL("init failed"); return; }
    if (!p.initialized || p.throttled || eai_min_power_state(&p) != EAI_POWER_FULL ||
        p.source != EAI_POWER_UNKNOWN_SRC || p.battery_pct != 100.0f || p.cpu_temp_c != 40.0f) {
        FAIL("wrong initial state");
        return;
    }
    if (p.config.thermal_limit_c != 80.0f || p.config.eco_threshold_pct != 50.0f ||
        p.config.low_threshold_pct != 20.0f || p.config.critical_threshold_pct != 5.0f ||
        !p.config.auto_throttle) {
        FAIL("wrong default config");
        return;
    }
    if (!limits_are(&p, 256, 0.7f, UINT32_MAX)) { FAIL("wrong initial limits"); return; }
    if (!eai_min_power_should_infer(&p)) { FAIL("fresh manager refuses inference"); return; }
    PASS();
}

/* Default thresholds: eco 50, low 20, critical 5, each inclusive (<=). */
static void test_battery_thresholds_select_state(void)
{
    TEST(battery_thresholds_select_state);
    struct {
        float pct; eai_power_state_t st; uint32_t tokens; float temp; uint32_t budget;
    } cases[] = {
        { 100.0f, EAI_POWER_FULL,     256, 0.7f, UINT32_MAX },
        {  50.5f, EAI_POWER_FULL,     256, 0.7f, UINT32_MAX },
        {  50.0f, EAI_POWER_ECO,      128, 0.5f, 1000 },
        {  20.5f, EAI_POWER_ECO,      128, 0.5f, 1000 },
        {  20.0f, EAI_POWER_LOW,       64, 0.3f, 100 },
        {   5.5f, EAI_POWER_LOW,       64, 0.3f, 100 },
        {   5.0f, EAI_POWER_CRITICAL,  32, 0.1f, 10 },
        {   0.0f, EAI_POWER_CRITICAL,  32, 0.1f, 10 },
        /* and back up again: state is recomputed, not latched */
        {  90.0f, EAI_POWER_FULL,     256, 0.7f, UINT32_MAX },
    };
    eai_min_power_t p;
    eai_min_power_init(&p, NULL);
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        if (eai_min_power_set_battery(&p, cases[i].pct, EAI_POWER_BATTERY) != EAI_OK) {
            FAIL("set_battery failed");
            return;
        }
        if (eai_min_power_state(&p) != cases[i].st) {
            printf("(%.1f%% -> state %d, want %d) ", cases[i].pct,
                   (int)eai_min_power_state(&p), (int)cases[i].st);
            FAIL("wrong state");
            return;
        }
        if (!limits_are(&p, cases[i].tokens, cases[i].temp, cases[i].budget)) {
            printf("(%.1f%%) ", cases[i].pct);
            FAIL("wrong limits for state");
            return;
        }
    }
    PASS();
}

static void test_source_ac_is_full_power(void)
{
    TEST(source_ac_is_full_power);
    eai_min_power_t p;
    eai_min_power_init(&p, NULL);
    if (eai_min_power_set_battery(&p, 1.0f, EAI_POWER_AC) != EAI_OK ||
        eai_min_power_state(&p) != EAI_POWER_FULL || p.source != EAI_POWER_AC) {
        FAIL("AC with 1% battery not FULL");
        return;
    }
    /* Solar and unknown sources are treated like battery. */
    if (eai_min_power_set_battery(&p, 10.0f, EAI_POWER_SOLAR) != EAI_OK ||
        eai_min_power_state(&p) != EAI_POWER_LOW) {
        FAIL("SOLAR 10% not LOW");
        return;
    }
    if (eai_min_power_set_battery(&p, 40.0f, EAI_POWER_UNKNOWN_SRC) != EAI_OK ||
        eai_min_power_state(&p) != EAI_POWER_ECO) {
        FAIL("UNKNOWN 40% not ECO");
        return;
    }
    PASS();
}

static void test_battery_pct_is_clamped(void)
{
    TEST(battery_pct_is_clamped);
    eai_min_power_t p;
    eai_min_power_init(&p, NULL);
    if (eai_min_power_set_battery(&p, 150.0f, EAI_POWER_BATTERY) != EAI_OK ||
        p.battery_pct != 100.0f || eai_min_power_state(&p) != EAI_POWER_FULL) {
        FAIL("150% not clamped to 100");
        return;
    }
    if (eai_min_power_set_battery(&p, -20.0f, EAI_POWER_BATTERY) != EAI_OK ||
        p.battery_pct != 0.0f || eai_min_power_state(&p) != EAI_POWER_CRITICAL) {
        FAIL("-20% not clamped to 0");
        return;
    }
    PASS();
}

static void test_thermal_throttling(void)
{
    TEST(thermal_throttling);
    eai_min_power_t p;
    eai_min_power_init(&p, NULL);
    eai_min_power_set_battery(&p, 100.0f, EAI_POWER_AC);

    /* At the limit (>=) the device throttles down to LOW. */
    if (eai_min_power_set_cpu_temp(&p, 80.0f) != EAI_OK || !p.throttled ||
        eai_min_power_state(&p) != EAI_POWER_LOW || !limits_are(&p, 64, 0.3f, 100)) {
        FAIL("80C did not throttle to LOW");
        return;
    }
    if (eai_min_power_set_cpu_temp(&p, 79.5f) != EAI_OK || p.throttled ||
        eai_min_power_state(&p) != EAI_POWER_FULL || !limits_are(&p, 256, 0.7f, UINT32_MAX)) {
        FAIL("79.5C did not recover to FULL");
        return;
    }
    /* ECO is raised to LOW by heat. */
    eai_min_power_set_battery(&p, 30.0f, EAI_POWER_BATTERY);
    if (eai_min_power_set_cpu_temp(&p, 95.0f) != EAI_OK || eai_min_power_state(&p) != EAI_POWER_LOW) {
        FAIL("hot ECO not raised to LOW");
        return;
    }
    /* Heat never relaxes CRITICAL back to LOW. */
    eai_min_power_set_battery(&p, 2.0f, EAI_POWER_BATTERY);
    if (!p.throttled || eai_min_power_state(&p) != EAI_POWER_CRITICAL ||
        !limits_are(&p, 32, 0.1f, 10)) {
        FAIL("hot CRITICAL relaxed");
        return;
    }
    PASS();
}

static void test_custom_config_and_auto_throttle_off(void)
{
    TEST(custom_config_and_auto_throttle_off);
    eai_power_config_t cfg = { 60.0f, 80.0f, 40.0f, 10.0f, false };
    eai_min_power_t p;
    if (eai_min_power_init(&p, &cfg) != EAI_OK) { FAIL("init failed"); return; }
    if (p.config.thermal_limit_c != 60.0f || p.config.eco_threshold_pct != 80.0f ||
        p.config.low_threshold_pct != 40.0f || p.config.critical_threshold_pct != 10.0f ||
        p.config.auto_throttle) {
        FAIL("config not copied");
        return;
    }
    eai_min_power_set_battery(&p, 70.0f, EAI_POWER_BATTERY);
    if (eai_min_power_state(&p) != EAI_POWER_ECO) { FAIL("70% not ECO with eco=80"); return; }
    eai_min_power_set_battery(&p, 10.0f, EAI_POWER_BATTERY);
    if (eai_min_power_state(&p) != EAI_POWER_CRITICAL) { FAIL("10% not CRITICAL with critical=10"); return; }
    /* auto_throttle off: heat above the limit changes nothing. */
    eai_min_power_set_battery(&p, 90.0f, EAI_POWER_BATTERY);
    if (eai_min_power_set_cpu_temp(&p, 100.0f) != EAI_OK || p.throttled ||
        eai_min_power_state(&p) != EAI_POWER_FULL) {
        FAIL("throttled although auto_throttle is off");
        return;
    }
    /* Same heat with auto_throttle on throttles at the custom 60C limit. */
    cfg.auto_throttle = true;
    eai_min_power_init(&p, &cfg);
    if (eai_min_power_set_cpu_temp(&p, 60.0f) != EAI_OK || !p.throttled) {
        FAIL("custom 60C limit not applied");
        return;
    }
    PASS();
}

static void test_should_infer_critical_budget(void)
{
    TEST(should_infer_critical_budget);
    eai_min_power_t p;
    eai_min_power_init(&p, NULL);
    eai_min_power_set_battery(&p, 1.0f, EAI_POWER_BATTERY);
    if (!eai_min_power_should_infer(&p)) { FAIL("CRITICAL with budget 10 refused"); return; }
    p.inference_budget_remaining = 0;
    if (eai_min_power_should_infer(&p)) { FAIL("CRITICAL with no budget allowed"); return; }
    /* A zero budget outside CRITICAL does not block. */
    eai_min_power_set_battery(&p, 30.0f, EAI_POWER_BATTERY);
    p.inference_budget_remaining = 0;
    if (!eai_min_power_should_infer(&p)) { FAIL("ECO with zero budget refused"); return; }
    PASS();
}

/* ---- edge cases / error paths ---- */

static void test_null_and_uninitialized_guards(void)
{
    TEST(null_and_uninitialized_guards);
    if (eai_min_power_init(NULL, NULL) != EAI_ERR_INVALID ||
        eai_min_power_update(NULL) != EAI_ERR_INVALID ||
        eai_min_power_set_battery(NULL, 50.0f, EAI_POWER_BATTERY) != EAI_ERR_INVALID ||
        eai_min_power_set_cpu_temp(NULL, 50.0f) != EAI_ERR_INVALID) {
        FAIL("NULL accepted");
        return;
    }
    /* NULL readers fall back to the most conservative values. */
    if (eai_min_power_state(NULL) != EAI_POWER_CRITICAL || eai_min_power_max_tokens(NULL) != 32 ||
        !near(eai_min_power_temperature(NULL), 0.1f) || eai_min_power_should_infer(NULL)) {
        FAIL("NULL readers not conservative");
        return;
    }
    eai_min_power_t p;
    memset(&p, 0, sizeof(p));
    if (eai_min_power_update(&p) != EAI_ERR_INVALID) { FAIL("update on uninitialized accepted"); return; }
    if (eai_min_power_should_infer(&p)) { FAIL("uninitialized manager allows inference"); return; }
    eai_min_power_report(NULL);  /* must not crash */
    PASS();
}

static void test_report_runs(void)
{
    TEST(report_runs);
    eai_min_power_t p;
    eai_min_power_init(&p, NULL);
    eai_min_power_set_battery(&p, 3.0f, EAI_POWER_SOLAR);
    eai_min_power_set_cpu_temp(&p, 85.0f);
    eai_min_power_report(&p);
    PASS();
}

int main(void)
{
    printf("=== EAI Min Power Tests ===\n");

    test_init_defaults();
    test_battery_thresholds_select_state();
    test_source_ac_is_full_power();
    test_battery_pct_is_clamped();
    test_thermal_throttling();
    test_custom_config_and_auto_throttle_off();
    test_should_infer_critical_budget();
    test_null_and_uninitialized_guards();
    test_report_runs();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
