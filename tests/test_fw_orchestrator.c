// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
//
// Workflow orchestrator (framework/src/orchestrator.c): step sequencing,
// success/failure branching, policy gating, tool and connector dispatch,
// pause and reset. Tools and connectors are real registry entries whose
// callbacks record what the orchestrator passed them.
//
// Every test attaches a policy that allows external tools and on-device
// learning, and gives every step a non-NULL target, so expectations hold for
// both the current fail-open NULL-policy behaviour and a fail-closed one.

#include <stdio.h>
#include <string.h>
#include "eai/common.h"
#include "eai/tool.h"
#include "eai_fw/orchestrator.h"
#include "eai_fw/connector.h"
#include "eai_fw/policy.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s (line %d)\n", msg, __LINE__); } while(0)

/* ---- recording tools ---- */

static char         g_trace[64];      /* one letter per tool call, in order */
static int          g_trace_len;
static eai_status_t g_fail_status;    /* returned by tool "fail" */
static int          g_last_arg_count;
static const char  *g_last_arg_value;
static eai_fw_orchestrator_t *g_pause_target;
static eai_status_t g_pause_rc;

static void trace_reset(void)
{
    memset(g_trace, 0, sizeof(g_trace));
    g_trace_len = 0;
    g_last_arg_count = -1;
    g_last_arg_value = NULL;
}

static void trace_add(char c)
{
    if (g_trace_len < (int)sizeof(g_trace) - 1) g_trace[g_trace_len++] = c;
}

