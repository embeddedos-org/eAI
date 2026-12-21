// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
//
// Unit tests for min/src/observability_lite.c: counters and their capacity,
// latency statistics, health classification thresholds, uptime and the
// NULL/uninitialized guards. Non-finite temperatures, uint64 overflow of the
// error-rate check and counter/latency saturation are deliberately not
// pinned here: their behaviour is being changed by a separate fix.

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "eai/common.h"
#include "eai_min/observability_lite.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* ---- functionality ---- */

static void test_init_state(void)
{
    TEST(init_state);
    eai_min_obs_lite_t obs;
    memset(&obs, 0xA5, sizeof(obs));
    if (eai_min_obs_init(&obs) != EAI_OK) { FAIL("init failed"); return; }
    if (!obs.initialized || obs.counter_count != 0 || obs.cpu_temp_c != 0.0f ||
        obs.memory_used_bytes != 0 || obs.memory_total_bytes != 0) {
        FAIL("init left stale fields");
        return;
    }
    const eai_latency_tracker_t *lt = &obs.inference_latency;
    if (lt->sample_count != 0 || lt->total_us != 0 || lt->max_us != 0 ||
        lt->min_us != UINT64_MAX) {
        FAIL("latency tracker not reset");
        return;
    }
    if (eai_min_obs_health_check(&obs) != EAI_HEALTH_OK) { FAIL("fresh obs not healthy"); return; }
    PASS();
}

static void test_counters_accumulate_independently(void)
{
    TEST(counters_accumulate_independently);
    eai_min_obs_lite_t obs;
    eai_min_obs_init(&obs);
    if (eai_min_obs_counter_get(&obs, "requests") != 0) { FAIL("unknown counter not 0"); return; }
    if (eai_min_obs_counter_inc(&obs, "requests", 5) != EAI_OK ||
        eai_min_obs_counter_inc(&obs, "requests", 7) != EAI_OK ||
        eai_min_obs_counter_inc(&obs, "drops", 0) != EAI_OK) {
        FAIL("counter_inc failed");
        return;
    }
    if (eai_min_obs_counter_get(&obs, "requests") != 12) { FAIL("requests not 12"); return; }
    if (eai_min_obs_counter_get(&obs, "drops") != 0 || obs.counter_count != 2) {
        FAIL("zero increment did not create its own counter");
        return;
    }
    if (eai_min_obs_counter_get(&obs, "request") != 0) { FAIL("prefix matched a counter"); return; }
    PASS();
}

static void test_counter_capacity(void)
{
    TEST(counter_capacity);
    eai_min_obs_lite_t obs;
    eai_min_obs_init(&obs);
    char name[16];
    for (int i = 0; i < EAI_OBS_LITE_MAX_COUNTERS; i++) {
        snprintf(name, sizeof(name), "c%02d", i);
        if (eai_min_obs_counter_inc(&obs, name, (uint64_t)i + 1) != EAI_OK) {
            FAIL("counter below capacity rejected");
            return;
        }
    }
    if (obs.counter_count != EAI_OBS_LITE_MAX_COUNTERS) { FAIL("wrong count at capacity"); return; }
    if (eai_min_obs_counter_inc(&obs, "one_too_many", 1) != EAI_ERR_NOMEM) {
        FAIL("counter past capacity accepted");
        return;
    }
    if (obs.counter_count != EAI_OBS_LITE_MAX_COUNTERS ||
        eai_min_obs_counter_get(&obs, "one_too_many") != 0) {
        FAIL("rejected counter was stored");
        return;
    }
    /* Existing counters still increment when the table is full. */
    if (eai_min_obs_counter_inc(&obs, "c31", 10) != EAI_OK ||
        eai_min_obs_counter_get(&obs, "c31") != 42 ||
        eai_min_obs_counter_get(&obs, "c00") != 1) {
        FAIL("existing counter not updated when full");
        return;
    }
    PASS();
}

