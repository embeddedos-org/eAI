// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#define EAI_TEST_PID() _getpid()
#else
#include <unistd.h>
#endif
#include "eai/common.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static eai_status_t dummy_exec(const eai_kv_t *args, int arg_count, eai_tool_result_t *result)
{
    (void)args; (void)arg_count;
    const char *msg = "ok";
    memcpy(result->data, msg, 3);
    result->len = 2;
    result->status = EAI_OK;
    return EAI_OK;
}

static void test_config_init(void)
{
    TEST(config_init);
    eai_config_t cfg;
    eai_status_t st = eai_config_init(&cfg);
    if (st != EAI_OK) { FAIL("init returned error"); return; }
    if (cfg.variant != EAI_VARIANT_MIN) { FAIL("wrong variant"); return; }
    if (cfg.mode != EAI_MODE_LOCAL) { FAIL("wrong mode"); return; }
    PASS();
}

static void test_bci_assistive_profile(void)
{
    TEST(bci_assistive_profile);
    eai_config_t cfg;
    eai_config_init(&cfg);
    eai_status_t st = eai_config_load_profile(&cfg, "bci-assistive");
    if (st != EAI_OK) { eai_config_free(&cfg); FAIL("load bci-assistive failed"); return; }
    if (cfg.variant != EAI_VARIANT_MIN) { eai_config_free(&cfg); FAIL("wrong variant"); return; }
    if (cfg.mode != EAI_MODE_LOCAL) { eai_config_free(&cfg); FAIL("wrong mode"); return; }
    if (cfg.policy.cloud_fallback != false) { eai_config_free(&cfg); FAIL("wrong cloud_fallback"); return; }
    if (cfg.observability != true) { eai_config_free(&cfg); FAIL("wrong observability"); return; }
    eai_config_free(&cfg);
    PASS();
}

static void test_tool_registry(void)
{
    TEST(tool_registry);
    eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    eai_tool_t tool = {0};
    strncpy(tool.name, "test.tool", EAI_TOOL_NAME_MAX - 1);
    tool.description = "A test tool";
    tool.exec = dummy_exec;

    eai_status_t st = eai_tool_register(&reg, &tool);
    if (st != EAI_OK) { FAIL("register failed"); return; }

    eai_tool_t *found = eai_tool_find(&reg, "test.tool");
    if (!found) { FAIL("find returned NULL"); return; }
    if (strcmp(found->name, "test.tool") != 0) { FAIL("wrong name"); return; }
    PASS();
}

static void test_tool_exec(void)
{
    TEST(tool_exec);
    eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    eai_tool_t tool = {0};
    strncpy(tool.name, "exec.tool", EAI_TOOL_NAME_MAX - 1);
    tool.exec = dummy_exec;
    eai_tool_register(&reg, &tool);

    eai_tool_t *found = eai_tool_find(&reg, "exec.tool");
    if (!found) { FAIL("find returned NULL"); return; }

    eai_tool_result_t result = {0};
    eai_status_t st = eai_tool_exec(found, NULL, 0, &result);
    if (st != EAI_OK) { FAIL("exec failed"); return; }
    if (result.len != 2) { FAIL("wrong result len"); return; }
    PASS();
}

static void test_security_ctx(void)
{
    TEST(security_ctx);
    eai_security_ctx_t ctx;
    eai_security_ctx_init(&ctx, "test-agent");

    eai_security_grant(&ctx, "tool.read");

    if (!eai_security_check(&ctx, "tool.read")) { FAIL("should allow tool.read"); return; }
    if (eai_security_check(&ctx, "tool.write")) { FAIL("should deny tool.write"); return; }

    /* Issue #186: negative count and out-of-range granted.count fail closed; NULL slots safe. */
    const char *req[] = { "tool.write" };
    const char *null_req[] = { NULL };
    if (eai_security_check_tool(&ctx, req, -1)) { FAIL("negative count failed open"); return; }
    if (eai_security_check_tool(&ctx, NULL, 1) ||
        eai_security_check_tool(&ctx, null_req, 1)) {
        FAIL("NULL perms allowed");
        return;
    }
    if (!eai_security_check_tool(&ctx, req, 0)) { FAIL("zero-perm tool denied"); return; }

    eai_security_ctx_t empty_ctx;
    memset(&empty_ctx, 0, sizeof(empty_ctx)); /* identity == NULL */
    empty_ctx.granted.count = 1;               /* granted.permissions[0] == NULL */
    if (eai_security_check_tool(&empty_ctx, null_req, 1)) {
        FAIL("empty zero-init ctx passed NULL perm");
        return;
    }

    ctx.granted.count = -1;
    if (eai_security_grant(&ctx, "x") != EAI_ERR_INVALID ||
        eai_security_check(&ctx, "tool.read")) {
        FAIL("negative granted.count not rejected");
        return;
    }
    ctx.granted.count = EAI_PERM_MAX + 5;
    if (eai_security_check(&ctx, "tool.read")) {
        FAIL("overflowed granted.count did not fail closed");
        return;
    }
    PASS();
}