#define DEFINE_TOOL(letter)                                                   \
    static eai_status_t tool_##letter(const eai_kv_t *args, int n,            \
                                      eai_tool_result_t *r)                   \
    {                                                                         \
        (void)r;                                                              \
        trace_add(#letter[0]);                                                \
        g_last_arg_count = n;                                                 \
        g_last_arg_value = (n > 0 && args) ? args[0].value : NULL;            \
        return EAI_OK;                                                        \
    }
DEFINE_TOOL(a)
DEFINE_TOOL(b)
DEFINE_TOOL(c)
DEFINE_TOOL(h)

static eai_status_t tool_fail(const eai_kv_t *args, int n, eai_tool_result_t *r)
{
    (void)args; (void)n; (void)r;
    trace_add('F');
    return g_fail_status;
}

static eai_status_t tool_pause(const eai_kv_t *args, int n, eai_tool_result_t *r)
{
    (void)args; (void)n; (void)r;
    trace_add('P');
    g_pause_rc = eai_fw_orch_pause(g_pause_target);
    return EAI_OK;
}

/* ---- recording connector ---- */

static const char  *g_conn_addr;
static size_t       g_conn_buf_size;
static char         g_conn_data[64];
static size_t       g_conn_data_len;
static int          g_conn_reads, g_conn_writes;
static eai_status_t g_conn_status;

static eai_status_t mock_read(eai_fw_connector_t *c, const char *addr,
                              void *buf, size_t buf_size, size_t *n)
{
    (void)c; (void)buf;
    g_conn_reads++;
    g_conn_addr = addr;
    g_conn_buf_size = buf_size;
    if (n) *n = 0;
    return g_conn_status;
}

static eai_status_t mock_write(eai_fw_connector_t *c, const char *addr,
                               const void *data, size_t len)
{
    (void)c;
    g_conn_writes++;
    g_conn_addr = addr;
    g_conn_data_len = len;
    memset(g_conn_data, 0, sizeof(g_conn_data));
    if (data && len < sizeof(g_conn_data)) memcpy(g_conn_data, data, len);
    return g_conn_status;
}

static const eai_connector_ops_t mock_ops = {
    .name = "mock", .type = EAI_CONN_CUSTOM,
    .read = mock_read, .write = mock_write,
};
static const eai_connector_ops_t readonly_ops = {
    .name = "ro", .type = EAI_CONN_CUSTOM,
    .read = mock_read, .write = NULL,
};

/* ---- fixture ---- */

static eai_tool_registry_t    g_tools;
static eai_fw_connector_mgr_t g_conns;
static eai_fw_policy_t        g_policy;
static eai_fw_orchestrator_t  g_orch;
static eai_workflow_t         g_wf;

static void add_tool(const char *name, eai_tool_exec_fn fn)
{
    eai_tool_t t;
    memset(&t, 0, sizeof(t));
    snprintf(t.name, sizeof(t.name), "%s", name);
    t.exec = fn;
    eai_tool_register(&g_tools, &t);
}

static void fixture(void)
{
    trace_reset();
    g_fail_status = EAI_ERR_IO;
    g_conn_status = EAI_OK;
    g_conn_reads = g_conn_writes = 0;
    g_conn_addr = NULL;
    g_conn_buf_size = 0;
    g_conn_data_len = 999;
    g_pause_rc = EAI_ERR_RUNTIME;

    eai_tool_registry_init(&g_tools);
    add_tool("a", tool_a);
    add_tool("b", tool_b);
    add_tool("c", tool_c);
    add_tool("h", tool_h);
    add_tool("fail", tool_fail);
    add_tool("pause", tool_pause);

    eai_fw_conn_mgr_init(&g_conns);
    eai_fw_conn_add(&g_conns, "plc", &mock_ops);
    eai_fw_conn_add(&g_conns, "sensor", &readonly_ops);

    eai_fw_policy_init(&g_policy);
    g_policy.allow_external_tools = true;
    g_policy.allow_on_device_learning = true;

    eai_fw_orch_init(&g_orch, NULL, &g_tools, &g_conns, &g_policy);
    g_pause_target = &g_orch;

    memset(&g_wf, 0, sizeof(g_wf));
    g_wf.name = "test-wf";
}

/* Append a step that falls through on both outcomes; returns its index. */
static int add_step(eai_step_type_t type, const char *target)
{
    int i = g_wf.step_count++;
    eai_workflow_step_t *s = &g_wf.steps[i];
    s->type = type;
    s->name = target;
    s->target = target;
    s->next_on_success = -1;
    s->next_on_failure = -1;
    return i;
}

static void add_param(int step, const char *key, const char *value)
{
    eai_workflow_step_t *s = &g_wf.steps[step];
    s->params[s->param_count].key = key;
    s->params[s->param_count].value = value;
    s->param_count++;
}

/* ---- functionality ---- */

static void test_init_and_load(void)
{
    TEST(init_and_load);
    fixture();
    if (eai_fw_orch_init(NULL, NULL, NULL, NULL, &g_policy) != EAI_ERR_INVALID) {
        FAIL("init(NULL) accepted"); return;
    }
    if (g_orch.tools != &g_tools || g_orch.connectors != &g_conns ||
        g_orch.policy != &g_policy || g_orch.rt_mgr != NULL || g_orch.adaptive != NULL ||
        g_orch.active_workflow != NULL || g_orch.current_step != 0 ||
        g_orch.state != EAI_ORCH_IDLE) {
        FAIL("init did not set the documented fields"); return;
    }
    if (eai_fw_orch_load_workflow(NULL, &g_wf) != EAI_ERR_INVALID ||
        eai_fw_orch_load_workflow(&g_orch, NULL) != EAI_ERR_INVALID) {
        FAIL("load_workflow accepted NULL"); return;
    }
    g_orch.current_step = 5;
    if (eai_fw_orch_load_workflow(&g_orch, &g_wf) != EAI_OK ||
        g_orch.active_workflow != &g_wf || g_orch.current_step != 0) {
        FAIL("load_workflow did not attach and rewind"); return;
    }
    PASS();
}

static void test_run_sequential(void)
{
    TEST(run_executes_steps_in_order);
    fixture();
    add_step(EAI_STEP_TOOL_CALL, "a");
    add_step(EAI_STEP_DELAY, "delay");
    add_step(EAI_STEP_TOOL_CALL, "b");
    add_step(EAI_STEP_CONDITION, "cond");
    add_step(EAI_STEP_TOOL_CALL, "c");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_run(&g_orch) != EAI_OK) { FAIL("run failed"); return; }
    if (strcmp(g_trace, "abc") != 0) { FAIL("tools not run exactly once in order"); return; }
    if (g_orch.state != EAI_ORCH_IDLE || g_orch.current_step != 5) {
        FAIL("run did not end IDLE past the last step"); return;
    }
    /* A second run starts again from step 0. */
    trace_reset();
    if (eai_fw_orch_run(&g_orch) != EAI_OK || strcmp(g_trace, "abc") != 0) {
        FAIL("second run did not restart from step 0"); return;
    }
    PASS();
}

