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

int main(void)
{
    printf("=== EAI Config Tests ===\n");
    test_config_init();
    test_config_load_profiles_and_free();
    test_config_load_file_and_errors();
    test_config_constants();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
