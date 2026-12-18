// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_config.c
 * @brief Unit tests for the compiled EAI configuration module (eai_common)
 */
#include <stdio.h>
#include <string.h>
#include "eai/common.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while (0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while (0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while (0)

static void test_config_init(void)
{
    TEST(config_init);
    eai_config_t cfg;
    if (eai_config_init(&cfg) != EAI_OK) { FAIL("init failed"); return; }
    if (cfg.variant != EAI_VARIANT_MIN || cfg.mode != EAI_MODE_LOCAL ||
        cfg.tool_count != 0 || cfg.connector_count != 0 ||
        cfg.observability || cfg.policy.cloud_fallback) {
        FAIL("unexpected default config fields"); return;
    }
    if (eai_config_init(NULL) != EAI_ERR_INVALID) {
        FAIL("NULL init should return EAI_ERR_INVALID"); return;
    }
    PASS();
}

static void test_config_load_profiles_and_free(void)
{
    TEST(config_load_profiles_and_free);
    eai_config_t cfg;

    eai_config_init(&cfg);
    if (eai_config_load_profile(&cfg, "smart-camera") != EAI_OK ||
        cfg.variant != EAI_VARIANT_FRAMEWORK || cfg.mode != EAI_MODE_LOCAL ||
        cfg.tool_count != 2 || !cfg.observability ||
        cfg.runtime_multi.provider_count != 1) {
        eai_config_free(&cfg);
        FAIL("smart-camera profile mismatch"); return;
    }
    eai_config_free(&cfg);
    if (cfg.tool_count != 0 || cfg.connector_count != 0 ||
        cfg.runtime_multi.provider_count != 0) {
        FAIL("config_free did not reset counts"); return;
    }

    eai_config_init(&cfg);
    if (eai_config_load_profile(&cfg, "mobile-edge") != EAI_OK ||
        cfg.variant != EAI_VARIANT_MIN || cfg.mode != EAI_MODE_HYBRID ||
        !cfg.runtime_single.provider ||
        strcmp(cfg.runtime_single.provider, "llama.cpp") != 0) {
        eai_config_free(&cfg);
        FAIL("mobile-edge profile mismatch"); return;
    }
    eai_config_free(&cfg);
    if (cfg.runtime_single.provider != NULL) {
        FAIL("config_free did not clear single provider"); return;
    }

    eai_config_init(&cfg);
    if (eai_config_load_profile(&cfg, "adaptive-edge") != EAI_OK ||
        !cfg.adaptive.enable_learning || cfg.tool_count != 7) {
        eai_config_free(&cfg);
        FAIL("adaptive-edge profile mismatch"); return;
    }
    eai_config_free(&cfg);

    eai_config_init(&cfg);
    if (eai_config_load_profile(&cfg, "bci-assistive") != EAI_OK ||
        cfg.variant != EAI_VARIANT_MIN || cfg.mode != EAI_MODE_LOCAL ||
        cfg.policy.cloud_fallback || !cfg.observability) {
        eai_config_free(&cfg);
        FAIL("bci-assistive profile mismatch"); return;
    }
    eai_config_free(&cfg);

    eai_config_init(&cfg);
    if (eai_config_load_profile(&cfg, "industrial-gateway") != EAI_OK ||
        cfg.variant != EAI_VARIANT_FRAMEWORK || cfg.mode != EAI_MODE_LOCAL ||
        cfg.runtime_multi.provider_count != 2 || cfg.connector_count != 3 ||
        cfg.tool_count != 3 || !cfg.observability) {
        eai_config_free(&cfg);
        FAIL("industrial-gateway profile mismatch"); return;
    }
    eai_config_free(&cfg);

    eai_config_init(&cfg);
    if (eai_config_load_profile(&cfg, "robot-controller") != EAI_OK ||
        cfg.variant != EAI_VARIANT_FRAMEWORK || cfg.mode != EAI_MODE_LOCAL ||
        cfg.runtime_multi.provider_count != 2 || cfg.connector_count != 2 ||
        cfg.tool_count != 2 || !cfg.observability) {
        eai_config_free(&cfg);
        FAIL("robot-controller profile mismatch"); return;
    }
    eai_config_free(&cfg);

    eai_config_init(&cfg);
    if (eai_config_load_profile(&cfg, "nonexistent") != EAI_ERR_NOT_FOUND ||
        eai_config_load_profile(&cfg, NULL) != EAI_ERR_INVALID ||
        eai_config_load_profile(NULL, "smart-camera") != EAI_ERR_INVALID) {
        FAIL("invalid profile lookup did not return expected error"); return;
    }
    PASS();
}

