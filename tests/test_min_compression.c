// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
//
// Unit tests for min/src/compression.c: quantization recommendation,
// size/quality/speed estimates, pruning threshold and the analyze pipeline.
// Negative enum values, param_count_m == 0 in analyze and uint32_t
// wraparound on very large models are deliberately not pinned here: their
// behaviour is being changed by a separate fix.

#include <stdio.h>
#include <string.h>
#include "eai/common.h"
#include "eai_min/compression.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static int near(float a, float b)
{
    float d = a - b;
    if (d < 0.0f) d = -d;
    return d < 1e-4f;
}

/* 1000M parameters -> 4000 MB at F32 in every test below. */
#define PARAMS_M 1000u

/* ---- functionality ---- */

static void test_init_sets_defaults(void)
{
    TEST(init_sets_defaults);
    eai_min_compression_t comp;
    memset(&comp, 0xA5, sizeof(comp));
    if (eai_min_compress_init(&comp) != EAI_OK) { FAIL("init failed"); return; }
    if (comp.recommended_quant != EAI_QUANT_LEVEL_Q4_0) { FAIL("default quant not Q4_0"); return; }
    if (comp.pruning_threshold != 0.0f || comp.param_count_m != 0 ||
        comp.original_size_mb != 0 || comp.available_ram_mb != 0 ||
        comp.available_storage_mb != 0 || comp.stats.size_ratio != 0.0f ||
        comp.stats.quality_ratio != 0.0f || comp.stats.speed_ratio != 0.0f) {
        FAIL("init left stale fields");
        return;
    }
    PASS();
}

static void test_quant_level_str_all_levels(void)
{
    TEST(quant_level_str_all_levels);
    static const char *names[] = {
        "F32", "F16", "Q8_0", "Q5_1", "Q5_0", "Q4_1", "Q4_0", "Q3_K", "Q2_K", "IQ2"
    };
    for (int i = 0; i <= (int)EAI_QUANT_LEVEL_IQ2; i++) {
        const char *s = eai_quant_level_str((eai_quant_level_t)i);
        if (!s || strcmp(s, names[i]) != 0) { FAIL("wrong level name"); return; }
    }
    if (strcmp(eai_quant_level_str((eai_quant_level_t)(EAI_QUANT_LEVEL_IQ2 + 1)), "UNKNOWN") != 0) {
        FAIL("out-of-range level not UNKNOWN");
        return;
    }
    PASS();
}

static void test_estimate_size_per_level(void)
{
    TEST(estimate_size_per_level);
    struct { eai_quant_level_t q; uint32_t mb; } cases[] = {
        { EAI_QUANT_LEVEL_F32,  4000 },
        { EAI_QUANT_LEVEL_F16,  2000 },
        { EAI_QUANT_LEVEL_Q8_0, 1000 },
        { EAI_QUANT_LEVEL_Q5_1,  800 },
        { EAI_QUANT_LEVEL_Q4_0,  600 },
        { EAI_QUANT_LEVEL_Q3_K,  500 },
        { EAI_QUANT_LEVEL_Q2_K,  400 },
        { EAI_QUANT_LEVEL_IQ2,   320 },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        if (eai_min_compress_estimate_size(PARAMS_M, cases[i].q) != cases[i].mb) {
            printf("(level %s) ", eai_quant_level_str(cases[i].q));
            FAIL("wrong size estimate");
            return;
        }
    }
    if (eai_min_compress_estimate_size(0, EAI_QUANT_LEVEL_F32) != 0) {
        FAIL("zero params not zero size");
        return;
    }
    PASS();
}

