// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_runtime_manager.c
 * @brief Tests for the framework runtime manager (framework/src/runtime_manager.c).
 *
 * The backends are in-test mocks behind the real runtime contract
 * (common/src/runtime_contract.c), so the manager's routing, index checks,
 * load/unload bookkeeping and shutdown are exercised end to end. Each mock
 * embeds its ops table as the first member, so a callback recovers its own
 * counters from rt->ops.
 */

#include "eai_fw/runtime_manager.h"
#include "eai_fw/orchestrator.h"

#include <stdio.h>
#include <string.h>

static int tests_run = 0;
static int tests_passed = 0;

#define CHECK(cond, msg)                                                  \
    do {                                                                  \
        tests_run++;                                                      \
        if (!(cond)) {                                                    \
            printf("  [FAIL] %s (line %d)\n", (msg), __LINE__);           \
            return 1;                                                     \
        }                                                                 \
        tests_passed++;                                                   \
    } while (0)

typedef struct {
    eai_runtime_ops_t ops;           /* must stay first */
    int               id;
    eai_status_t      init_ret;
    eai_status_t      load_ret;
    eai_status_t      unload_ret;
    int               init_calls;
    int               load_calls;
    int               infer_calls;
    int               unload_calls;
    int               shutdown_calls;
    char              last_path[64];
    char              last_input[64];
} mock_backend_t;

static mock_backend_t *mock_of(eai_runtime_t *rt)
{
    return (mock_backend_t *)(void *)rt->ops;
}

static eai_status_t mock_init(eai_runtime_t *rt)
{
    mock_backend_t *m = mock_of(rt);
    m->init_calls++;
    return m->init_ret;
}

static eai_status_t mock_load(eai_runtime_t *rt, const eai_model_manifest_t *manifest,
                              const char *path)
{
    mock_backend_t *m = mock_of(rt);
    (void)manifest;
    m->load_calls++;
    snprintf(m->last_path, sizeof(m->last_path), "%s", path);
    return m->load_ret;
}

static eai_status_t mock_infer(eai_runtime_t *rt, const eai_inference_input_t *in,
                               eai_inference_output_t *out)
{
    mock_backend_t *m = mock_of(rt);
    m->infer_calls++;
    snprintf(m->last_input, sizeof(m->last_input), "%.*s", (int)in->text_len,
             in->text ? in->text : "");
    out->text_len = (size_t)snprintf(out->text, sizeof(out->text), "backend-%d", m->id);
    out->confidence = 0.5f;
    return EAI_OK;
}

static eai_status_t mock_unload(eai_runtime_t *rt)
{
    mock_backend_t *m = mock_of(rt);
    m->unload_calls++;
    return m->unload_ret;
}

static void mock_shutdown(eai_runtime_t *rt)
{
    mock_of(rt)->shutdown_calls++;
}

static void mock_setup(mock_backend_t *m, int id, const char *name)
{
    memset(m, 0, sizeof(*m));
    m->ops.name = name;
    m->ops.init = mock_init;
    m->ops.load_model = mock_load;
    m->ops.infer = mock_infer;
    m->ops.unload_model = mock_unload;
    m->ops.shutdown = mock_shutdown;
    m->id = id;
    m->init_ret = EAI_OK;
    m->load_ret = EAI_OK;
    m->unload_ret = EAI_OK;
}

static eai_fw_runtime_manager_t g_mgr;
static mock_backend_t g_mock[EAI_FW_MAX_RUNTIMES + 1];
static eai_model_manifest_t g_manifest;

static eai_inference_input_t text_input(const char *s)
{
    eai_inference_input_t in;
    memset(&in, 0, sizeof(in));
    in.text = s;
    in.text_len = strlen(s);
    return in;
}

