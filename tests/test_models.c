// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_models.c
 * @brief Unit tests for the compiled EAI model catalog (eai_models)
 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "eai/common.h"
#include "models.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while (0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while (0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while (0)

static void test_model_catalog_invariants(void)
{
    TEST(model_catalog_invariants);
    if (EAI_MODEL_COUNT <= 0) { FAIL("EAI_MODEL_COUNT <= 0"); return; }

    for (int i = 0; i < EAI_MODEL_COUNT; i++) {
        const eai_model_info_t *m = &EAI_MODELS[i];
        if (!m->name || m->name[0] == '\0') { FAIL("empty model name"); return; }
        if (!m->family || m->family[0] == '\0') { FAIL("empty family"); return; }
        if (!m->target_hardware || m->target_hardware[0] == '\0') {
            FAIL("empty target_hardware"); return;
        }
        if (!m->gguf_file || m->gguf_file[0] == '\0') { FAIL("empty gguf_file"); return; }
        if (m->ram_mb == 0 || m->storage_mb == 0 || m->param_count_m == 0) {
            FAIL("zero resource or param count"); return;
        }
        for (int j = i + 1; j < EAI_MODEL_COUNT; j++) {
            if (strcmp(m->name, EAI_MODELS[j].name) == 0) {
                FAIL("duplicate model name"); return;
            }
        }
    }
    PASS();
}

static void test_model_find_by_name(void)
{
    TEST(model_find_by_name);
    const eai_model_info_t *m = eai_model_find("phi-mini-q4");
    if (!m) { FAIL("phi-mini-q4 not found"); return; }
    if (strcmp(m->family, "Phi") != 0 || m->param_count_m != 3800 ||
        m->ram_mb != 2048 || m->storage_mb != 2300) {
        FAIL("unexpected phi-mini-q4 metadata"); return;
    }

    const eai_model_info_t *tiny = eai_model_find("tinyllama-1.1b-q2k");
    if (!tiny || tiny->ram_mb != 80 || tiny->tier != EAI_MODEL_TIER_MICRO) {
        FAIL("unexpected tinyllama-1.1b-q2k metadata"); return;
    }
    PASS();
}

static void test_model_find_null_and_missing(void)
{
    TEST(model_find_null_and_missing);
    if (eai_model_find(NULL) != NULL) { FAIL("NULL should return NULL"); return; }
    if (eai_model_find("") != NULL) { FAIL("empty string should return NULL"); return; }
    if (eai_model_find("gpt-4") != NULL) { FAIL("unknown model should return NULL"); return; }
    PASS();
}

static void test_model_find_by_tier(void)
{
    TEST(model_find_by_tier);
    const eai_model_info_t *micro = eai_model_find_by_tier(EAI_MODEL_TIER_MICRO);
    if (!micro || micro->tier != EAI_MODEL_TIER_MICRO ||
        strcmp(micro->name, "tinyllama-1.1b-q2k") != 0) {
        FAIL("wrong MICRO tier model"); return;
    }

    const eai_model_info_t *tiny = eai_model_find_by_tier(EAI_MODEL_TIER_TINY);
    if (!tiny || tiny->tier != EAI_MODEL_TIER_TINY) {
        FAIL("wrong TINY tier model"); return;
    }

    const eai_model_info_t *small_m = eai_model_find_by_tier(EAI_MODEL_TIER_SMALL);
    if (!small_m || small_m->tier != EAI_MODEL_TIER_SMALL) {
        FAIL("wrong SMALL tier model"); return;
    }

    const eai_model_info_t *med = eai_model_find_by_tier(EAI_MODEL_TIER_MEDIUM);
    if (!med || med->tier != EAI_MODEL_TIER_MEDIUM) {
        FAIL("wrong MEDIUM tier model"); return;
    }

    const eai_model_info_t *large = eai_model_find_by_tier(EAI_MODEL_TIER_LARGE);
    if (!large || large->tier != EAI_MODEL_TIER_LARGE) {
        FAIL("wrong LARGE tier model"); return;
    }

    if (eai_model_find_by_tier((eai_model_tier_t)99) != NULL) {
        FAIL("invalid tier should return NULL"); return;
    }
    PASS();
}

