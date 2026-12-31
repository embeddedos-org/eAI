// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
//
// Unit tests for common/src/runtime_contract.c: the generic runtime vtable
// dispatch (init/load/infer/unload/shutdown) and the adaptive training ops,
// driven through a recording backend. Checks argument guards, the
// "not loaded" and "op not provided" paths, and that backend statuses and
// outputs pass through unchanged. Reload-after-load and failing-unload on
// reload are already covered in test_min.c and are not repeated here.

#include <stdio.h>
#include <string.h>
#include "eai/common.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* ---- recording backend ---- */

static struct {
    int init, load, infer, unload, shutdown;
    int load_adapter, unload_adapter, train_step, save_checkpoint, get_state;
    eai_status_t status;            /* returned by every op */
    char last_path[64];
    const eai_model_manifest_t *last_manifest;
    const void *last_in;
} g_spy;

static int g_ctx_token;

static void spy_reset(eai_status_t status)
{
    memset(&g_spy, 0, sizeof(g_spy));
    g_spy.status = status;
}

static void spy_path(const char *p)
{
    snprintf(g_spy.last_path, sizeof(g_spy.last_path), "%s", p);
}

static eai_status_t spy_init(eai_runtime_t *rt)
{
    g_spy.init++;
    rt->ctx = &g_ctx_token;
    return g_spy.status;
}

static eai_status_t spy_load(eai_runtime_t *rt, const eai_model_manifest_t *m, const char *p)
{
    (void)rt;
    g_spy.load++;
    g_spy.last_manifest = m;
    spy_path(p);
    return g_spy.status;
}

static eai_status_t spy_infer(eai_runtime_t *rt, const eai_inference_input_t *in,
                              eai_inference_output_t *out)
{
    (void)rt;
    g_spy.infer++;
    g_spy.last_in = in;
    snprintf(out->text, sizeof(out->text), "echo:%.*s", (int)in->text_len, in->text);
    out->text_len = strlen(out->text);
    out->tokens_used = 7;
    return g_spy.status;
}

static eai_status_t spy_unload(eai_runtime_t *rt)
{
    (void)rt;
    g_spy.unload++;
    return g_spy.status;
}

static void spy_shutdown(eai_runtime_t *rt)
{
    (void)rt;
    g_spy.shutdown++;
}

static eai_status_t spy_load_adapter(eai_runtime_t *rt, const char *p)
{
    (void)rt;
    g_spy.load_adapter++;
    spy_path(p);
    return g_spy.status;
}

static eai_status_t spy_unload_adapter(eai_runtime_t *rt)
{
    (void)rt;
    g_spy.unload_adapter++;
    return g_spy.status;
}

static eai_status_t spy_train_step(eai_runtime_t *rt, const eai_training_input_t *in,
                                   eai_training_output_t *out)
{
    (void)rt;
    g_spy.train_step++;
    g_spy.last_in = in;
    out->loss = 0.25f;
    out->step_number = 3;
    return g_spy.status;
}

static eai_status_t spy_save_checkpoint(eai_runtime_t *rt, const char *p)
{
    (void)rt;
    g_spy.save_checkpoint++;
    spy_path(p);
    return g_spy.status;
}

static eai_status_t spy_get_state(eai_runtime_t *rt, eai_training_state_t *st)
{
    (void)rt;
    g_spy.get_state++;
    st->total_steps = 42;
    st->adapter_loaded = true;
    return g_spy.status;
}

static const eai_runtime_ops_t full_ops = {
    .name               = "spy",
    .init               = spy_init,
    .load_model         = spy_load,
    .infer              = spy_infer,
    .unload_model       = spy_unload,
    .shutdown           = spy_shutdown,
    .load_adapter       = spy_load_adapter,
    .unload_adapter     = spy_unload_adapter,
    .train_step         = spy_train_step,
    .save_checkpoint    = spy_save_checkpoint,
    .get_training_state = spy_get_state,
};

/* A backend that provides nothing but a name. */
static const eai_runtime_ops_t empty_ops = { .name = "empty" };

static void make_manifest(eai_model_manifest_t *m, const char *name)
{
    memset(m, 0, sizeof(*m));
    snprintf(m->name, sizeof(m->name), "%s", name);
    snprintf(m->version, sizeof(m->version), "1.0");
}