static void test_config_load_file_and_errors(void)
{
    TEST(config_load_file_and_errors);
    eai_config_t cfg;
    eai_config_init(&cfg);

    if (eai_config_load_file(&cfg, NULL) != EAI_ERR_INVALID ||
        eai_config_load_file(NULL, "missing.yaml") != EAI_ERR_INVALID) {
        FAIL("NULL load_file should return EAI_ERR_INVALID"); return;
    }
    if (eai_config_load_file(&cfg, "eai_test_does_not_exist_cfg.yaml") != EAI_ERR_IO) {
        FAIL("missing file should return EAI_ERR_IO"); return;
    }

    const char *path = "eai_test_config_tmp.yaml";
    FILE *fp = fopen(path, "w");
    if (!fp) { FAIL("could not create temp config file"); return; }
    fputs("variant: framework\n"
          "mode: hybrid\n"
          "cloud_fallback: true\n"
          "observability: true\n"
          "providers:\n"
          "  - onnxruntime\n"
          "tools:\n"
          "  - device.read_sensor\n"
          "  - http.get\n"
          "connectors:\n"
          "  - mqtt\n", fp);
    fclose(fp);

    eai_status_t st = eai_config_load_file(&cfg, path);
    remove(path);
    if (st != EAI_OK) {
        eai_config_free(&cfg);
        FAIL("load_file failed on valid config"); return;
    }
    if (cfg.variant != EAI_VARIANT_FRAMEWORK || cfg.mode != EAI_MODE_HYBRID ||
        !cfg.policy.cloud_fallback || !cfg.observability ||
        cfg.runtime_multi.provider_count != 1 ||
        strcmp(cfg.runtime_multi.providers[0], "onnxruntime") != 0 ||
        cfg.tool_count != 2 || strcmp(cfg.tools[0], "device.read_sensor") != 0 ||
        cfg.connector_count != 1 || strcmp(cfg.connectors[0], "mqtt") != 0) {
        eai_config_free(&cfg);
        FAIL("parsed config fields mismatch"); return;
    }

    /* Over-capacity list in load_file warns and clamps cleanly at EAI_CONFIG_MAX_TOOLS. */
    eai_config_free(&cfg);
    eai_config_init(&cfg);
    FILE *cap_fp = fopen(path, "w");
    if (!cap_fp) {
        FAIL("could not create over-capacity config file"); return;
    }
    fputs("tools:\n", cap_fp);
    for (int i = 0; i < EAI_CONFIG_MAX_TOOLS + 3; i++) {
        fprintf(cap_fp, "  - tool.%d\n", i);
    }
    fclose(cap_fp);
    st = eai_config_load_file(&cfg, path);
    remove(path);
    if (st != EAI_OK || cfg.tool_count != EAI_CONFIG_MAX_TOOLS) {
        eai_config_free(&cfg);
        FAIL("over-capacity tool list was not clamped safely"); return;
    }

    eai_config_free(&cfg);
    PASS();
}

static void test_config_constants(void)
{
    TEST(config_constants);
    if (EAI_CONFIG_MAX_TOOLS != 32 || EAI_CONFIG_MAX_CONNECTORS != 16 ||
        EAI_CONFIG_MAX_PROVIDERS != 8) {
        FAIL("unexpected config constants"); return;
    }
    PASS();
}

static void test_config_reload_and_provider_override_no_leak(void)
{
    TEST(config_reload_and_provider_override_no_leak);
    eai_config_t cfg;
    eai_config_init(&cfg);

    /* Load a populated profile, then switch to a smaller MIN profile without
     * manually calling eai_config_free() in between: prior allocations must be
     * freed and stale lists/flags must be cleared. */
    if (eai_config_load_profile(&cfg, "industrial-gateway") != EAI_OK ||
        cfg.connector_count != 3 || cfg.tool_count != 3 ||
        cfg.runtime_multi.provider_count != 2) {
        eai_config_free(&cfg);
        FAIL("initial industrial-gateway load failed"); return;
    }

    /* Unknown profile must refuse without wiping existing state. */
    if (eai_config_load_profile(&cfg, "nonexistent") != EAI_ERR_NOT_FOUND ||
        cfg.connector_count != 3) {
        eai_config_free(&cfg);
        FAIL("unknown profile corrupted existing config"); return;
    }

    if (eai_config_load_profile(&cfg, "mobile-edge") != EAI_OK ||
        cfg.variant != EAI_VARIANT_MIN || cfg.mode != EAI_MODE_HYBRID ||
        cfg.connector_count != 0 || cfg.runtime_multi.provider_count != 0 ||
        cfg.tool_count != 2 || cfg.observability ||
        !cfg.runtime_single.provider ||
        strcmp(cfg.runtime_single.provider, "llama.cpp") != 0) {
        eai_config_free(&cfg);
        FAIL("mobile-edge reload retained stale state from previous profile"); return;
    }

    /* Switch again from single-provider profile to adaptive profile. */
    if (eai_config_load_profile(&cfg, "adaptive-edge") != EAI_OK ||
        cfg.runtime_single.provider != NULL ||
        cfg.connector_count != 1 || cfg.tool_count != 7 ||
        !cfg.adaptive.enable_learning) {
        eai_config_free(&cfg);
        FAIL("adaptive-edge reload retained stale single provider"); return;
    }

    /* Layer --config file overriding provider multiple times (LSan check). */
    eai_config_load_profile(&cfg, "mobile-edge");
    const char *path = "eai_test_override_cfg.yaml";
    FILE *fp = fopen(path, "w");
    if (!fp) {
        eai_config_free(&cfg);
        FAIL("could not create override config file"); return;
    }
    fputs("provider: onnxruntime\n"
          "provider: tflite\n", fp);
    fclose(fp);

    eai_status_t st = eai_config_load_file(&cfg, path);
    remove(path);
    if (st != EAI_OK || !cfg.runtime_single.provider ||
        strcmp(cfg.runtime_single.provider, "tflite") != 0 ||
        cfg.tool_count != 2) {
        eai_config_free(&cfg);
        FAIL("load_file provider override failed or lost layered profile tools"); return;
    }

    /* Out-of-range counts must be refused cleanly without OOB reads. */
    int saved_tools = cfg.tool_count;
    cfg.tool_count = EAI_CONFIG_MAX_TOOLS + 5;
    if (eai_config_load_profile(&cfg, "bci-assistive") != EAI_ERR_INVALID ||
        eai_config_load_file(&cfg, path) != EAI_ERR_INVALID) {
        cfg.tool_count = saved_tools;
        eai_config_free(&cfg);
        FAIL("out-of-range tool_count was not refused"); return;
    }
    cfg.tool_count = saved_tools;

    eai_config_free(&cfg);
    PASS();
}