static void test_model_best_fit_boundaries(void)
{
    TEST(model_best_fit_boundaries);
    const eai_model_info_t *m = eai_model_find_best_fit(8192, 8192);
    if (!m || strcmp(m->name, "llama-3.2-8b-q4") != 0) {
        FAIL("expected llama-3.2-8b-q4 for 8GB/8GB"); return;
    }

    /* phi-mini-q4 needs 2048 MB RAM and 2300 MB storage (3800M params). */
    m = eai_model_find_best_fit(2048, 2300);
    if (!m || strcmp(m->name, "phi-mini-q4") != 0) {
        FAIL("expected phi-mini-q4 at exact 2048/2300 boundary"); return;
    }

    /* 1 MB short on storage must disqualify phi-mini-q4 and pick phi-2-q4 (2700M). */
    m = eai_model_find_best_fit(2048, 2299);
    if (!m || strcmp(m->name, "phi-2-q4") != 0) {
        FAIL("storage boundary not enforced in best_fit"); return;
    }

    /* Smallest model fits at exact 80 MB RAM / 60 MB storage. */
    m = eai_model_find_best_fit(80, 60);
    if (!m || strcmp(m->name, "tinyllama-1.1b-q2k") != 0) {
        FAIL("expected tinyllama-1.1b-q2k at 80/60 boundary"); return;
    }

    if (eai_model_find_best_fit(79, 60) != NULL ||
        eai_model_find_best_fit(80, 59) != NULL ||
        eai_model_find_best_fit(10, 10) != NULL) {
        FAIL("expected NULL when below minimum RAM or storage"); return;
    }
    PASS();
}

static void test_model_enums(void)
{
    TEST(model_enums);
    if (EAI_MODEL_TIER_MICRO != 0 || EAI_MODEL_TIER_TINY != 1 ||
        EAI_MODEL_TIER_SMALL != 2 || EAI_MODEL_TIER_MEDIUM != 3 ||
        EAI_MODEL_TIER_LARGE != 4) {
        FAIL("unexpected eai_model_tier_t values"); return;
    }
    if (EAI_QUANT_F32 != 0 || EAI_QUANT_Q4_0 != 6 || EAI_QUANT_IQ2 != 9) {
        FAIL("unexpected eai_quant_t values"); return;
    }
    PASS();
}

static void test_model_find_exact_match_only(void)
{
    TEST(model_find_exact_match_only);
    /* Every catalog row is reachable by its own name and only by it. */
    for (int i = 0; i < EAI_MODEL_COUNT; i++) {
        if (eai_model_find(EAI_MODELS[i].name) != &EAI_MODELS[i]) {
            FAIL("catalog row not returned for its own name"); return;
        }
    }
    if (eai_model_find("phi-mini") != NULL) { FAIL("prefix matched"); return; }
    if (eai_model_find("phi-mini-q4x") != NULL) { FAIL("longer name matched"); return; }
    if (eai_model_find("PHI-MINI-Q4") != NULL) { FAIL("match is not case-sensitive"); return; }
    PASS();
}

static void test_model_find_by_tier_returns_first_row(void)
{
    TEST(model_find_by_tier_returns_first_row);
    /* find_by_tier returns the first catalog row of that tier, so the
     * catalog order decides which model a tier lookup recommends. */
    for (int t = EAI_MODEL_TIER_MICRO; t <= EAI_MODEL_TIER_LARGE; t++) {
        const eai_model_info_t *expect = NULL;
        for (int i = 0; i < EAI_MODEL_COUNT && !expect; i++)
            if (EAI_MODELS[i].tier == (eai_model_tier_t)t) expect = &EAI_MODELS[i];
        if (eai_model_find_by_tier((eai_model_tier_t)t) != expect) {
            FAIL("tier lookup did not return the first row of the tier"); return;
        }
    }
    const eai_model_info_t *tiny = eai_model_find_by_tier(EAI_MODEL_TIER_TINY);
    if (!tiny || strcmp(tiny->name, "phi-1.5-q4") != 0) { FAIL("TINY first row"); return; }
    const eai_model_info_t *large = eai_model_find_by_tier(EAI_MODEL_TIER_LARGE);
    if (!large || strcmp(large->name, "llama-3.2-8b-q4") != 0) { FAIL("LARGE first row"); return; }
    PASS();
}