static void test_tool_args_passed(void)
{
    TEST(tool_call_passes_step_params);
    fixture();
    int s = add_step(EAI_STEP_TOOL_CALL, "a");
    add_param(s, "path", "/data/x");
    add_param(s, "mode", "r");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_run(&g_orch) != EAI_OK) { FAIL("run failed"); return; }
    if (g_last_arg_count != 2 || !g_last_arg_value || strcmp(g_last_arg_value, "/data/x") != 0) {
        FAIL("tool did not receive the step's params"); return;
    }
    PASS();
}

static void test_success_jump(void)
{
    TEST(next_on_success_jumps);
    fixture();
    int s0 = add_step(EAI_STEP_TOOL_CALL, "a");
    add_step(EAI_STEP_TOOL_CALL, "b");   /* skipped */
    add_step(EAI_STEP_TOOL_CALL, "c");
    g_wf.steps[s0].next_on_success = 2;
    g_wf.steps[s0].next_on_failure = 1;
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_run(&g_orch) != EAI_OK || strcmp(g_trace, "ac") != 0) {
        FAIL("next_on_success not followed"); return;
    }
    PASS();
}

static void test_failure_branch(void)
{
    TEST(next_on_failure_routes_to_handler);
    fixture();
    int s0 = add_step(EAI_STEP_TOOL_CALL, "fail");
    add_step(EAI_STEP_TOOL_CALL, "b");   /* skipped */
    int s2 = add_step(EAI_STEP_TOOL_CALL, "h");
    g_wf.steps[s0].next_on_failure = s2;
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_run(&g_orch) != EAI_OK) { FAIL("handled failure aborted the run"); return; }
    if (strcmp(g_trace, "Fh") != 0) { FAIL("failure branch not followed"); return; }
    if (g_orch.state != EAI_ORCH_IDLE) { FAIL("handled failure left non-IDLE state"); return; }
    PASS();
}

/* ---- error paths ---- */

static void test_unhandled_failure_stops(void)
{
    TEST(unhandled_failure_stops_with_status);
    fixture();
    add_step(EAI_STEP_TOOL_CALL, "a");
    add_step(EAI_STEP_TOOL_CALL, "fail");
    add_step(EAI_STEP_TOOL_CALL, "c");   /* must not run */
    g_fail_status = EAI_ERR_TIMEOUT;
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    eai_status_t st = eai_fw_orch_run(&g_orch);
    if (st != EAI_ERR_TIMEOUT) { FAIL("run did not return the failing step's status"); return; }
    if (strcmp(g_trace, "aF") != 0) { FAIL("steps after an unhandled failure ran"); return; }
    if (g_orch.state != EAI_ORCH_ERROR || g_orch.current_step != 1) {
        FAIL("state/current_step not left at the failed step"); return;
    }
    PASS();
}

static void test_policy_deny(void)
{
    TEST(policy_deny_blocks_step);
    fixture();
    eai_policy_rule_t deny = {
        .subject = "orchestrator", .resource = "b", .operation = "exec",
        .action = EAI_POLICY_DENY,
    };
    eai_fw_policy_add_rule(&g_policy, &deny);
    int s0 = add_step(EAI_STEP_TOOL_CALL, "b");
    add_step(EAI_STEP_TOOL_CALL, "a");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_PERMISSION || g_trace_len != 0) {
        FAIL("denied tool ran or wrong status"); return;
    }
    /* Denial is a step failure: it follows next_on_failure. */
    g_wf.steps[s0].next_on_failure = 1;
    trace_reset();
    if (eai_fw_orch_run(&g_orch) != EAI_OK || strcmp(g_trace, "a") != 0) {
        FAIL("denied step did not route to next_on_failure"); return;
    }
    PASS();
}