/* Spacing variants for every key. Expected values are what the sscanf-only
 * parser on master produces: a whitespace directive in a format matches zero
 * or more whitespace characters (so "key:value" and "key:\tvalue" count),
 * while the leading indentation that is stripped is only ' ' and '\t'. */
static void test_config_load_file_spacing_variants(void)
{
    TEST(config_load_file_spacing_variants);
    eai_config_t cfg;
    eai_config_init(&cfg);

    const char *path = "eai_test_config_spacing.yaml";
    FILE *fp = fopen(path, "wb");
    if (!fp) { FAIL("could not create temp config file"); return; }
    fputs("variant:framework\n"
          "  mode:   cloud\n"
          "\vmode: local\n"                 /* \v is not stripped: no match */
          "\tprovider:\tllama.cpp\n"
          "observability : true\n"          /* space before ':': no match */
          "cloud_fallback:\n"               /* no value: no match */
          "cloud_fallback:true\n"
          "adaptive.enabled:false\n"
          "adaptive.learning_rate:\t0.25\n"
          "  adaptive.lora_rank:4  # c\n"
          "adaptive.preference_decay_days:  7.5\n"
          "adaptive.max_training_memory_mb:\v64\n"
          "\tadaptive.train_during_idle:\tfalse\r\n"
          "Variant: min\n"                  /* case-sensitive: no match */
          "tools:\n"
          "-a.one\n"
          "-   b.two\n"
          "  - c.three # x\n"
          "--d\n"
          "- \n"                            /* no item: ends the list */
          "- dropped\n"
          "connectors:   # trailing\n"
          "\t- mqtt\n", fp);
    fclose(fp);

    eai_status_t st = eai_config_load_file(&cfg, path);
    remove(path);
    if (st != EAI_OK) {
        eai_config_free(&cfg);
        FAIL("load_file failed"); return;
    }
    if (cfg.variant != EAI_VARIANT_FRAMEWORK || cfg.mode != EAI_MODE_CLOUD ||
        !cfg.runtime_single.provider ||
        strcmp(cfg.runtime_single.provider, "llama.cpp") != 0 ||
        cfg.observability || !cfg.policy.cloud_fallback) {
        eai_config_free(&cfg);
        FAIL("top-level keys mismatch"); return;
    }
    if (cfg.adaptive.enable_learning || cfg.adaptive.enable_preferences ||
        cfg.adaptive.learning_rate != 0.25f || cfg.adaptive.lora_rank != 4 ||
        cfg.adaptive.preference_decay_days != 7.5f ||
        cfg.adaptive.max_training_memory_mb != 64 ||
        cfg.adaptive.train_during_idle) {
        eai_config_free(&cfg);
        FAIL("adaptive keys mismatch"); return;
    }
    if (cfg.tool_count != 4 || strcmp(cfg.tools[0], "a.one") != 0 ||
        strcmp(cfg.tools[1], "b.two") != 0 || strcmp(cfg.tools[2], "c.three") != 0 ||
        strcmp(cfg.tools[3], "-d") != 0 ||
        cfg.connector_count != 1 || strcmp(cfg.connectors[0], "mqtt") != 0 ||
        cfg.runtime_multi.provider_count != 0) {
        eai_config_free(&cfg);
        FAIL("list items mismatch"); return;
    }
    eai_config_free(&cfg);
    PASS();
}

int main(void)
{
    printf("=== EAI Config Tests ===\n");
    test_config_init();
    test_config_load_profiles_and_free();
    test_config_load_file_and_errors();
    test_config_load_file_spacing_variants();
    test_config_constants();
    test_config_reload_and_provider_override_no_leak();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
