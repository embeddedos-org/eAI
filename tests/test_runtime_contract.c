// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_runtime_contract.c
 * @brief Unit tests for every generic runtime contract wrapper in common/src/runtime_contract.c
 */
#include "eai/runtime_contract.h"

#include <stdio.h>
#include <string.h>

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while (0)
#define PASS()     do { tests_passed++; printf("[PASS]\n"); } while (0)
#define FAIL(msg)  do { tests_failed++; printf("[FAIL] %s\n", msg); } while (0)
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        tests_failed++; \
        printf("[FAIL] line %d: %s\n", __LINE__, msg); \
        return; \
    } \
} while (0)

typedef struct {
    int          init_calls;
    int          load_calls;
    int          infer_calls;
    int          unload_calls;
    int          shutdown_calls;
    int          load_adapter_calls;
    int          unload_adapter_calls;
    int          train_step_calls;
    int          save_checkpoint_calls;
    int          get_training_state_calls;
    eai_status_t next_status;
    char         last_path[128];
} spy_state_t;

static spy_state_t g_spy;

static void spy_reset(eai_status_t st)
{
    memset(&g_spy, 0, sizeof(g_spy));
    g_spy.next_status = st;
}

static eai_status_t spy_init(eai_runtime_t *rt)
{
    (void)rt;
    g_spy.init_calls++;
    return g_spy.next_status;
}

static eai_status_t spy_load_model(eai_runtime_t *rt, const eai_model_manifest_t *m, const char *path)
{
    (void)rt; (void)m;
    g_spy.load_calls++;
    if (path) {
        strncpy(g_spy.last_path, path, sizeof(g_spy.last_path) - 1);
        g_spy.last_path[sizeof(g_spy.last_path) - 1] = '\0';
    }
    return g_spy.next_status;
}

static eai_status_t spy_infer(eai_runtime_t *rt, const eai_inference_input_t *in, eai_inference_output_t *out)
{
    (void)rt;
    g_spy.infer_calls++;
    if (g_spy.next_status == EAI_OK) {
        const char *msg = in->text ? in->text : "ok";
        snprintf(out->text, sizeof(out->text), "echo:%s", msg);
        out->text_len = strlen(out->text);
        out->tokens_used = 7;
        out->confidence = 0.75f;
    }
    return g_spy.next_status;
}

static eai_status_t spy_unload_model(eai_runtime_t *rt)
{
    (void)rt;
    g_spy.unload_calls++;
    return g_spy.next_status;
}

static void spy_shutdown(eai_runtime_t *rt)
{
    (void)rt;
    g_spy.shutdown_calls++;
}

static eai_status_t spy_load_adapter(eai_runtime_t *rt, const char *path)
{
    (void)rt;
    g_spy.load_adapter_calls++;
    if (path) {
        strncpy(g_spy.last_path, path, sizeof(g_spy.last_path) - 1);
        g_spy.last_path[sizeof(g_spy.last_path) - 1] = '\0';
    }
    return g_spy.next_status;
}

static eai_status_t spy_unload_adapter(eai_runtime_t *rt)
{
    (void)rt;
    g_spy.unload_adapter_calls++;
    return g_spy.next_status;
}

static eai_status_t spy_train_step(eai_runtime_t *rt, const eai_training_input_t *in, eai_training_output_t *out)
{
    (void)rt; (void)in;
    g_spy.train_step_calls++;
    if (g_spy.next_status == EAI_OK) {
        out->loss = 0.42f;
        out->step_number = 5;
        out->tokens_processed = 64;
    }
    return g_spy.next_status;
}

static eai_status_t spy_save_checkpoint(eai_runtime_t *rt, const char *path)
{
    (void)rt;
    g_spy.save_checkpoint_calls++;
    if (path) {
        strncpy(g_spy.last_path, path, sizeof(g_spy.last_path) - 1);
        g_spy.last_path[sizeof(g_spy.last_path) - 1] = '\0';
    }
    return g_spy.next_status;
}

static eai_status_t spy_get_training_state(eai_runtime_t *rt, eai_training_state_t *state)
{
    (void)rt;
    g_spy.get_training_state_calls++;
    if (g_spy.next_status == EAI_OK) {
        state->total_steps = 12;
        state->current_loss = 0.31f;
        state->adapter_loaded = true;
    }
    return g_spy.next_status;
}

