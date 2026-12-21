// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_models.c
 * @brief Unit tests for the compiled EAI model catalog (eai_models)
 */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#ifdef _WIN32
#include <io.h>
#define eai_dup    _dup
#define eai_dup2   _dup2
#define eai_fileno _fileno
#define eai_close  _close
#else
#include <unistd.h>
#define eai_dup    dup
#define eai_dup2   dup2
#define eai_fileno fileno
#define eai_close  close
#endif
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

static void test_model_find_all_case_sensitive(void)
{
    TEST(model_find_all_case_sensitive);
    for (int i = 0; i < EAI_MODEL_COUNT; i++) {
        const eai_model_info_t *want = &EAI_MODELS[i];
        const eai_model_info_t *got = eai_model_find(want->name);
        if (got != want) {
            FAIL("eai_model_find did not return exact catalog row");
            return;
        }
        char wrong_case[128];
        strncpy(wrong_case, want->name, sizeof(wrong_case) - 1);
        wrong_case[sizeof(wrong_case) - 1] = '\0';
        for (size_t k = 0; wrong_case[k] != '\0'; k++) {
            if (islower((unsigned char)wrong_case[k])) {
                wrong_case[k] = (char)toupper((unsigned char)wrong_case[k]);
                break;
            }
        }
        if (strcmp(wrong_case, want->name) != 0 && eai_model_find(wrong_case) != NULL) {
            FAIL("eai_model_find matched wrong case");
            return;
        }
    }
    PASS();
}

static const eai_model_info_t *ref_best_fit(uint32_t ram_mb, uint32_t storage_mb)
{
    const eai_model_info_t *best = NULL;
    for (int i = 0; i < EAI_MODEL_COUNT; i++) {
        if (EAI_MODELS[i].ram_mb <= ram_mb && EAI_MODELS[i].storage_mb <= storage_mb) {
            if (!best || EAI_MODELS[i].param_count_m > best->param_count_m) {
                best = &EAI_MODELS[i];
            }
        }
    }
    return best;
}

static void test_model_best_fit_all_catalog_boundaries(void)
{
    TEST(model_best_fit_all_catalog_boundaries);
    for (int i = 0; i < EAI_MODEL_COUNT; i++) {
        uint32_t r = EAI_MODELS[i].ram_mb;
        uint32_t s = EAI_MODELS[i].storage_mb;
        uint32_t ram_pts[2] = { r, r > 0 ? r - 1 : 0 };
        uint32_t sto_pts[2] = { s, s > 0 ? s - 1 : 0 };
        for (int ri = 0; ri < 2; ri++) {
            for (int si = 0; si < 2; si++) {
                const eai_model_info_t *got  = eai_model_find_best_fit(ram_pts[ri], sto_pts[si]);
                const eai_model_info_t *want = ref_best_fit(ram_pts[ri], sto_pts[si]);
                if (got != want) {
                    FAIL("best_fit disagreed with independent search at catalog boundary");
                    return;
                }
            }
        }
    }
    PASS();
}

static const char *expected_tier_label(eai_model_tier_t t)
{
    switch (t) {
    case EAI_MODEL_TIER_MICRO:  return "micro";
    case EAI_MODEL_TIER_TINY:   return "tiny";
    case EAI_MODEL_TIER_SMALL:  return "small";
    case EAI_MODEL_TIER_MEDIUM: return "medium";
    case EAI_MODEL_TIER_LARGE:  return "large";
    default:                    return "?";
    }
}

static void test_model_list_output(void)
{
    TEST(model_list_output);
    fflush(stderr);
    int saved_fd = eai_dup(eai_fileno(stderr));
    if (saved_fd < 0) { FAIL("dup stderr failed"); return; }

    FILE *tmp = tmpfile();
    if (!tmp) { eai_close(saved_fd); FAIL("tmpfile failed"); return; }

    if (eai_dup2(eai_fileno(tmp), eai_fileno(stderr)) < 0) {
        fclose(tmp);
        eai_close(saved_fd);
        FAIL("dup2 stderr failed");
        return;
    }

    eai_model_list();
    fflush(stderr);

    eai_dup2(saved_fd, eai_fileno(stderr));
    eai_close(saved_fd);

    char buf[8192];
    fseek(tmp, 0, SEEK_SET);
    size_t n = fread(buf, 1, sizeof(buf) - 1, tmp);
    buf[n] = '\0';
    fclose(tmp);

    char header[64];
    snprintf(header, sizeof(header), "EAI Model Registry (%d models)", EAI_MODEL_COUNT);
    if (!strstr(buf, header) || !strstr(buf, "Hardware") || !strstr(buf, "LoRA")) {
        FAIL("eai_model_list missing header or columns");
        return;
    }

    for (int i = 0; i < EAI_MODEL_COUNT; i++) {
        const eai_model_info_t *m = &EAI_MODELS[i];
        const char *line = strstr(buf, m->name);
        if (!line) { FAIL("eai_model_list missing model name"); return; }
        const char *eol = strchr(line, '\n');
        size_t line_len = eol ? (size_t)(eol - line) : strlen(line);
        char row[512];
        if (line_len >= sizeof(row)) line_len = sizeof(row) - 1;
        memcpy(row, line, line_len);
        row[line_len] = '\0';

        char ram_tok[32], sto_tok[32];
        snprintf(ram_tok, sizeof(ram_tok), "%uMB", m->ram_mb);
        snprintf(sto_tok, sizeof(sto_tok), "%uMB", m->storage_mb);
        if (!strstr(row, m->family) ||
            !strstr(row, ram_tok) ||
            !strstr(row, sto_tok) ||
            !strstr(row, expected_tier_label(m->tier)) ||
            !strstr(row, m->lora_supported ? "yes" : "no")) {
            FAIL("eai_model_list row missing expected field");
            return;
        }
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

int main(void)
{
    printf("=== EAI Model Catalog Tests ===\n");
    test_model_catalog_invariants();
    test_model_find_by_name();
    test_model_find_null_and_missing();
    test_model_find_by_tier();
    test_model_best_fit_boundaries();
    test_model_find_all_case_sensitive();
    test_model_best_fit_all_catalog_boundaries();
    test_model_list_output();
    test_model_enums();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