static void test_model_best_fit_is_largest_that_fits(void)
{
    TEST(model_best_fit_is_largest_that_fits);
    /* Check best_fit against every catalog boundary: the result must fit
     * both budgets, and no fitting row may have more parameters. */
    for (int a = 0; a < EAI_MODEL_COUNT; a++) {
        for (int b = 0; b < EAI_MODEL_COUNT; b++) {
            for (int d = -1; d <= 0; d++) {
                uint32_t ram = EAI_MODELS[a].ram_mb + (uint32_t)d;
                uint32_t sto = EAI_MODELS[b].storage_mb + (uint32_t)d;
                const eai_model_info_t *m = eai_model_find_best_fit(ram, sto);
                uint32_t best_params = 0;
                for (int i = 0; i < EAI_MODEL_COUNT; i++) {
                    if (EAI_MODELS[i].ram_mb <= ram && EAI_MODELS[i].storage_mb <= sto &&
                        EAI_MODELS[i].param_count_m > best_params)
                        best_params = EAI_MODELS[i].param_count_m;
                }
                if (best_params == 0) {
                    if (m != NULL) { FAIL("returned a model when none fits"); return; }
                    continue;
                }
                if (!m) { FAIL("returned NULL although a model fits"); return; }
                if (m->ram_mb > ram || m->storage_mb > sto) {
                    FAIL("returned a model over budget"); return;
                }
                if (m->param_count_m != best_params) {
                    FAIL("did not return the largest fitting model"); return;
                }
            }
        }
    }
    if (eai_model_find_best_fit(0, 0) != NULL) { FAIL("0/0 budget"); return; }
    if (eai_model_find_best_fit(UINT32_MAX, UINT32_MAX) == NULL) { FAIL("max budget"); return; }
    PASS();
}

/* eai_model_list writes to stderr; capture it into a file in the working
 * directory and check every row is printed. Runs last: stderr stays on the
 * capture file until main closes it. */
static void test_model_list_prints_every_row(void)
{
    TEST(model_list_prints_every_row);
    char path[80];
    FILE *fp = NULL;
    for (unsigned attempt = 0; attempt < 1000u && !fp; attempt++) {
        snprintf(path, sizeof path, "test_models_list_%lu_%u.txt",
                 (unsigned long)time(NULL), attempt);
        fp = fopen(path, "wbx");
    }
    if (!fp) { FAIL("cannot create capture file"); return; }
    fclose(fp);

    if (!freopen(path, "w", stderr)) { remove(path); FAIL("stderr redirect failed"); return; }
    eai_model_list();
    fflush(stderr);

    static char out[8192];
    size_t n = 0;
    fp = fopen(path, "rb");
    if (fp) { n = fread(out, 1, sizeof out - 1, fp); fclose(fp); }
    out[n] = '\0';
    fclose(stderr);
    remove(path);

    char header[64];
    snprintf(header, sizeof header, "EAI Model Registry (%d models)", EAI_MODEL_COUNT);
    if (!strstr(out, header)) { FAIL("header with model count missing"); return; }
    for (int i = 0; i < EAI_MODEL_COUNT; i++) {
        if (!strstr(out, EAI_MODELS[i].name)) { FAIL("model row missing"); return; }
    }
    /* Rows carry the tier label and RAM column (tier_str + format). */
    if (!strstr(out, " 80MB") || !strstr(out, "micro ") || !strstr(out, "tiny ") ||
        !strstr(out, "small ") || !strstr(out, "medium") || !strstr(out, "large ")) {
        FAIL("tier or RAM columns missing"); return;
    }
    if (strstr(out, " ?     ")) { FAIL("unknown tier label printed"); return; }
    PASS();
}

int main(void)
{
    printf("=== EAI Model Catalog Tests ===\n");
    test_model_catalog_invariants();
    test_model_find_by_name();
    test_model_find_null_and_missing();
    test_model_find_by_tier();
    test_model_best_fit_boundaries();
    test_model_enums();
    test_model_find_exact_match_only();
    test_model_find_by_tier_returns_first_row();
    test_model_best_fit_is_largest_that_fits();
    test_model_list_prints_every_row();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