static const eai_runtime_ops_t g_empty_ops = {
    .name = "empty",
};

static const eai_runtime_ops_t g_full_ops = {
    .name               = "spy-full",
    .init               = spy_init,
    .load_model         = spy_load_model,
    .infer              = spy_infer,
    .unload_model       = spy_unload_model,
    .shutdown           = spy_shutdown,
    .load_adapter       = spy_load_adapter,
    .unload_adapter     = spy_unload_adapter,
    .train_step         = spy_train_step,
    .save_checkpoint    = spy_save_checkpoint,
    .get_training_state = spy_get_training_state,
};

static void test_init_and_shutdown(void)
{
    TEST(init_and_shutdown);
    eai_runtime_t rt;

    CHECK(eai_runtime_init(NULL, &g_full_ops) == EAI_ERR_INVALID, "NULL rt init");
    CHECK(eai_runtime_init(&rt, NULL) == EAI_ERR_INVALID, "NULL ops init");

    spy_reset(EAI_OK);
    CHECK(eai_runtime_init(&rt, &g_empty_ops) == EAI_OK, "init with NULL ops->init");
    CHECK(rt.ops == &g_empty_ops, "rt.ops set on empty init");
    CHECK(!rt.loaded, "rt.loaded false after init");
    eai_runtime_shutdown(NULL);
    eai_runtime_shutdown(&rt);

    /* Backend init error leaves rt.ops assigned and rt.loaded false. */
    spy_reset(EAI_ERR_HW_UNAVAILABLE);
    CHECK(eai_runtime_init(&rt, &g_full_ops) == EAI_ERR_HW_UNAVAILABLE, "backend init status propagated");
    CHECK(g_spy.init_calls == 1, "init callback called once");
    CHECK(rt.ops == &g_full_ops, "rt.ops retained after failed backend init");
    CHECK(!rt.loaded, "rt.loaded false after failed backend init");

    spy_reset(EAI_OK);
    CHECK(eai_runtime_init(&rt, &g_full_ops) == EAI_OK, "full init succeeded");
    CHECK(g_spy.init_calls == 1, "full init called once");
    eai_runtime_shutdown(&rt);
    CHECK(g_spy.shutdown_calls == 1, "shutdown callback called once");
    PASS();
}