static void test_quality_and_speed_ordering(void)
{
    TEST(quality_and_speed_ordering);
    if (!near(eai_min_compress_estimate_quality(EAI_QUANT_LEVEL_F32), 1.0f) ||
        !near(eai_min_compress_estimate_speedup(EAI_QUANT_LEVEL_F32), 1.0f)) {
        FAIL("F32 is not the 1.0 quality/speed baseline");
        return;
    }
    if (!near(eai_min_compress_estimate_quality(EAI_QUANT_LEVEL_Q4_0), 0.92f) ||
        !near(eai_min_compress_estimate_speedup(EAI_QUANT_LEVEL_Q4_0), 4.0f) ||
        !near(eai_min_compress_estimate_quality(EAI_QUANT_LEVEL_IQ2), 0.78f) ||
        !near(eai_min_compress_estimate_speedup(EAI_QUANT_LEVEL_IQ2), 5.5f)) {
        FAIL("wrong Q4_0/IQ2 quality or speed");
        return;
    }
    /* More aggressive quantization never gains quality and never loses speed. */
    for (int i = 1; i <= (int)EAI_QUANT_LEVEL_IQ2; i++) {
        if (eai_min_compress_estimate_quality((eai_quant_level_t)i) >
            eai_min_compress_estimate_quality((eai_quant_level_t)(i - 1))) {
            FAIL("quality increases with compression");
            return;
        }
        if (eai_min_compress_estimate_speedup((eai_quant_level_t)i) <
            eai_min_compress_estimate_speedup((eai_quant_level_t)(i - 1))) {
            FAIL("speedup decreases with compression");
            return;
        }
    }
    PASS();
}

/* recommend_quant picks the least compressed level whose size plus 20%
 * runtime overhead fits in RAM. */
static void test_recommend_quant_ram_boundaries(void)
{
    TEST(recommend_quant_ram_boundaries);
    struct { uint32_t ram; eai_quant_level_t q; } cases[] = {
        { 100000, EAI_QUANT_LEVEL_F32  },
        {   4800, EAI_QUANT_LEVEL_F32  },  /* 4000 + 800: exact fit */
        {   4799, EAI_QUANT_LEVEL_F16  },  /* one short of F32 */
        {   2400, EAI_QUANT_LEVEL_F16  },  /* 2000 + 400: exact fit */
        {   2399, EAI_QUANT_LEVEL_Q8_0 },
        {    720, EAI_QUANT_LEVEL_Q4_0 },  /* 600 + 120: exact fit */
        {    719, EAI_QUANT_LEVEL_Q3_K },
        {    384, EAI_QUANT_LEVEL_IQ2  },  /* 320 + 64: exact fit */
        {    383, EAI_QUANT_LEVEL_IQ2  },  /* nothing fits: falls back to IQ2 */
        {      0, EAI_QUANT_LEVEL_IQ2  },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        eai_quant_level_t got = eai_min_compress_recommend_quant(cases[i].ram, PARAMS_M);
        if (got != cases[i].q) {
            printf("(ram %u got %s want %s) ", cases[i].ram,
                   eai_quant_level_str(got), eai_quant_level_str(cases[i].q));
            FAIL("wrong recommendation");
            return;
        }
    }
    PASS();
}

static void test_pruning_threshold(void)
{
    TEST(pruning_threshold);
    if (eai_min_compress_pruning_threshold(1000, 0) != 0.0f) { FAIL("zero model size"); return; }
    if (eai_min_compress_pruning_threshold(1000, 1000) != 0.0f) { FAIL("exact fit pruned"); return; }
    if (eai_min_compress_pruning_threshold(2000, 1000) != 0.0f) { FAIL("spare RAM pruned"); return; }
    /* Half the model fits: 50% reduction needed, scaled by 0.8. */
    if (!near(eai_min_compress_pruning_threshold(500, 1000), 0.4f)) { FAIL("500/1000 not 0.4"); return; }
    if (!near(eai_min_compress_pruning_threshold(999, 1000), 0.0008f)) { FAIL("999/1000 not 0.0008"); return; }
    /* No RAM at all: full reduction, still below the 0.9 cap. */
    if (!near(eai_min_compress_pruning_threshold(0, 1000), 0.8f)) { FAIL("0/1000 not 0.8"); return; }
    PASS();
}

/* ---- integration: analyze ties recommend/estimate/pruning together ---- */

static void test_analyze_fits_at_f32(void)
{
    TEST(analyze_fits_at_f32);
    eai_min_compression_t comp;
    eai_min_compress_init(&comp);
    if (eai_min_compress_analyze(&comp, PARAMS_M, 8192, 16384) != EAI_OK) { FAIL("analyze failed"); return; }
    if (comp.param_count_m != PARAMS_M || comp.available_ram_mb != 8192 ||
        comp.available_storage_mb != 16384 || comp.original_size_mb != 4000) {
        FAIL("inputs not recorded");
        return;
    }
    if (comp.recommended_quant != EAI_QUANT_LEVEL_F32 || !near(comp.stats.size_ratio, 1.0f) ||
        !near(comp.stats.quality_ratio, 1.0f) || !near(comp.stats.speed_ratio, 1.0f) ||
        comp.pruning_threshold != 0.0f) {
        FAIL("wrong F32 analysis");
        return;
    }
    PASS();
}