static int test_init_and_add(void)
{
    printf("-- init / add --\n");

    CHECK(eai_fw_rtmgr_init(NULL) == EAI_ERR_INVALID, "NULL manager rejected");

    memset(&g_mgr, 0x5A, sizeof(g_mgr));
    CHECK(eai_fw_rtmgr_init(&g_mgr) == EAI_OK, "init succeeds");
    CHECK(g_mgr.count == 0, "no runtimes after init");
    CHECK(g_mgr.active_index == -1, "no active runtime after init");

    mock_setup(&g_mock[0], 0, "mock-a");
    mock_setup(&g_mock[1], 1, "mock-b");

    CHECK(eai_fw_rtmgr_add(NULL, &g_mock[0].ops) == EAI_ERR_INVALID, "add NULL manager");
    CHECK(eai_fw_rtmgr_add(&g_mgr, NULL) == EAI_ERR_INVALID, "add NULL ops");
    CHECK(g_mgr.count == 0, "rejected adds change nothing");

    CHECK(eai_fw_rtmgr_add(&g_mgr, &g_mock[0].ops) == EAI_OK, "add first runtime");
    CHECK(g_mock[0].init_calls == 1, "backend init called once");
    CHECK(g_mgr.count == 1, "count is 1");
    CHECK(g_mgr.active_index == 0, "first runtime becomes active");
    CHECK(g_mgr.runtimes[0].ops == &g_mock[0].ops, "slot 0 holds first backend");

    CHECK(eai_fw_rtmgr_add(&g_mgr, &g_mock[1].ops) == EAI_OK, "add second runtime");
    CHECK(g_mgr.count == 2, "count is 2");
    CHECK(g_mgr.active_index == 0, "adding does not change the active runtime");

    /* A backend whose init fails is not registered and leaves no gap. */
    mock_setup(&g_mock[2], 2, "mock-broken");
    g_mock[2].init_ret = EAI_ERR_RUNTIME;
    CHECK(eai_fw_rtmgr_add(&g_mgr, &g_mock[2].ops) == EAI_ERR_RUNTIME,
          "backend init failure propagated");
    CHECK(g_mgr.count == 2, "failed backend not counted");
    g_mock[2].init_ret = EAI_OK;
    CHECK(eai_fw_rtmgr_add(&g_mgr, &g_mock[2].ops) == EAI_OK, "retry after init failure");
    CHECK(g_mgr.count == 3 && g_mgr.runtimes[2].ops == &g_mock[2].ops,
          "retried backend takes the next slot");

    printf("  [PASS] init / add\n");
    return 0;
}

static int test_capacity(void)
{
    printf("-- capacity --\n");

    eai_fw_rtmgr_init(&g_mgr);
    for (int i = 0; i < EAI_FW_MAX_RUNTIMES; i++) {
        mock_setup(&g_mock[i], i, "mock");
        CHECK(eai_fw_rtmgr_add(&g_mgr, &g_mock[i].ops) == EAI_OK, "add below limit");
    }
    CHECK(g_mgr.count == EAI_FW_MAX_RUNTIMES, "manager full");

    mock_setup(&g_mock[EAI_FW_MAX_RUNTIMES], 99, "mock-extra");
    CHECK(eai_fw_rtmgr_add(&g_mgr, &g_mock[EAI_FW_MAX_RUNTIMES].ops) == EAI_ERR_NOMEM,
          "add past limit rejected");
    CHECK(g_mock[EAI_FW_MAX_RUNTIMES].init_calls == 0, "rejected backend not initialised");
    CHECK(g_mgr.count == EAI_FW_MAX_RUNTIMES, "count unchanged");

    CHECK(eai_fw_rtmgr_select(&g_mgr, EAI_FW_MAX_RUNTIMES - 1) == EAI_OK,
          "last slot selectable");

    printf("  [PASS] capacity\n");
    return 0;
}