static void test_load_infer_unload(void)
{
    TEST(load_infer_unload);
    eai_runtime_t rt;
    eai_model_manifest_t m;
    eai_inference_input_t in = { .text = "ping", .text_len = 4 };
    eai_inference_output_t out;
    memset(&m, 0, sizeof(m));
    strncpy(m.name, "model-a", sizeof(m.name) - 1);

    /* NULL and empty-vtable cases */
    CHECK(eai_runtime_init(&rt, &g_empty_ops) == EAI_OK, "setup empty init");
    CHECK(eai_runtime_load(NULL, &m, "a") == EAI_ERR_INVALID, "load NULL rt");
    CHECK(eai_runtime_load(&rt, NULL, "a") == EAI_ERR_INVALID, "load NULL manifest");
    CHECK(eai_runtime_load(&rt, &m, NULL) == EAI_ERR_INVALID, "load NULL path");
    CHECK(eai_runtime_load(&rt, &m, "a") == EAI_ERR_UNSUPPORTED, "load NULL callback");

    CHECK(eai_runtime_infer(NULL, &in, &out) == EAI_ERR_INVALID, "infer NULL rt");
    CHECK(eai_runtime_infer(&rt, NULL, &out) == EAI_ERR_INVALID, "infer NULL in");
    CHECK(eai_runtime_infer(&rt, &in, NULL) == EAI_ERR_INVALID, "infer NULL out");
    CHECK(eai_runtime_infer(&rt, &in, &out) == EAI_ERR_RUNTIME, "infer not loaded");

    rt.loaded = true;
    CHECK(eai_runtime_infer(&rt, &in, &out) == EAI_ERR_UNSUPPORTED, "infer NULL callback");
    CHECK(eai_runtime_unload(&rt) == EAI_OK, "unload NULL callback succeeds");
    CHECK(!rt.loaded, "unload cleared loaded");
    CHECK(eai_runtime_unload(NULL) == EAI_ERR_INVALID, "unload NULL rt");
    CHECK(eai_runtime_unload(&rt) == EAI_OK, "unload already unloaded");

    /* Full backend pass-through and error preservation */
    spy_reset(EAI_OK);
    CHECK(eai_runtime_init(&rt, &g_full_ops) == EAI_OK, "setup full init");
    g_spy.next_status = EAI_ERR_FORMAT;
    CHECK(eai_runtime_load(&rt, &m, "bad.bin") == EAI_ERR_FORMAT, "failed load status");
    CHECK(!rt.loaded, "failed load keeps loaded false");

    g_spy.next_status = EAI_OK;
    CHECK(eai_runtime_load(&rt, &m, "ok.bin") == EAI_OK, "successful load");
    CHECK(rt.loaded, "rt.loaded true after load");
    CHECK(strcmp(rt.manifest.name, "model-a") == 0, "manifest copied on load");
    CHECK(strcmp(g_spy.last_path, "ok.bin") == 0, "model path forwarded");

    memset(&out, 0, sizeof(out));
    CHECK(eai_runtime_infer(&rt, &in, &out) == EAI_OK, "infer pass-through");
    CHECK(strcmp(out.text, "echo:ping") == 0, "infer output text");
    CHECK(out.tokens_used == 7, "infer tokens_used");

    /* Failing unload keeps loaded and manifest intact for retry. */
    g_spy.next_status = EAI_ERR_IO;
    CHECK(eai_runtime_unload(&rt) == EAI_ERR_IO, "failed unload status");
    CHECK(rt.loaded, "failed unload keeps loaded true");
    CHECK(strcmp(rt.manifest.name, "model-a") == 0, "failed unload keeps manifest");

    g_spy.next_status = EAI_OK;
    CHECK(eai_runtime_unload(&rt) == EAI_OK, "retry unload succeeds");
    CHECK(!rt.loaded, "unload clears loaded");
    CHECK(rt.manifest.name[0] == '\0', "unload clears manifest");
    PASS();
}