/* init + successful load with the full backend; leaves the spy reset. */
static int loaded_runtime(eai_runtime_t *rt, eai_model_manifest_t *m)
{
    spy_reset(EAI_OK);
    make_manifest(m, "tiny");
    if (eai_runtime_init(rt, &full_ops) != EAI_OK) return 0;
    if (eai_runtime_load(rt, m, "model.bin") != EAI_OK) return 0;
    spy_reset(EAI_OK);
    return 1;
}

/* ---- init ---- */

static void test_init(void)
{
    TEST(init);
    eai_runtime_t rt;
    if (eai_runtime_init(NULL, &full_ops) != EAI_ERR_INVALID ||
        eai_runtime_init(&rt, NULL) != EAI_ERR_INVALID) {
        FAIL("NULL accepted");
        return;
    }
    /* Init wipes a previously used runtime and runs the backend's init. */
    memset(&rt, 0xA5, sizeof(rt));
    spy_reset(EAI_OK);
    if (eai_runtime_init(&rt, &full_ops) != EAI_OK || g_spy.init != 1) { FAIL("ops->init not called"); return; }
    if (rt.ops != &full_ops || rt.loaded || rt.ctx != &g_ctx_token || rt.manifest.name[0] != '\0') {
        FAIL("runtime not reset / ctx set by init lost");
        return;
    }
    /* Backend init failure is returned. */
    spy_reset(EAI_ERR_HW_UNAVAILABLE);
    if (eai_runtime_init(&rt, &full_ops) != EAI_ERR_HW_UNAVAILABLE) { FAIL("init status not returned"); return; }
    /* No init op is fine. */
    memset(&rt, 0xA5, sizeof(rt));
    if (eai_runtime_init(&rt, &empty_ops) != EAI_OK || rt.ctx != NULL || rt.loaded) {
        FAIL("init without op failed");
        return;
    }
    PASS();
}

/* ---- load ---- */

static void test_load(void)
{
    TEST(load);
    eai_runtime_t rt;
    eai_model_manifest_t m;
    make_manifest(&m, "tiny");
    spy_reset(EAI_OK);
    eai_runtime_init(&rt, &full_ops);

    if (eai_runtime_load(NULL, &m, "p") != EAI_ERR_INVALID ||
        eai_runtime_load(&rt, NULL, "p") != EAI_ERR_INVALID ||
        eai_runtime_load(&rt, &m, NULL) != EAI_ERR_INVALID || g_spy.load != 0) {
        FAIL("NULL argument accepted");
        return;
    }
    eai_runtime_t no_ops;
    memset(&no_ops, 0, sizeof(no_ops));
    if (eai_runtime_load(&no_ops, &m, "p") != EAI_ERR_INVALID) { FAIL("runtime without ops accepted"); return; }

    /* Backend failure: status returned, nothing recorded as loaded. */
    spy_reset(EAI_ERR_IO);
    if (eai_runtime_load(&rt, &m, "missing.bin") != EAI_ERR_IO || g_spy.load != 1 ||
        rt.loaded || rt.manifest.name[0] != '\0') {
        FAIL("failed load left runtime loaded");
        return;
    }

    /* Success: backend sees our manifest and path; runtime keeps its own copy. */
    spy_reset(EAI_OK);
    if (eai_runtime_load(&rt, &m, "model.bin") != EAI_OK || g_spy.load != 1 ||
        g_spy.last_manifest != &m || strcmp(g_spy.last_path, "model.bin") != 0) {
        FAIL("backend load not called with caller's arguments");
        return;
    }
    if (!rt.loaded || strcmp(rt.manifest.name, "tiny") != 0 || strcmp(rt.manifest.version, "1.0") != 0) {
        FAIL("manifest not copied on success");
        return;
    }
    make_manifest(&m, "changed");
    if (strcmp(rt.manifest.name, "tiny") != 0) { FAIL("manifest aliased, not copied"); return; }
    PASS();
}

static void test_load_without_backend_op(void)
{
    TEST(load_without_backend_op);
    eai_runtime_t rt;
    eai_model_manifest_t m;
    make_manifest(&m, "tiny");
    eai_runtime_init(&rt, &empty_ops);
    if (eai_runtime_load(&rt, &m, "model.bin") != EAI_ERR_UNSUPPORTED || rt.loaded) {
        FAIL("load without load_model not UNSUPPORTED");
        return;
    }
    PASS();
}