/* Reference: eai_security_check's match loop as it was before the single-walk
 * rewrite (strcmp, then strlen + strncmp for a trailing '*'). */
static bool security_check_reference(const eai_security_ctx_t *ctx, const char *permission)
{
    if (!ctx || !permission) return false;
    if (ctx->granted.count < 0 || ctx->granted.count > EAI_PERM_MAX) return false;
    for (int i = 0; i < ctx->granted.count; i++) {
        const char *granted = ctx->granted.permissions[i];
        if (!granted) continue;
        if (strcmp(granted, permission) == 0)
            return true;
        size_t plen = strlen(granted);
        if (plen > 1 && granted[plen - 1] == '*') {
            if (strncmp(granted, permission, plen - 1) == 0)
                return true;
        }
    }
    return false;
}

static void test_security_check_matches_reference(void)
{
    TEST(security_check_matches_reference);
    /* every string of length 0..4 over {a, b, *} ... */
    static char strs[160][16];
    int n = 0;
    const char alpha[] = { 'a', 'b', '*' };
    for (int len = 0; len <= 4; len++) {
        int total = 1;
        for (int k = 0; k < len; k++) total *= 3;
        for (int v = 0; v < total; v++) {
            int x = v;
            for (int k = 0; k < len; k++) { strs[n][k] = alpha[x % 3]; x /= 3; }
            strs[n][len] = '\0';
            n++;
        }
    }
    /* ... plus realistic permission names */
    static const char *const extra[] = {
        "sensor:*", "sensor:read", "sensor:", "sensor", "sensor:*x", "sensor:**",
        "sensor:read:*", "tool.*", "tool.read", "tool.", ":*", "*:read", "s*"
    };
    for (size_t k = 0; k < sizeof(extra) / sizeof(extra[0]); k++) {
        strcpy(strs[n++], extra[k]);
    }

    eai_security_ctx_t ctx;
    eai_security_ctx_init(&ctx, "matrix");
    for (int r = 0; r < n; r++) {
        ctx.granted.count = 0;
        if (eai_security_check(&ctx, strs[r]) != security_check_reference(&ctx, strs[r])) {
            FAIL("empty grant set mismatch"); return;
        }
    }
    /* one granted entry vs every request */
    for (int g = 0; g < n; g++) {
        ctx.granted.count = 1;
        ctx.granted.permissions[0] = strs[g];
        for (int r = 0; r < n; r++) {
            if (eai_security_check(&ctx, strs[r]) != security_check_reference(&ctx, strs[r])) {
                printf("granted='%s' requested='%s' ", strs[g], strs[r]);
                FAIL("single grant mismatch"); return;
            }
        }
    }
    /* two entries (incl. a NULL slot) vs every request */
    for (int g1 = 0; g1 < n; g1 += 3) {
        for (int g2 = 0; g2 < n; g2 += 2) {
            ctx.granted.count = 3;
            ctx.granted.permissions[0] = strs[g1];
            ctx.granted.permissions[1] = NULL;
            ctx.granted.permissions[2] = strs[g2];
            for (int r = 0; r < n; r++) {
                if (eai_security_check(&ctx, strs[r]) != security_check_reference(&ctx, strs[r])) {
                    FAIL("multi grant mismatch"); return;
                }
            }
        }
    }
    /* spot checks of the documented semantics */
    ctx.granted.count = 1;
    ctx.granted.permissions[0] = "*";
    if (!eai_security_check(&ctx, "*") || eai_security_check(&ctx, "x") ||
        eai_security_check(&ctx, "")) {
        FAIL("lone '*' semantics changed"); return;
    }
    ctx.granted.permissions[0] = "sensor:*";
    if (!eai_security_check(&ctx, "sensor:read") || !eai_security_check(&ctx, "sensor:") ||
        eai_security_check(&ctx, "sensor") || eai_security_check(&ctx, "tool.read")) {
        FAIL("prefix wildcard semantics changed"); return;
    }
    PASS();
}

