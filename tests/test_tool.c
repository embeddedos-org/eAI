// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_tool.c
 * @brief Unit tests for the compiled EAI tool registry (eai_common)
 */
#include <stdio.h>
#include <string.h>
#include "eai/common.h"
#include "eai/tools_builtin.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while (0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while (0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while (0)

static eai_status_t mock_exec(const eai_kv_t *args, int arg_count,
                              eai_tool_result_t *result)
{
    if (arg_count > 0 && args && args[0].key && args[0].value) {
        snprintf(result->data, sizeof(result->data), "%s=%s",
                 args[0].key, args[0].value);
    } else {
        snprintf(result->data, sizeof(result->data), "mock_result");
    }
    result->len = strlen(result->data);
    return EAI_OK;
}

static eai_status_t failing_exec(const eai_kv_t *args, int arg_count,
                                 eai_tool_result_t *result)
{
    (void)args;
    (void)arg_count;
    (void)result;
    return EAI_ERR_PERMISSION;
}

static void test_registry_init(void)
{
    TEST(registry_init);
    static eai_tool_registry_t reg;
    reg.count = 42;
    if (eai_tool_registry_init(&reg) != EAI_OK || reg.count != 0) {
        FAIL("init did not reset registry"); return;
    }
    if (eai_tool_registry_init(NULL) != EAI_ERR_INVALID) {
        FAIL("NULL init should return EAI_ERR_INVALID"); return;
    }
    PASS();
}

static void test_register_and_duplicate_rejected(void)
{
    TEST(register_and_duplicate_rejected);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    eai_tool_t tool = {0};
    snprintf(tool.name, sizeof(tool.name), "file_read");
    tool.description = "Read a file";
    tool.exec = mock_exec;

    if (eai_tool_register(&reg, &tool) != EAI_OK || reg.count != 1) {
        FAIL("initial register failed"); return;
    }
    if (eai_tool_register(&reg, &tool) != EAI_ERR_INVALID || reg.count != 1) {
        FAIL("duplicate tool name was not rejected"); return;
    }
    if (eai_tool_register(&reg, NULL) != EAI_ERR_INVALID ||
        eai_tool_register(NULL, &tool) != EAI_ERR_INVALID) {
        FAIL("NULL argument should return EAI_ERR_INVALID"); return;
    }
    PASS();
}

static void test_register_capacity(void)
{
    TEST(register_capacity);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    for (int i = 0; i < EAI_TOOL_REGISTRY_MAX; i++) {
        eai_tool_t tool = {0};
        snprintf(tool.name, sizeof(tool.name), "tool_%d", i);
        tool.exec = mock_exec;
        if (eai_tool_register(&reg, &tool) != EAI_OK) {
            FAIL("register within capacity failed"); return;
        }
    }
    if (reg.count != EAI_TOOL_REGISTRY_MAX) {
        FAIL("unexpected count at capacity"); return;
    }

    eai_tool_t extra = {0};
    snprintf(extra.name, sizeof(extra.name), "tool_overflow");
    extra.exec = mock_exec;
    if (eai_tool_register(&reg, &extra) != EAI_ERR_NOMEM) {
        FAIL("expected EAI_ERR_NOMEM when registry full"); return;
    }
    PASS();
}

static void test_find_tool(void)
{
    TEST(find_tool);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    eai_tool_t tool = {0};
    snprintf(tool.name, sizeof(tool.name), "search");
    tool.exec = mock_exec;
    eai_tool_register(&reg, &tool);

    eai_tool_t *found = eai_tool_find(&reg, "search");
    if (!found || strcmp(found->name, "search") != 0) {
        FAIL("registered tool not found"); return;
    }
    if (eai_tool_find(&reg, "nonexistent") != NULL ||
        eai_tool_find(&reg, NULL) != NULL ||
        eai_tool_find(NULL, "search") != NULL) {
        FAIL("expected NULL for missing or invalid lookup"); return;
    }
    PASS();
}