/* ---- infer ---- */

static void test_infer(void)
{
    TEST(infer);
    eai_runtime_t rt;
    eai_model_manifest_t m;
    eai_inference_input_t in = { .text = "hi", .text_len = 2 };
    eai_inference_output_t out;
    memset(&out, 0, sizeof(out));

    spy_reset(EAI_OK);
    eai_runtime_init(&rt, &full_ops);
    if (eai_runtime_infer(&rt, &in, &out) != EAI_ERR_RUNTIME || g_spy.infer != 0) {
        FAIL("infer before load reached backend");
        return;
    }
    if (!loaded_runtime(&rt, &m)) { FAIL("setup failed"); return; }
    if (eai_runtime_infer(NULL, &in, &out) != EAI_ERR_INVALID ||
        eai_runtime_infer(&rt, NULL, &out) != EAI_ERR_INVALID ||
        eai_runtime_infer(&rt, &in, NULL) != EAI_ERR_INVALID || g_spy.infer != 0) {
        FAIL("NULL argument accepted");
        return;
    }
    if (eai_runtime_infer(&rt, &in, &out) != EAI_OK || g_spy.infer != 1 || g_spy.last_in != &in ||
        strcmp(out.text, "echo:hi") != 0 || out.text_len != 7 || out.tokens_used != 7) {
        FAIL("backend output not passed through");
        return;
    }
    g_spy.status = EAI_ERR_TIMEOUT;
    if (eai_runtime_infer(&rt, &in, &out) != EAI_ERR_TIMEOUT) { FAIL("backend status not returned"); return; }

    /* Loaded runtime whose backend has no infer op. */
    eai_runtime_t bare;
    eai_runtime_init(&bare, &empty_ops);
    bare.loaded = true;
    if (eai_runtime_infer(&bare, &in, &out) != EAI_ERR_UNSUPPORTED) { FAIL("missing infer not UNSUPPORTED"); return; }
    PASS();
}

/* ---- unload / shutdown ---- */

static void test_unload(void)
{
    TEST(unload);
    eai_runtime_t rt;
    eai_model_manifest_t m;
    if (eai_runtime_unload(NULL) != EAI_ERR_INVALID) { FAIL("NULL accepted"); return; }

    spy_reset(EAI_OK);
    eai_runtime_init(&rt, &full_ops);
    if (eai_runtime_unload(&rt) != EAI_OK || g_spy.unload != 0) {
        FAIL("unload of unloaded runtime reached backend");
        return;
    }
    if (!loaded_runtime(&rt, &m)) { FAIL("setup failed"); return; }
    if (eai_runtime_unload(&rt) != EAI_OK || g_spy.unload != 1 || rt.loaded ||
        rt.manifest.name[0] != '\0') {
        FAIL("unload did not clear loaded state");
        return;
    }
    /* Second unload is a no-op. */
    if (eai_runtime_unload(&rt) != EAI_OK || g_spy.unload != 1) { FAIL("double unload reached backend"); return; }

    /* Backend without unload_model: state is still cleared. */
    eai_runtime_t bare;
    eai_runtime_init(&bare, &empty_ops);
    bare.loaded = true;
    snprintf(bare.manifest.name, sizeof(bare.manifest.name), "x");
    if (eai_runtime_unload(&bare) != EAI_OK || bare.loaded || bare.manifest.name[0] != '\0') {
        FAIL("unload without op kept state");
        return;
    }
    PASS();
}

static void test_shutdown(void)
{
    TEST(shutdown);
    eai_runtime_shutdown(NULL);
    eai_runtime_t rt;
    memset(&rt, 0, sizeof(rt));
    eai_runtime_shutdown(&rt);  /* no ops: must not crash */
    eai_runtime_init(&rt, &empty_ops);
    eai_runtime_shutdown(&rt);  /* no shutdown op: must not crash */
    spy_reset(EAI_OK);
    eai_runtime_init(&rt, &full_ops);
    eai_runtime_shutdown(&rt);
    if (g_spy.shutdown != 1) { FAIL("ops->shutdown not called once"); return; }
    PASS();
}

/* ---- adaptive ops ---- */