static void test_manifest_bounds(void)
{
    TEST(manifest_bounds);
    eai_model_manifest_t m;
    memset(&m, 0, sizeof(m));
    strncpy(m.name, "test-model", sizeof(m.name) - 1);
    strncpy(m.version, "1.0.0", sizeof(m.version) - 1);
    m.kind = EAI_MODEL_LLM;
    m.runtime = EAI_RUNTIME_ONNX;
    if (eai_manifest_validate(&m) != EAI_OK) { FAIL("valid manifest rejected"); return; }

    m.kind = (eai_model_kind_t)99;
    if (eai_manifest_validate(&m) != EAI_ERR_INVALID) { FAIL("invalid kind accepted"); return; }
    eai_manifest_print(&m); /* must not OOB-read kind_names */

    m.kind = (eai_model_kind_t)-1;
    if (eai_manifest_validate(&m) != EAI_ERR_INVALID) { FAIL("negative kind accepted"); return; }
    eai_manifest_print(&m);

    m.kind = EAI_MODEL_CUSTOM;
    m.runtime = (eai_runtime_type_t)99;
    if (eai_manifest_validate(&m) != EAI_ERR_INVALID) { FAIL("invalid runtime accepted"); return; }
    eai_manifest_print(&m);

    m.runtime = EAI_RUNTIME_CUSTOM;
    m.input_count = EAI_MANIFEST_MAX_INPUTS + 1;
    if (eai_manifest_validate(&m) != EAI_ERR_INVALID) { FAIL("overflow input_count accepted"); return; }
    m.input_count = -1;
    if (eai_manifest_validate(&m) != EAI_ERR_INVALID) { FAIL("negative input_count accepted"); return; }
    PASS();
}

static void test_status_strings(void)
{
    TEST(status_strings);
    const char *ok = eai_status_str(EAI_OK);
    if (!ok) { FAIL("EAI_OK returned NULL"); return; }
    const char *inv = eai_status_str(EAI_ERR_INVALID);
    if (!inv) { FAIL("EAI_ERR_INVALID returned NULL"); return; }
    PASS();
}

static void test_new_error_codes(void)
{
    TEST(new_error_codes);
    const char *s;

    s = eai_status_str(EAI_ERR_PLATFORM);
    if (!s || strcmp(s, "ERR_PLATFORM") != 0) { FAIL("ERR_PLATFORM"); return; }

    s = eai_status_str(EAI_ERR_ACCEL);
    if (!s || strcmp(s, "ERR_ACCEL") != 0) { FAIL("ERR_ACCEL"); return; }

    s = eai_status_str(EAI_ERR_FORMAT);
    if (!s || strcmp(s, "ERR_FORMAT") != 0) { FAIL("ERR_FORMAT"); return; }

    s = eai_status_str(EAI_ERR_DELEGATE);
    if (!s || strcmp(s, "ERR_DELEGATE") != 0) { FAIL("ERR_DELEGATE"); return; }

    s = eai_status_str(EAI_ERR_NOT_IMPLEMENTED);
    if (!s || strcmp(s, "ERR_NOT_IMPLEMENTED") != 0) { FAIL("ERR_NOT_IMPLEMENTED"); return; }

    s = eai_status_str(EAI_ERR_HW_UNAVAILABLE);
    if (!s || strcmp(s, "ERR_HW_UNAVAILABLE") != 0) { FAIL("ERR_HW_UNAVAILABLE"); return; }

    PASS();
}

/* A config file in the layout of profiles/<name>/profile.yaml: the list items
 * under runtime.providers and connectors are not tools. */
static void test_config_file_list_sections(void)
{
    TEST(config_file_list_sections);
    const char *path = "test_config_lists.yaml";
    FILE *fp = fopen(path, "w");
    if (!fp) { FAIL("cannot write config file"); return; }
    fputs("ai:\n"
          "  variant: framework\n"
          "  mode: local-first\n"
          "\n"
          "  runtime:\n"
          "    providers:\n"
          "      - onnxruntime\n"
          "      - llama.cpp\n"
          "\n"
          "  tools:\n"
          "    - mqtt.publish\n"
          "    - http.get\n"
          "\n"
          "  connectors:\n"
          "    - mqtt\n"
          "    - modbus\n"
          "\n"
          "  hardware:\n"
          "    accelerator: cpu\n", fp);
    fclose(fp);

    eai_config_t cfg;
    eai_config_init(&cfg);
    eai_status_t st = eai_config_load_file(&cfg, path);
    remove(path);
    if (st != EAI_OK) { eai_config_free(&cfg); FAIL("load failed"); return; }

    int ok = cfg.tool_count == 2 &&
             strcmp(cfg.tools[0], "mqtt.publish") == 0 &&
             strcmp(cfg.tools[1], "http.get") == 0 &&
             cfg.connector_count == 2 &&
             strcmp(cfg.connectors[0], "mqtt") == 0 &&
             strcmp(cfg.connectors[1], "modbus") == 0 &&
             cfg.runtime_multi.provider_count == 2 &&
             strcmp(cfg.runtime_multi.providers[0], "onnxruntime") == 0 &&
             strcmp(cfg.runtime_multi.providers[1], "llama.cpp") == 0;
    if (!ok) {
        printf("(tools=%d connectors=%d providers=%d) ",
               cfg.tool_count, cfg.connector_count, cfg.runtime_multi.provider_count);
        eai_config_free(&cfg);
        FAIL("list items filed under the wrong section");
        return;
    }
    eai_config_free(&cfg);
    if (cfg.connector_count != 0 || cfg.runtime_multi.provider_count != 0) {
        FAIL("free left connectors or providers behind");
        return;
    }
    PASS();
}