static int test_load_and_infer_routing(void)
{
    printf("-- load / infer routing --\n");
    eai_inference_output_t out;
    eai_inference_input_t in = text_input("hello");

    eai_fw_rtmgr_init(&g_mgr);
    mock_setup(&g_mock[0], 0, "mock-a");
    mock_setup(&g_mock[1], 1, "mock-b");
    eai_fw_rtmgr_add(&g_mgr, &g_mock[0].ops);
    eai_fw_rtmgr_add(&g_mgr, &g_mock[1].ops);
    memset(&g_manifest, 0, sizeof(g_manifest));
    snprintf(g_manifest.name, sizeof(g_manifest.name), "%s", "tiny");

    /* Index validation on load. */
    CHECK(eai_fw_rtmgr_load_model(NULL, 0, &g_manifest, "m.bin") == EAI_ERR_INVALID,
          "load NULL manager");
    CHECK(eai_fw_rtmgr_load_model(&g_mgr, -1, &g_manifest, "m.bin") == EAI_ERR_INVALID,
          "load negative index");
    CHECK(eai_fw_rtmgr_load_model(&g_mgr, 2, &g_manifest, "m.bin") == EAI_ERR_INVALID,
          "load index == count");
    CHECK(eai_fw_rtmgr_load_model(&g_mgr, 0, NULL, "m.bin") == EAI_ERR_INVALID,
          "load NULL manifest");
    CHECK(eai_fw_rtmgr_load_model(&g_mgr, 0, &g_manifest, NULL) == EAI_ERR_INVALID,
          "load NULL path");
    CHECK(g_mock[0].load_calls == 0 && g_mock[1].load_calls == 0,
          "no backend reached by invalid loads");

    /* Infer before load reports a runtime error, not success. */
    CHECK(eai_fw_rtmgr_infer(&g_mgr, 0, &in, &out) == EAI_ERR_RUNTIME,
          "infer on unloaded runtime refused");
    CHECK(g_mock[0].infer_calls == 0, "backend infer not reached before load");

    CHECK(eai_fw_rtmgr_load_model(&g_mgr, 1, &g_manifest, "b.bin") == EAI_OK,
          "load into runtime 1");
    CHECK(g_mock[1].load_calls == 1 && strcmp(g_mock[1].last_path, "b.bin") == 0,
          "path forwarded to runtime 1");
    CHECK(g_mock[0].load_calls == 0, "runtime 0 untouched");
    CHECK(g_mgr.runtimes[1].loaded, "runtime 1 marked loaded");
    CHECK(strcmp(g_mgr.runtimes[1].manifest.name, "tiny") == 0, "manifest recorded");

    /* Explicit index. */
    memset(&out, 0, sizeof(out));
    CHECK(eai_fw_rtmgr_infer(&g_mgr, 1, &in, &out) == EAI_OK, "infer on runtime 1");
    CHECK(strcmp(out.text, "backend-1") == 0, "output from runtime 1");
    CHECK(strcmp(g_mock[1].last_input, "hello") == 0, "input forwarded");

    /* -1 routes to the active runtime: 0 is active and not loaded. */
    CHECK(eai_fw_rtmgr_infer(&g_mgr, -1, &in, &out) == EAI_ERR_RUNTIME,
          "-1 routes to active runtime 0 (unloaded)");
    CHECK(eai_fw_rtmgr_select(&g_mgr, 1) == EAI_OK, "select runtime 1");
    CHECK(g_mgr.active_index == 1, "active index updated");
    memset(&out, 0, sizeof(out));
    CHECK(eai_fw_rtmgr_infer(&g_mgr, -1, &in, &out) == EAI_OK, "-1 routes to runtime 1");
    CHECK(strcmp(out.text, "backend-1") == 0, "active runtime produced the output");
    CHECK(g_mock[1].infer_calls == 2 && g_mock[0].infer_calls == 0, "call counts per backend");

    /* Index and argument validation on infer. */
    CHECK(eai_fw_rtmgr_infer(NULL, 0, &in, &out) == EAI_ERR_INVALID, "infer NULL manager");
    CHECK(eai_fw_rtmgr_infer(&g_mgr, 2, &in, &out) == EAI_ERR_INVALID, "infer index == count");
    CHECK(eai_fw_rtmgr_infer(&g_mgr, 1, NULL, &out) == EAI_ERR_INVALID, "infer NULL input");
    CHECK(eai_fw_rtmgr_infer(&g_mgr, 1, &in, NULL) == EAI_ERR_INVALID, "infer NULL output");

    /* Select validation leaves the active runtime alone. */
    CHECK(eai_fw_rtmgr_select(NULL, 0) == EAI_ERR_INVALID, "select NULL manager");
    CHECK(eai_fw_rtmgr_select(&g_mgr, -1) == EAI_ERR_INVALID, "select negative");
    CHECK(eai_fw_rtmgr_select(&g_mgr, 2) == EAI_ERR_INVALID, "select index == count");
    CHECK(g_mgr.active_index == 1, "active index unchanged by rejected select");

    /* Failed backend load leaves the runtime unloaded. */
    g_mock[0].load_ret = EAI_ERR_IO;
    CHECK(eai_fw_rtmgr_load_model(&g_mgr, 0, &g_manifest, "a.bin") == EAI_ERR_IO,
          "backend load failure propagated");
    CHECK(!g_mgr.runtimes[0].loaded, "failed load not marked loaded");

    /* Reload unloads the previous model first. */
    CHECK(eai_fw_rtmgr_load_model(&g_mgr, 1, &g_manifest, "b2.bin") == EAI_OK, "reload");
    CHECK(g_mock[1].unload_calls == 1 && g_mock[1].load_calls == 2,
          "reload unloads then loads");

    printf("  [PASS] load / infer routing\n");
    return 0;
}