static void test_adapter_ops(void)
{
    TEST(adapter_ops);
    eai_runtime_t rt;
    eai_model_manifest_t m;

    spy_reset(EAI_OK);
    eai_runtime_init(&rt, &full_ops);
    if (eai_runtime_load_adapter(&rt, "a.lora") != EAI_ERR_RUNTIME || g_spy.load_adapter != 0) {
        FAIL("adapter loaded before model");
        return;
    }
    if (!loaded_runtime(&rt, &m)) { FAIL("setup failed"); return; }
    if (eai_runtime_load_adapter(NULL, "a.lora") != EAI_ERR_INVALID ||
        eai_runtime_load_adapter(&rt, NULL) != EAI_ERR_INVALID ||
        eai_runtime_unload_adapter(NULL) != EAI_ERR_INVALID || g_spy.load_adapter != 0) {
        FAIL("NULL argument accepted");
        return;
    }
    if (eai_runtime_load_adapter(&rt, "a.lora") != EAI_OK || g_spy.load_adapter != 1 ||
        strcmp(g_spy.last_path, "a.lora") != 0) {
        FAIL("adapter path not passed to backend");
        return;
    }
    if (eai_runtime_unload_adapter(&rt) != EAI_OK || g_spy.unload_adapter != 1) {
        FAIL("unload_adapter not dispatched");
        return;
    }
    g_spy.status = EAI_ERR_ADAPTER;
    if (eai_runtime_load_adapter(&rt, "bad.lora") != EAI_ERR_ADAPTER ||
        eai_runtime_unload_adapter(&rt) != EAI_ERR_ADAPTER) {
        FAIL("adapter backend status not returned");
        return;
    }
    eai_runtime_t bare;
    eai_runtime_init(&bare, &empty_ops);
    bare.loaded = true;
    if (eai_runtime_load_adapter(&bare, "a.lora") != EAI_ERR_UNSUPPORTED ||
        eai_runtime_unload_adapter(&bare) != EAI_ERR_UNSUPPORTED) {
        FAIL("missing adapter ops not UNSUPPORTED");
        return;
    }
    PASS();
}

static void test_train_step(void)
{
    TEST(train_step);
    eai_runtime_t rt;
    eai_model_manifest_t m;
    eai_training_input_t in = { .input_text = "q", .target_text = "a", .learning_rate = 1e-4f, .lora_rank = 8 };
    eai_training_output_t out;
    memset(&out, 0, sizeof(out));

    spy_reset(EAI_OK);
    eai_runtime_init(&rt, &full_ops);
    if (eai_runtime_train_step(&rt, &in, &out) != EAI_ERR_RUNTIME || g_spy.train_step != 0) {
        FAIL("train_step before load reached backend");
        return;
    }
    if (!loaded_runtime(&rt, &m)) { FAIL("setup failed"); return; }
    if (eai_runtime_train_step(NULL, &in, &out) != EAI_ERR_INVALID ||
        eai_runtime_train_step(&rt, NULL, &out) != EAI_ERR_INVALID ||
        eai_runtime_train_step(&rt, &in, NULL) != EAI_ERR_INVALID || g_spy.train_step != 0) {
        FAIL("NULL argument accepted");
        return;
    }
    if (eai_runtime_train_step(&rt, &in, &out) != EAI_OK || g_spy.train_step != 1 ||
        g_spy.last_in != &in || out.loss != 0.25f || out.step_number != 3) {
        FAIL("training output not passed through");
        return;
    }
    g_spy.status = EAI_ERR_LEARNING;
    if (eai_runtime_train_step(&rt, &in, &out) != EAI_ERR_LEARNING) { FAIL("backend status not returned"); return; }

    eai_runtime_t bare;
    eai_runtime_init(&bare, &empty_ops);
    bare.loaded = true;
    if (eai_runtime_train_step(&bare, &in, &out) != EAI_ERR_UNSUPPORTED) {
        FAIL("missing train_step not UNSUPPORTED");
        return;
    }
    PASS();
}