static void test_latency_statistics(void)
{
    TEST(latency_statistics);
    eai_min_obs_lite_t obs;
    eai_min_obs_init(&obs);
    const uint64_t samples[] = { 300, 100, 500, 201 };
    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
        if (eai_min_obs_record_latency(&obs, samples[i]) != EAI_OK) { FAIL("record failed"); return; }
    }
    const eai_latency_tracker_t *lt = &obs.inference_latency;
    if (lt->last_us != 201 || lt->min_us != 100 || lt->max_us != 500 ||
        lt->total_us != 1101 || lt->sample_count != 4) {
        FAIL("wrong last/min/max/total/count");
        return;
    }
    if (lt->avg_us != 275) { FAIL("avg not integer mean 1101/4 = 275"); return; }
    /* Every recorded latency counts one inference. */
    if (eai_min_obs_counter_get(&obs, "inference_count") != 4) {
        FAIL("inference_count not 4");
        return;
    }
    /* A zero-latency sample becomes the new minimum. */
    eai_min_obs_record_latency(&obs, 0);
    if (lt->min_us != 0 || lt->avg_us != 220) { FAIL("zero sample not handled"); return; }
    PASS();
}

/* ---- health classification ---- */

static void test_health_temperature_thresholds(void)
{
    TEST(health_temperature_thresholds);
    eai_min_obs_lite_t obs;
    eai_min_obs_init(&obs);
    struct { float t; eai_health_status_t h; } cases[] = {
        { 75.0f, EAI_HEALTH_OK },
        { 75.5f, EAI_HEALTH_DEGRADED },
        { 90.0f, EAI_HEALTH_DEGRADED },
        { 90.5f, EAI_HEALTH_CRITICAL },
        { -20.0f, EAI_HEALTH_OK },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        obs.cpu_temp_c = cases[i].t;
        if (eai_min_obs_health_check(&obs) != cases[i].h) {
            printf("(%.1fC -> %d, want %d) ", cases[i].t,
                   (int)eai_min_obs_health_check(&obs), (int)cases[i].h);
            FAIL("wrong temperature health");
            return;
        }
    }
    PASS();
}

static void test_health_memory_thresholds(void)
{
    TEST(health_memory_thresholds);
    eai_min_obs_lite_t obs;
    eai_min_obs_init(&obs);
    obs.memory_total_bytes = 1000;
    struct { uint64_t used; eai_health_status_t h; } cases[] = {
        { 0,    EAI_HEALTH_OK },
        { 800,  EAI_HEALTH_OK },        /* exactly 80% */
        { 801,  EAI_HEALTH_DEGRADED },
        { 950,  EAI_HEALTH_DEGRADED },  /* exactly 95% */
        { 951,  EAI_HEALTH_CRITICAL },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        obs.memory_used_bytes = cases[i].used;
        if (eai_min_obs_health_check(&obs) != cases[i].h) {
            printf("(%llu/1000 -> %d, want %d) ", (unsigned long long)cases[i].used,
                   (int)eai_min_obs_health_check(&obs), (int)cases[i].h);
            FAIL("wrong memory health");
            return;
        }
    }
    /* Memory pressure outranks a merely warm CPU. */
    obs.cpu_temp_c = 80.0f;
    if (eai_min_obs_health_check(&obs) != EAI_HEALTH_CRITICAL) {
        FAIL("warm CPU masked critical memory");
        return;
    }
    /* Unknown total (0) skips the memory check rather than dividing by zero. */
    obs.cpu_temp_c = 40.0f;
    obs.memory_total_bytes = 0;
    if (eai_min_obs_health_check(&obs) != EAI_HEALTH_OK) { FAIL("zero total not ignored"); return; }
    PASS();
}