static void test_adaptive_ops(void)
{
    TEST(adaptive_ops);
    eai_runtime_t rt;
    eai_model_manifest_t m;
    eai_training_input_t tin = { .input_text = "x", .target_text = "y", .learning_rate = 1e-3f, .lora_rank = 4 };
    eai_training_output_t tout;
    eai_training_state_t tstate;
    memset(&m, 0, sizeof(m));
    strncpy(m.name, "adapt-m", sizeof(m.name) - 1);

    /* Per runtime_contract.h, only load_adapter and train_step check rt->loaded;
     * unload_adapter, save_checkpoint, and get_training_state forward directly
     * to the backend callback (or return EAI_ERR_UNSUPPORTED when NULL). */
    CHECK(eai_runtime_init(&rt, &g_empty_ops) == EAI_OK, "setup empty init");
    CHECK(eai_runtime_load_adapter(NULL, "a") == EAI_ERR_INVALID, "load_adapter NULL rt");
    CHECK(eai_runtime_load_adapter(&rt, NULL) == EAI_ERR_INVALID, "load_adapter NULL path");
    CHECK(eai_runtime_load_adapter(&rt, "a") == EAI_ERR_RUNTIME, "load_adapter not loaded");
    CHECK(eai_runtime_unload_adapter(NULL) == EAI_ERR_INVALID, "unload_adapter NULL rt");
    CHECK(eai_runtime_unload_adapter(&rt) == EAI_ERR_UNSUPPORTED, "unload_adapter NULL callback");
    CHECK(eai_runtime_train_step(NULL, &tin, &tout) == EAI_ERR_INVALID, "train_step NULL rt");
    CHECK(eai_runtime_train_step(&rt, NULL, &tout) == EAI_ERR_INVALID, "train_step NULL in");
    CHECK(eai_runtime_train_step(&rt, &tin, NULL) == EAI_ERR_INVALID, "train_step NULL out");
    CHECK(eai_runtime_train_step(&rt, &tin, &tout) == EAI_ERR_RUNTIME, "train_step not loaded");
    CHECK(eai_runtime_save_checkpoint(NULL, "c") == EAI_ERR_INVALID, "save_checkpoint NULL rt");
    CHECK(eai_runtime_save_checkpoint(&rt, NULL) == EAI_ERR_INVALID, "save_checkpoint NULL path");
    CHECK(eai_runtime_save_checkpoint(&rt, "c") == EAI_ERR_UNSUPPORTED, "save_checkpoint NULL callback");
    CHECK(eai_runtime_get_training_state(NULL, &tstate) == EAI_ERR_INVALID, "get_training_state NULL rt");
    CHECK(eai_runtime_get_training_state(&rt, NULL) == EAI_ERR_INVALID, "get_training_state NULL state");
    CHECK(eai_runtime_get_training_state(&rt, &tstate) == EAI_ERR_UNSUPPORTED, "get_training_state NULL callback");

    rt.loaded = true;
    CHECK(eai_runtime_load_adapter(&rt, "a") == EAI_ERR_UNSUPPORTED, "load_adapter NULL callback");
    CHECK(eai_runtime_train_step(&rt, &tin, &tout) == EAI_ERR_UNSUPPORTED, "train_step NULL callback");

    /* Callback-present + rt.loaded == false: verify the documented forwarding
     * for unload_adapter, save_checkpoint, and get_training_state. */
    spy_reset(EAI_OK);
    CHECK(eai_runtime_init(&rt, &g_full_ops) == EAI_OK, "setup full init");
    CHECK(!rt.loaded, "rt not loaded after init");
    CHECK(eai_runtime_unload_adapter(&rt) == EAI_OK && g_spy.unload_adapter_calls == 1,
          "unload_adapter forwards while unloaded");
    CHECK(eai_runtime_save_checkpoint(&rt, "unloaded.ckpt") == EAI_OK &&
          g_spy.save_checkpoint_calls == 1,
          "save_checkpoint forwards while unloaded");
    CHECK(eai_runtime_get_training_state(&rt, &tstate) == EAI_OK &&
          g_spy.get_training_state_calls == 1,
          "get_training_state forwards while unloaded");

    /* Full backend pass-through with loaded model */
    spy_reset(EAI_OK);
    CHECK(eai_runtime_init(&rt, &g_full_ops) == EAI_OK, "setup full init for loaded");
    CHECK(eai_runtime_load(&rt, &m, "m.bin") == EAI_OK, "setup model load");

    memset(&tout, 0, sizeof(tout));
    memset(&tstate, 0, sizeof(tstate));
    CHECK(eai_runtime_load_adapter(&rt, "lora.bin") == EAI_OK, "load_adapter ok");
    CHECK(strcmp(g_spy.last_path, "lora.bin") == 0, "adapter path forwarded");
    CHECK(eai_runtime_train_step(&rt, &tin, &tout) == EAI_OK, "train_step ok");
    CHECK(tout.step_number == 5 && tout.tokens_processed == 64, "train_step output");
    CHECK(eai_runtime_save_checkpoint(&rt, "ckpt.bin") == EAI_OK, "save_checkpoint ok");
    CHECK(strcmp(g_spy.last_path, "ckpt.bin") == 0, "checkpoint path forwarded");
    CHECK(eai_runtime_get_training_state(&rt, &tstate) == EAI_OK, "get_training_state ok");
    CHECK(tstate.total_steps == 12 && tstate.adapter_loaded, "training state output");
    CHECK(eai_runtime_unload_adapter(&rt) == EAI_OK, "unload_adapter ok");

    /* Error status pass-through */
    g_spy.next_status = EAI_ERR_ADAPTER;
    CHECK(eai_runtime_load_adapter(&rt, "bad.bin") == EAI_ERR_ADAPTER, "load_adapter err");
    CHECK(eai_runtime_unload_adapter(&rt) == EAI_ERR_ADAPTER, "unload_adapter err");
    CHECK(eai_runtime_train_step(&rt, &tin, &tout) == EAI_ERR_ADAPTER, "train_step err");
    CHECK(eai_runtime_save_checkpoint(&rt, "bad.ckpt") == EAI_ERR_ADAPTER, "save_checkpoint err");
    CHECK(eai_runtime_get_training_state(&rt, &tstate) == EAI_ERR_ADAPTER, "get_training_state err");

    PASS();
}

int main(void)
{
    printf("=== EAI Runtime Contract Tests ===\n");
    test_init_and_shutdown();
    test_load_infer_unload();
    test_adaptive_ops();
    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