static void test_checkpoint_and_training_state(void)
{
    TEST(checkpoint_and_training_state);
    eai_runtime_t rt;
    eai_model_manifest_t m;
    eai_training_state_t st;
    memset(&st, 0, sizeof(st));
    if (!loaded_runtime(&rt, &m)) { FAIL("setup failed"); return; }

    if (eai_runtime_save_checkpoint(NULL, "ck") != EAI_ERR_INVALID ||
        eai_runtime_save_checkpoint(&rt, NULL) != EAI_ERR_INVALID ||
        eai_runtime_get_training_state(NULL, &st) != EAI_ERR_INVALID ||
        eai_runtime_get_training_state(&rt, NULL) != EAI_ERR_INVALID ||
        g_spy.save_checkpoint != 0 || g_spy.get_state != 0) {
        FAIL("NULL argument accepted");
        return;
    }
    if (eai_runtime_save_checkpoint(&rt, "ckpt.bin") != EAI_OK || g_spy.save_checkpoint != 1 ||
        strcmp(g_spy.last_path, "ckpt.bin") != 0) {
        FAIL("checkpoint path not passed to backend");
        return;
    }
    if (eai_runtime_get_training_state(&rt, &st) != EAI_OK || g_spy.get_state != 1 ||
        st.total_steps != 42 || !st.adapter_loaded) {
        FAIL("training state not passed through");
        return;
    }
    g_spy.status = EAI_ERR_IO;
    if (eai_runtime_save_checkpoint(&rt, "ro/ckpt.bin") != EAI_ERR_IO ||
        eai_runtime_get_training_state(&rt, &st) != EAI_ERR_IO) {
        FAIL("backend status not returned");
        return;
    }
    eai_runtime_t bare;
    eai_runtime_init(&bare, &empty_ops);
    bare.loaded = true;
    if (eai_runtime_save_checkpoint(&bare, "ck") != EAI_ERR_UNSUPPORTED ||
        eai_runtime_get_training_state(&bare, &st) != EAI_ERR_UNSUPPORTED) {
        FAIL("missing ops not UNSUPPORTED");
        return;
    }
    PASS();
}

/* ---- integration: one full lifecycle, each backend op exactly once ---- */

static void test_full_lifecycle(void)
{
    TEST(full_lifecycle);
    eai_runtime_t rt;
    eai_model_manifest_t m;
    eai_inference_input_t in = { .text = "x", .text_len = 1 };
    eai_inference_output_t out;
    eai_training_input_t tin = { .input_text = "q", .target_text = "a", .learning_rate = 1e-4f, .lora_rank = 4 };
    eai_training_output_t tout;
    eai_training_state_t st;

    make_manifest(&m, "life");
    spy_reset(EAI_OK);
    if (eai_runtime_init(&rt, &full_ops) != EAI_OK ||
        eai_runtime_load(&rt, &m, "m.bin") != EAI_OK ||
        eai_runtime_infer(&rt, &in, &out) != EAI_OK ||
        eai_runtime_load_adapter(&rt, "a.lora") != EAI_OK ||
        eai_runtime_train_step(&rt, &tin, &tout) != EAI_OK ||
        eai_runtime_save_checkpoint(&rt, "c.bin") != EAI_OK ||
        eai_runtime_get_training_state(&rt, &st) != EAI_OK ||
        eai_runtime_unload_adapter(&rt) != EAI_OK ||
        eai_runtime_unload(&rt) != EAI_OK) {
        FAIL("lifecycle step failed");
        return;
    }
    eai_runtime_shutdown(&rt);
    if (g_spy.init != 1 || g_spy.load != 1 || g_spy.infer != 1 || g_spy.load_adapter != 1 ||
        g_spy.train_step != 1 || g_spy.save_checkpoint != 1 || g_spy.get_state != 1 ||
        g_spy.unload_adapter != 1 || g_spy.unload != 1 || g_spy.shutdown != 1) {
        FAIL("a backend op was skipped or called twice");
        return;
    }
    /* After unload the runtime refuses inference again. */
    if (eai_runtime_infer(&rt, &in, &out) != EAI_ERR_RUNTIME) { FAIL("infer after unload accepted"); return; }
    PASS();
}

int main(void)
{
    printf("=== EAI Runtime Contract Tests ===\n");

    test_init();
    test_load();
    test_load_without_backend_op();
    test_infer();
    test_unload();
    test_shutdown();
    test_adapter_ops();
    test_train_step();
    test_checkpoint_and_training_state();
    test_full_lifecycle();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