/* A built-in profile followed by eai_config_free() (as `eai run --profile` does). */
static void test_profile_with_connectors_free(void)
{
    TEST(profile_with_connectors_free);
    eai_config_t cfg;
    eai_config_init(&cfg);
    if (eai_config_load_profile(&cfg, "industrial-gateway") != EAI_OK) {
        eai_config_free(&cfg); FAIL("load industrial-gateway failed"); return;
    }
    if (cfg.connector_count != 3 || strcmp(cfg.connectors[1], "opcua") != 0 ||
        cfg.runtime_multi.provider_count != 2 ||
        strcmp(cfg.runtime_multi.providers[1], "llama.cpp") != 0) {
        eai_config_free(&cfg); FAIL("wrong connectors or providers"); return;
    }
    eai_config_free(&cfg);
    PASS();
}

static FILE *open_temp_log(char *path_buf, size_t path_cap)
{
    FILE *fp = tmpfile();
    if (fp) {
        path_buf[0] = '\0';
        return fp;
    }
    const char *tmpdir = getenv("TMPDIR");
    if (!tmpdir || !tmpdir[0]) tmpdir = getenv("TEMP");
    if (!tmpdir || !tmpdir[0]) tmpdir = getenv("TMP");
    if (!tmpdir || !tmpdir[0]) tmpdir = ".";
#ifdef _WIN32
    static int seq = 0;
    int n = snprintf(path_buf, path_cap, "%s/eai_log_output_%d_%d.txt",
                     tmpdir, EAI_TEST_PID(), ++seq);
    if (n < 0 || (size_t)n >= path_cap) return NULL;
    return fopen(path_buf, "w+");
#else
    int n = snprintf(path_buf, path_cap, "%s/eai_log_output_XXXXXX", tmpdir);
    if (n < 0 || (size_t)n >= path_cap) return NULL;
    int fd = mkstemp(path_buf);
    if (fd < 0) return NULL;
    fp = fdopen(fd, "w+");
    if (!fp) {
        close(fd);
        remove(path_buf);
        path_buf[0] = '\0';
    }
    return fp;
#endif
}

static void test_log_guards(void)
{
    TEST(log_guards);
    char path[512];
    FILE *fp = open_temp_log(path, sizeof(path));
    if (!fp) { FAIL("cannot open temp log file"); return; }

    eai_log_level_t prev_level = eai_log_get_level();
    FILE *prev_fp = eai_log_get_output();
    const char *err = NULL;

    eai_log_set_level(EAI_LVL_INFO);
    eai_log_set_output(fp);

    /* Out-of-range and below-threshold levels must produce no output. */
    eai_log_write((eai_log_level_t)-1, "mod", "bad low");
    eai_log_write((eai_log_level_t)99, "mod", "bad high");
    eai_log_write(EAI_LVL_DEBUG, "mod", "filtered");
    if (ftell(fp) != 0) {
        err = "unexpected output for invalid or filtered level";
        goto cleanup;
    }

    /* NULL module must fall back to "?" rather than passing NULL to %s. */
    eai_log_write(EAI_LVL_INFO, NULL, "hello %d", 42);
    fflush(fp);
    rewind(fp);
    char buf[256];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[n] = '\0';
    if (!strstr(buf, "[INFO] ?: hello 42")) {
        err = "NULL module not formatted as ?";
        goto cleanup;
    }

    /* NULL fmt must return early without crashing or writing a partial line. */
    fseek(fp, 0, SEEK_END);
    long before = ftell(fp);
    eai_log_write(EAI_LVL_INFO, "mod", NULL);
    fflush(fp);
    fseek(fp, 0, SEEK_END);
    if (ftell(fp) != before) {
        err = "NULL fmt wrote partial output";
        goto cleanup;
    }

cleanup:
    eai_log_set_level(prev_level);
    eai_log_set_output(prev_fp);
    fclose(fp);
    if (path[0]) remove(path);
    if (err) {
        FAIL(err);
    } else {
        PASS();
    }
}

int main(void)
{
    printf("=== EAI Common Tests ===\n\n");

    test_config_init();
    test_bci_assistive_profile();
    test_config_file_list_sections();
    test_profile_with_connectors_free();
    test_log_guards();
    test_tool_registry();
    test_tool_exec();
    test_security_ctx();
    test_security_check_matches_reference();
    test_manifest_bounds();
    test_status_strings();
    test_new_error_codes();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