static int test_empty_manager(void)
{
    printf("-- empty manager --\n");
    eai_inference_output_t out;
    eai_inference_input_t in = text_input("x");

    eai_fw_rtmgr_init(&g_mgr);
    CHECK(eai_fw_rtmgr_infer(&g_mgr, -1, &in, &out) == EAI_ERR_INVALID,
          "infer with no active runtime refused");
    CHECK(eai_fw_rtmgr_infer(&g_mgr, 0, &in, &out) == EAI_ERR_INVALID,
          "infer index 0 with no runtimes refused");
    CHECK(eai_fw_rtmgr_select(&g_mgr, 0) == EAI_ERR_INVALID, "select with no runtimes");
    CHECK(eai_fw_rtmgr_load_model(&g_mgr, 0, &g_manifest, "m.bin") == EAI_ERR_INVALID,
          "load with no runtimes");

    eai_fw_rtmgr_shutdown(NULL);
    eai_fw_rtmgr_shutdown(&g_mgr);
    CHECK(g_mgr.count == 0 && g_mgr.active_index == -1, "shutdown of empty manager");

    printf("  [PASS] empty manager\n");
    return 0;
}

static int test_shutdown(void)
{
    printf("-- shutdown --\n");
    eai_inference_output_t out;
    eai_inference_input_t in = text_input("x");

    eai_fw_rtmgr_init(&g_mgr);
    for (int i = 0; i < 3; i++) {
        mock_setup(&g_mock[i], i, "mock");
        eai_fw_rtmgr_add(&g_mgr, &g_mock[i].ops);
    }
    eai_fw_rtmgr_load_model(&g_mgr, 0, &g_manifest, "a.bin");
    eai_fw_rtmgr_load_model(&g_mgr, 2, &g_manifest, "c.bin");
    eai_fw_rtmgr_select(&g_mgr, 2);

    eai_fw_rtmgr_shutdown(&g_mgr);
    CHECK(g_mock[0].unload_calls == 1, "loaded runtime 0 unloaded");
    CHECK(g_mock[1].unload_calls == 0, "unloaded runtime 1 not unloaded again");
    CHECK(g_mock[2].unload_calls == 1, "loaded runtime 2 unloaded");
    CHECK(g_mock[0].shutdown_calls == 1 && g_mock[1].shutdown_calls == 1 &&
              g_mock[2].shutdown_calls == 1,
          "every runtime shut down once");
    CHECK(!g_mgr.runtimes[0].loaded && !g_mgr.runtimes[2].loaded, "loaded flags cleared");
    CHECK(g_mgr.count == 0, "count reset");
    CHECK(g_mgr.active_index == -1, "active index reset");
    CHECK(eai_fw_rtmgr_infer(&g_mgr, -1, &in, &out) == EAI_ERR_INVALID,
          "infer after shutdown refused");
    CHECK(eai_fw_rtmgr_infer(&g_mgr, 2, &in, &out) == EAI_ERR_INVALID,
          "old index invalid after shutdown");

    /* Second shutdown touches no backend. */
    eai_fw_rtmgr_shutdown(&g_mgr);
    CHECK(g_mock[0].shutdown_calls == 1, "second shutdown is a no-op");

    /* The manager is reusable. */
    mock_setup(&g_mock[3], 3, "mock-d");
    CHECK(eai_fw_rtmgr_add(&g_mgr, &g_mock[3].ops) == EAI_OK, "add after shutdown");
    CHECK(g_mgr.count == 1 && g_mgr.active_index == 0, "fresh runtime active at slot 0");

    /* Slots 1 and 2 still hold the old backends' ops pointers; index == count
     * must be refused before they are reached. */
    CHECK(eai_fw_rtmgr_infer(&g_mgr, 1, &in, &out) == EAI_ERR_INVALID,
          "infer on stale slot past count refused");
    CHECK(eai_fw_rtmgr_load_model(&g_mgr, 1, &g_manifest, "x.bin") == EAI_ERR_INVALID,
          "load on stale slot past count refused");
    CHECK(g_mock[1].load_calls == 0, "stale backend not reached by load");
    CHECK(eai_fw_rtmgr_select(&g_mgr, 1) == EAI_ERR_INVALID,
          "select stale slot past count refused");

    printf("  [PASS] shutdown\n");
    return 0;
}