static void test_health_error_rate(void)
{
    TEST(health_error_rate);
    struct { uint64_t infer, errors; eai_health_status_t h; } cases[] = {
        { 10, 10, EAI_HEALTH_OK },        /* too few inferences to judge */
        { 11,  1, EAI_HEALTH_OK },
        { 11,  2, EAI_HEALTH_DEGRADED },
        { 20,  2, EAI_HEALTH_OK },        /* exactly 10% */
        { 20,  3, EAI_HEALTH_DEGRADED },
        { 1000, 0, EAI_HEALTH_OK },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        eai_min_obs_lite_t obs;
        eai_min_obs_init(&obs);
        eai_min_obs_counter_inc(&obs, "inference_count", cases[i].infer);
        if (cases[i].errors) eai_min_obs_counter_inc(&obs, "error_count", cases[i].errors);
        if (eai_min_obs_health_check(&obs) != cases[i].h) {
            printf("(%llu errors / %llu -> %d) ", (unsigned long long)cases[i].errors,
                   (unsigned long long)cases[i].infer, (int)eai_min_obs_health_check(&obs));
            FAIL("wrong error-rate health");
            return;
        }
    }
    PASS();
}

static void test_uptime(void)
{
    TEST(uptime);
    eai_min_obs_lite_t obs;
    eai_min_obs_init(&obs);
    /* Pretend the system started 5 s ago; allow a generous margin for a slow host. */
    obs.start_time_ms -= 5000;
    uint64_t up = eai_min_obs_uptime_ms(&obs);
    if (up < 5000 || up > 5000 + 60000) { FAIL("uptime not measured from start_time_ms"); return; }
    PASS();
}

/* ---- edge cases / error paths ---- */

static void test_null_and_uninitialized_guards(void)
{
    TEST(null_and_uninitialized_guards);
    if (eai_min_obs_init(NULL) != EAI_ERR_INVALID ||
        eai_min_obs_counter_inc(NULL, "x", 1) != EAI_ERR_INVALID ||
        eai_min_obs_record_latency(NULL, 1) != EAI_ERR_INVALID ||
        eai_min_obs_update_system(NULL) != EAI_ERR_INVALID) {
        FAIL("NULL obs accepted");
        return;
    }
    eai_min_obs_lite_t obs;
    eai_min_obs_init(&obs);
    if (eai_min_obs_counter_inc(&obs, NULL, 1) != EAI_ERR_INVALID || obs.counter_count != 0) {
        FAIL("NULL name accepted");
        return;
    }
    if (eai_min_obs_counter_get(NULL, "x") != 0 || eai_min_obs_counter_get(&obs, NULL) != 0) {
        FAIL("NULL counter_get not 0");
        return;
    }
    if (eai_min_obs_update_system(&obs) != EAI_OK) { FAIL("update_system failed"); return; }
    if (eai_min_obs_health_check(NULL) != EAI_HEALTH_UNKNOWN || eai_min_obs_uptime_ms(NULL) != 0) {
        FAIL("NULL health/uptime");
        return;
    }
    memset(&obs, 0, sizeof(obs));
    if (eai_min_obs_health_check(&obs) != EAI_HEALTH_UNKNOWN || eai_min_obs_uptime_ms(&obs) != 0) {
        FAIL("uninitialized obs reported health or uptime");
        return;
    }
    eai_min_obs_dump(NULL);  /* must not crash */
    PASS();
}

static void test_dump_runs(void)
{
    TEST(dump_runs);
    eai_min_obs_lite_t obs;
    eai_min_obs_init(&obs);
    eai_min_obs_dump(&obs);  /* no samples: min printed as 0 */
    eai_min_obs_record_latency(&obs, 1234);
    eai_min_obs_counter_inc(&obs, "error_count", 1);
    obs.memory_total_bytes = 2048;
    obs.memory_used_bytes = 1024;
    obs.cpu_temp_c = 55.0f;
    eai_min_obs_dump(&obs);
    PASS();
}

int main(void)
{
    printf("=== EAI Min Observability Lite Tests ===\n");

    test_init_state();
    test_counters_accumulate_independently();
    test_counter_capacity();
    test_latency_statistics();
    test_health_temperature_thresholds();
    test_health_memory_thresholds();
    test_health_error_rate();
    test_uptime();
    test_null_and_uninitialized_guards();
    test_dump_runs();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