static void test_exec_tool_and_errors(void)
{
    TEST(exec_tool_and_errors);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    eai_tool_t tool = {0};
    snprintf(tool.name, sizeof(tool.name), "exec_test");
    tool.exec = mock_exec;
    eai_tool_register(&reg, &tool);

    eai_tool_t *found = eai_tool_find(&reg, "exec_test");
    eai_tool_result_t result;
    memset(&result, 0xAA, sizeof(result));
    eai_kv_t args[] = { { .key = "path", .value = "/etc/hosts" } };

    if (eai_tool_exec(found, args, 1, &result) != EAI_OK) {
        FAIL("exec_test failed"); return;
    }
    if (result.status != EAI_OK || strcmp(result.data, "path=/etc/hosts") != 0) {
        FAIL("unexpected result payload or status"); return;
    }

    eai_tool_t no_fn = {0};
    snprintf(no_fn.name, sizeof(no_fn.name), "no_exec");
    if (eai_tool_exec(&no_fn, NULL, 0, &result) != EAI_ERR_UNSUPPORTED) {
        FAIL("missing exec fn should return EAI_ERR_UNSUPPORTED"); return;
    }

    eai_tool_t fail_tool = {0};
    snprintf(fail_tool.name, sizeof(fail_tool.name), "fail_exec");
    fail_tool.exec = failing_exec;
    if (eai_tool_exec(&fail_tool, NULL, 0, &result) != EAI_ERR_PERMISSION ||
        result.status != EAI_ERR_PERMISSION) {
        FAIL("tool error status not propagated to result.status"); return;
    }

    if (eai_tool_exec(NULL, NULL, 0, &result) != EAI_ERR_INVALID ||
        eai_tool_exec(found, NULL, 0, NULL) != EAI_ERR_INVALID) {
        FAIL("NULL tool or result should return EAI_ERR_INVALID"); return;
    }
    PASS();
}

static void test_tool_param_types_and_constants(void)
{
    TEST(tool_param_types_and_constants);
    if (EAI_PARAM_STRING != 0 || EAI_PARAM_INT != 1 || EAI_PARAM_FLOAT != 2 ||
        EAI_PARAM_BOOL != 3 || EAI_PARAM_BYTES != 4) {
        FAIL("unexpected eai_param_type_t values"); return;
    }
    if (EAI_TOOL_MAX_PARAMS != 16 || EAI_TOOL_MAX_PERMISSIONS != 8 ||
        EAI_TOOL_NAME_MAX != 64 || EAI_TOOL_REGISTRY_MAX != 64) {
        FAIL("unexpected tool constants"); return;
    }
    PASS();
}

static void test_builtin_tools_register_linkage(void)
{
    TEST(builtin_tools_register_linkage);
    static eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);

    if (eai_tools_register_builtins(&reg) != EAI_OK) {
        FAIL("eai_tools_register_builtins failed");
        return;
    }
    if (!eai_tool_find(&reg, "mqtt.publish") ||
        !eai_tool_find(&reg, "device.read_sensor")) {
        FAIL("expected builtin tools missing after registration");
        return;
    }
    /* http.get is only registered when host sockets exist; on a
       Generic/bare-metal target eai_tools_register_builtins() omits it. */
#ifdef EAI_HAS_HOST_SOCKETS
    if (!eai_tool_find(&reg, "http.get")) {
        FAIL("http.get missing despite EAI_HAS_HOST_SOCKETS");
        return;
    }
#else
    if (eai_tool_find(&reg, "http.get")) {
        FAIL("http.get registered without EAI_HAS_HOST_SOCKETS");
        return;
    }
#endif
    PASS();
}

int main(void)
{
    printf("=== EAI Tool Registry Tests ===\n");
    test_registry_init();
    test_register_and_duplicate_rejected();
    test_register_capacity();
    test_find_tool();
    test_exec_tool_and_errors();
    test_tool_param_types_and_constants();
    test_builtin_tools_register_linkage();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