static int test_orchestrator_infer_step(void)
{
    printf("-- orchestrator INFER step --\n");
    static eai_fw_orchestrator_t orch;
    static eai_workflow_t wf;
    static eai_fw_policy_t policy;

    eai_fw_rtmgr_init(&g_mgr);
    mock_setup(&g_mock[0], 0, "mock-a");
    mock_setup(&g_mock[1], 1, "mock-b");
    eai_fw_rtmgr_add(&g_mgr, &g_mock[0].ops);
    eai_fw_rtmgr_add(&g_mgr, &g_mock[1].ops);
    eai_fw_rtmgr_load_model(&g_mgr, 1, &g_manifest, "b.bin");
    eai_fw_rtmgr_select(&g_mgr, 1);

    memset(&wf, 0, sizeof(wf));
    wf.name = "infer-once";
    wf.step_count = 1;
    wf.steps[0].type = EAI_STEP_INFER;
    wf.steps[0].name = "infer";
    wf.steps[0].target = "model";
    wf.steps[0].params[0].key = "text";
    wf.steps[0].params[0].value = "ping";
    wf.steps[0].param_count = 1;
    wf.steps[0].next_on_success = -1;
    wf.steps[0].next_on_failure = -1;

    /* An initialised policy with no rules allows every step. */
    CHECK(eai_fw_policy_init(&policy) == EAI_OK, "policy init");
    CHECK(eai_fw_orch_init(&orch, &g_mgr, NULL, NULL, &policy) == EAI_OK,
          "orchestrator init");
    CHECK(eai_fw_orch_load_workflow(&orch, &wf) == EAI_OK, "workflow loaded");
    CHECK(eai_fw_orch_run(&orch) == EAI_OK, "workflow runs");
    CHECK(g_mock[1].infer_calls == 1 && strcmp(g_mock[1].last_input, "ping") == 0,
          "INFER step reached the selected runtime");
    CHECK(g_mock[0].infer_calls == 0, "unselected runtime not called");

    /* Selecting the unloaded runtime makes the same workflow fail. */
    eai_fw_rtmgr_select(&g_mgr, 0);
    CHECK(eai_fw_orch_run(&orch) == EAI_ERR_RUNTIME,
          "INFER on unloaded active runtime fails the workflow");

    eai_fw_rtmgr_shutdown(&g_mgr);
    printf("  [PASS] orchestrator INFER step\n");
    return 0;
}

int main(void)
{
    printf("=== eAI Framework Runtime Manager Tests ===\n\n");

    if (test_init_and_add()) return 1;
    if (test_capacity()) return 1;
    if (test_load_and_infer_routing()) return 1;
    if (test_empty_manager()) return 1;
    if (test_shutdown()) return 1;
    if (test_orchestrator_infer_step()) return 1;

    printf("\n=== %d/%d checks passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