static void test_analyze_quantizes_to_q4_0(void)
{
    TEST(analyze_quantizes_to_q4_0);
    eai_min_compression_t comp;
    eai_min_compress_init(&comp);
    if (eai_min_compress_analyze(&comp, PARAMS_M, 720, 2048) != EAI_OK) { FAIL("analyze failed"); return; }
    if (comp.recommended_quant != EAI_QUANT_LEVEL_Q4_0) { FAIL("not Q4_0"); return; }
    if (!near(comp.stats.size_ratio, 0.15f) || !near(comp.stats.quality_ratio, 0.92f) ||
        !near(comp.stats.speed_ratio, 4.0f)) {
        FAIL("wrong Q4_0 stats");
        return;
    }
    if (comp.pruning_threshold != 0.0f) { FAIL("pruned although Q4_0 fits"); return; }
    PASS();
}

static void test_analyze_recommends_pruning_when_iq2_too_big(void)
{
    TEST(analyze_recommends_pruning_when_iq2_too_big);
    eai_min_compression_t comp;
    eai_min_compress_init(&comp);
    if (eai_min_compress_analyze(&comp, PARAMS_M, 100, 2048) != EAI_OK) { FAIL("analyze failed"); return; }
    if (comp.recommended_quant != EAI_QUANT_LEVEL_IQ2) { FAIL("not IQ2"); return; }
    if (!near(comp.stats.size_ratio, 0.08f)) { FAIL("wrong IQ2 size ratio"); return; }
    /* IQ2 is 320 MB; 100 MB RAM needs 1 - 100/320 = 68.75% reduction -> 0.55. */
    if (!near(comp.pruning_threshold, 0.55f)) { FAIL("wrong pruning threshold"); return; }
    /* Reusing the struct for a roomy device clears the pruning advice. */
    if (eai_min_compress_analyze(&comp, PARAMS_M, 8192, 2048) != EAI_OK ||
        comp.recommended_quant != EAI_QUANT_LEVEL_F32 || comp.pruning_threshold != 0.0f) {
        FAIL("re-analyze kept stale result");
        return;
    }
    PASS();
}

/* ---- edge cases / error paths ---- */

static void test_null_and_out_of_range_guards(void)
{
    TEST(null_and_out_of_range_guards);
    if (eai_min_compress_init(NULL) != EAI_ERR_INVALID) { FAIL("init(NULL) accepted"); return; }
    if (eai_min_compress_analyze(NULL, PARAMS_M, 1024, 1024) != EAI_ERR_INVALID) {
        FAIL("analyze(NULL) accepted");
        return;
    }
    /* A level just past IQ2 is treated as Q4_0 for size and gets the
     * documented 0.0 quality / 1.0 speed fallbacks. */
    eai_quant_level_t past = (eai_quant_level_t)(EAI_QUANT_LEVEL_IQ2 + 1);
    if (eai_min_compress_estimate_size(PARAMS_M, past) != 600) { FAIL("past-end size not Q4_0"); return; }
    if (eai_min_compress_estimate_quality(past) != 0.0f) { FAIL("past-end quality not 0"); return; }
    if (eai_min_compress_estimate_speedup(past) != 1.0f) { FAIL("past-end speedup not 1"); return; }
    eai_min_compress_report(NULL);  /* must not crash */
    PASS();
}

static void test_report_runs_after_analyze(void)
{
    TEST(report_runs_after_analyze);
    eai_min_compression_t comp;
    eai_min_compress_init(&comp);
    eai_min_compress_analyze(&comp, PARAMS_M, 100, 2048);
    eai_min_compress_report(&comp);  /* prints the pruning line too */
    PASS();
}

int main(void)
{
    printf("=== EAI Min Compression Tests ===\n");

    test_init_sets_defaults();
    test_quant_level_str_all_levels();
    test_estimate_size_per_level();
    test_quality_and_speed_ordering();
    test_recommend_quant_ram_boundaries();
    test_pruning_threshold();
    test_analyze_fits_at_f32();
    test_analyze_quantizes_to_q4_0();
    test_analyze_recommends_pruning_when_iq2_too_big();
    test_null_and_out_of_range_guards();
    test_report_runs_after_analyze();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