static void test_tool_errors(void)
{
    TEST(tool_call_missing_tool_or_registry);
    fixture();
    add_step(EAI_STEP_TOOL_CALL, "no_such_tool");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_NOT_FOUND) { FAIL("unknown tool"); return; }

    eai_fw_orch_init(&g_orch, NULL, NULL, &g_conns, &g_policy);
    g_wf.steps[0].target = "a";
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_INVALID || g_trace_len != 0) {
        FAIL("tool step without a registry"); return;
    }
    PASS();
}

static void test_other_step_errors(void)
{
    TEST(infer_without_runtime_and_unknown_type);
    fixture();
    add_step(EAI_STEP_INFER, "model");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_INVALID) { FAIL("INFER without runtime manager"); return; }

    fixture();
    add_step((eai_step_type_t)99, "bogus");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_UNSUPPORTED) { FAIL("unknown step type"); return; }
    PASS();
}

static void test_api_null_and_state_guards(void)
{
    TEST(api_null_and_state_guards);
    fixture();
    if (eai_fw_orch_run(NULL) != EAI_ERR_INVALID ||
        eai_fw_orch_step(NULL) != EAI_ERR_INVALID ||
        eai_fw_orch_pause(NULL) != EAI_ERR_INVALID ||
        eai_fw_orch_resume(NULL) != EAI_ERR_INVALID) {
        FAIL("NULL orchestrator accepted"); return;
    }
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_INVALID ||
        eai_fw_orch_step(&g_orch) != EAI_ERR_INVALID) {
        FAIL("run/step without a workflow accepted"); return;
    }
    if (eai_fw_orch_pause(&g_orch) != EAI_ERR_INVALID ||
        eai_fw_orch_resume(&g_orch) != EAI_ERR_INVALID || g_orch.state != EAI_ORCH_IDLE) {
        FAIL("pause/resume accepted from IDLE"); return;
    }
    eai_fw_orch_reset(NULL); /* must not crash */
    PASS();
}

/* ---- single stepping, connectors (integration with connector manager) ---- */

static void test_single_step(void)
{
    TEST(step_advances_one_at_a_time);
    fixture();
    add_step(EAI_STEP_TOOL_CALL, "a");
    add_step(EAI_STEP_TOOL_CALL, "b");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_step(&g_orch) != EAI_OK || strcmp(g_trace, "a") != 0 ||
        g_orch.current_step != 1) {
        FAIL("first step"); return;
    }
    if (eai_fw_orch_step(&g_orch) != EAI_OK || strcmp(g_trace, "ab") != 0 ||
        g_orch.current_step != 2) {
        FAIL("second step"); return;
    }
    if (eai_fw_orch_step(&g_orch) != EAI_OK || strcmp(g_trace, "ab") != 0 ||
        g_orch.state != EAI_ORCH_IDLE) {
        FAIL("step past the end must be a no-op ending IDLE"); return;
    }
    PASS();
}

static void test_connector_read_write(void)
{
    TEST(connector_read_write_dispatch);
    fixture();
    int r = add_step(EAI_STEP_CONNECTOR_READ, "plc");
    add_param(r, "address", "40001");
    int w = add_step(EAI_STEP_CONNECTOR_WRITE, "plc");
    add_param(w, "address", "40010");
    add_param(w, "data", "42.5");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_step(&g_orch) != EAI_OK) { FAIL("read step"); return; }
    if (g_conn_reads != 1 || !g_conn_addr || strcmp(g_conn_addr, "40001") != 0 ||
        g_conn_buf_size != EAI_CONNECTOR_BUF_MAX) {
        FAIL("read did not get address param / full buffer"); return;
    }
    if (eai_fw_orch_step(&g_orch) != EAI_OK) { FAIL("write step"); return; }
    if (g_conn_writes != 1 || !g_conn_addr || strcmp(g_conn_addr, "40010") != 0 ||
        g_conn_data_len != 4 || strcmp(g_conn_data, "42.5") != 0) {
        FAIL("write did not get address/data/strlen(data)"); return;
    }
    PASS();
}

static void test_connector_errors(void)
{
    TEST(connector_errors_and_missing_data);
    fixture();
    /* Write with no "data" param sends a zero-length payload. */
    int w = add_step(EAI_STEP_CONNECTOR_WRITE, "plc");
    add_param(w, "address", "1");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_run(&g_orch) != EAI_OK || g_conn_data_len != 0) {
        FAIL("write without data must pass length 0"); return;
    }
    /* Connector status is the step status. */
    g_conn_status = EAI_ERR_IO;
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_IO) { FAIL("connector error not propagated"); return; }
    g_conn_status = EAI_OK;

    /* Unknown connector, and a connector without write(). */
    g_wf.steps[0].target = "nowhere";
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_NOT_FOUND) { FAIL("unknown connector"); return; }
    g_wf.steps[0].target = "sensor";
    int writes = g_conn_writes;
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_NOT_FOUND || g_conn_writes != writes) {
        FAIL("write to read-only connector"); return;
    }
    g_wf.steps[0].type = EAI_STEP_CONNECTOR_READ;
    g_wf.steps[0].target = "nowhere";
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_NOT_FOUND) { FAIL("read unknown connector"); return; }

    /* No connector manager attached. */
    eai_fw_orch_init(&g_orch, NULL, &g_tools, NULL, &g_policy);
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    g_wf.steps[0].target = "plc";
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_INVALID) { FAIL("read without manager"); return; }
    g_wf.steps[0].type = EAI_STEP_CONNECTOR_WRITE;
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_INVALID) { FAIL("write without manager"); return; }
    PASS();
}

static void test_adaptive_steps_without_engine(void)
{
    TEST(adaptive_steps_without_engine_are_noops);
    fixture();
    add_step(EAI_STEP_LEARN, "learn");
    int f = add_step(EAI_STEP_FEEDBACK, "feedback");
    add_param(f, "score", "0.9");
    int p = add_step(EAI_STEP_PREFERENCE, "pref");
    add_param(p, "key", "units");
    add_param(p, "value", "metric");
    add_step(EAI_STEP_TOOL_CALL, "a");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    if (eai_fw_orch_run(&g_orch) != EAI_OK || strcmp(g_trace, "a") != 0) {
        FAIL("LEARN/FEEDBACK/PREFERENCE without adaptive engine must succeed"); return;
    }
    PASS();
}

/* ---- pause / reset ---- */

static void test_pause_from_step_stops_run(void)
{
    TEST(pause_from_step_stops_before_next_step);
    fixture();
    add_step(EAI_STEP_TOOL_CALL, "a");
    add_step(EAI_STEP_TOOL_CALL, "pause");
    add_step(EAI_STEP_TOOL_CALL, "c");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    eai_status_t st = eai_fw_orch_run(&g_orch);
    if (st != EAI_OK || g_pause_rc != EAI_OK) { FAIL("pause during run refused"); return; }
    if (strcmp(g_trace, "aP") != 0) { FAIL("step after pause still ran"); return; }
    if (g_orch.current_step != 2) { FAIL("current_step not at the next step"); return; }
    PASS();
}

static void test_reset(void)
{
    TEST(reset_detaches_workflow);
    fixture();
    add_step(EAI_STEP_TOOL_CALL, "fail");
    eai_fw_orch_load_workflow(&g_orch, &g_wf);
    eai_fw_orch_run(&g_orch);
    if (g_orch.state != EAI_ORCH_ERROR) { FAIL("setup: expected ERROR"); return; }
    eai_fw_orch_reset(&g_orch);
    if (g_orch.active_workflow != NULL || g_orch.current_step != 0 ||
        g_orch.state != EAI_ORCH_IDLE) {
        FAIL("reset did not clear workflow/step/state"); return;
    }
    if (eai_fw_orch_run(&g_orch) != EAI_ERR_INVALID) { FAIL("run after reset accepted"); return; }
    PASS();
}

int main(void)
{
    printf("=== eai_test_fw_orchestrator ===\n");
    test_init_and_load();
    test_run_sequential();
    test_tool_args_passed();
    test_success_jump();
    test_failure_branch();
    test_unhandled_failure_stops();
    test_policy_deny();
    test_tool_errors();
    test_other_step_errors();
    test_api_null_and_state_guards();
    test_single_step();
    test_connector_read_write();
    test_connector_errors();
    test_adaptive_steps_without_engine();
    test_pause_from_step_stops_run();
    test_reset();
    printf("Results: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
