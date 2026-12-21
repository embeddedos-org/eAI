// SPDX-License-Identifier: MIT
// Tests for tensor library and accelerator backend

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "eai/accel.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static void test_tensor_create(void)
{
    TEST(tensor_create);
    int64_t shape[] = {2, 3};
    eai_tensor_t t;
    eai_status_t st = eai_tensor_create(&t, EAI_DTYPE_F32, shape, 2);
    if (st != EAI_OK) { FAIL("create failed"); return; }
    if (t.ndim != 2) { FAIL("wrong ndim"); eai_tensor_destroy(&t); return; }
    if (t.shape[0] != 2 || t.shape[1] != 3) { FAIL("wrong shape"); eai_tensor_destroy(&t); return; }
    if (eai_tensor_numel(&t) != 6) { FAIL("wrong numel"); eai_tensor_destroy(&t); return; }
    if (!t.data) { FAIL("data is NULL"); eai_tensor_destroy(&t); return; }
    eai_tensor_destroy(&t);
    PASS();
}

static void test_tensor_view(void)
{
    TEST(tensor_view);
    int64_t shape[] = {4, 4};
    eai_tensor_t src, view;
    eai_tensor_create(&src, EAI_DTYPE_F32, shape, 2);

    int64_t offset[] = {1, 1};
    int64_t view_shape[] = {2, 2};
    eai_status_t st = eai_tensor_create_view(&view, &src, offset, view_shape, 2);
    if (st != EAI_OK) { FAIL("view failed"); eai_tensor_destroy(&src); return; }
    if (view.owns_data) { FAIL("view should not own data"); eai_tensor_destroy(&src); return; }

    eai_tensor_destroy(&view);
    eai_tensor_destroy(&src);
    PASS();
}

static void test_dtype_size(void)
{
    TEST(dtype_size);
    if (eai_dtype_size(EAI_DTYPE_F32) != 4) { FAIL("F32 != 4"); return; }
    if (eai_dtype_size(EAI_DTYPE_F16) != 2) { FAIL("F16 != 2"); return; }
    if (eai_dtype_size(EAI_DTYPE_INT8) != 1) { FAIL("INT8 != 1"); return; }
    if (eai_dtype_size(EAI_DTYPE_INT32) != 4) { FAIL("INT32 != 4"); return; }
    PASS();
}

static void test_backend_register(void)
{
    TEST(backend_register);
    extern const eai_accel_backend_ops_t eai_accel_cpu_ops;
    eai_accel_reset(); /* Clean slate for this test */
    eai_status_t st = eai_accel_register(&eai_accel_cpu_ops);
    if (st != EAI_OK) { FAIL("register failed"); return; }

    const eai_accel_backend_ops_t *found = eai_accel_find("cpu");
    if (!found) { FAIL("find returned NULL"); return; }
    if (strcmp(found->name, "cpu") != 0) { FAIL("wrong name"); return; }
    PASS();
}

static void test_cpu_matmul(void)
{
    TEST(cpu_matmul);

    /* 2x2 matmul: [1,2;3,4] * [5,6;7,8] = [19,22;43,50] */
    int64_t shape[] = {2, 2};
    eai_tensor_t a, b, c;
    eai_tensor_create(&a, EAI_DTYPE_F32, shape, 2);
    eai_tensor_create(&b, EAI_DTYPE_F32, shape, 2);
    eai_tensor_create(&c, EAI_DTYPE_F32, shape, 2);

    float *fa = (float *)a.data;
    fa[0] = 1; fa[1] = 2; fa[2] = 3; fa[3] = 4;
    float *fb = (float *)b.data;
    fb[0] = 5; fb[1] = 6; fb[2] = 7; fb[3] = 8;

    int in_idx[] = {0, 1};
    int out_idx[] = {2};
    eai_op_t op = {
        .type = EAI_OP_MATMUL, .input_count = 2, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };

    eai_tensor_t tensors[] = {a, b, c};
    eai_compute_graph_t graph = {
        .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 3,
    };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_OK) { FAIL("dispatch failed"); goto cleanup; }

    float *fc = (float *)tensors[2].data;
    if (fabsf(fc[0] - 19.0f) > 0.01f) { FAIL("c[0,0] != 19"); goto cleanup; }
    if (fabsf(fc[1] - 22.0f) > 0.01f) { FAIL("c[0,1] != 22"); goto cleanup; }
    if (fabsf(fc[2] - 43.0f) > 0.01f) { FAIL("c[1,0] != 43"); goto cleanup; }
    if (fabsf(fc[3] - 50.0f) > 0.01f) { FAIL("c[1,1] != 50"); goto cleanup; }
    PASS();

cleanup:
    eai_tensor_destroy(&a);
    eai_tensor_destroy(&b);
    eai_tensor_destroy(&c);
}

static void test_cpu_softmax(void)
{
    TEST(cpu_softmax);

    int64_t shape[] = {4};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, shape, 1);

    float *fi = (float *)in.data;
    fi[0] = 1.0f; fi[1] = 2.0f; fi[2] = 3.0f; fi[3] = 4.0f;

    int in_idx[] = {0};
    int out_idx[] = {1};
    eai_op_t op = {
        .type = EAI_OP_SOFTMAX, .input_count = 1, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };

    eai_tensor_t tensors[] = {in, out};
    eai_compute_graph_t graph = {
        .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 2,
    };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_OK) { FAIL("dispatch failed"); goto cleanup; }

    float *fo = (float *)tensors[1].data;
    /* Sum should be ~1.0 */
    float sum = fo[0] + fo[1] + fo[2] + fo[3];
    if (fabsf(sum - 1.0f) > 0.01f) { FAIL("softmax sum != 1.0"); goto cleanup; }
    /* Values should be monotonically increasing */
    if (fo[3] <= fo[0]) { FAIL("softmax not monotonic"); goto cleanup; }
    PASS();

cleanup:
    eai_tensor_destroy(&in);
    eai_tensor_destroy(&out);
}

/* ---- Registry and dispatch through test-owned backends ----
 * The probe backends below are drivers this test owns; they record calls so
 * the tests can check what eai_accel_dispatch did with them. */

typedef struct {
    int          init_calls, can_handle_calls, execute_calls, shutdown_calls;
    eai_status_t init_ret, execute_ret;
    bool         claim_ops;
    const eai_compute_graph_t *executed_graph;
    bool         backend_had_ops; /* backend->ops was set when init ran */
} probe_rec_t;

static probe_rec_t rec_cpu, rec_acc;

static eai_status_t probe_cpu_init(eai_accel_backend_t *b, const eai_kv_t *c, int n)
{
    (void)c; (void)n;
    rec_cpu.init_calls++;
    rec_cpu.backend_had_ops = (b->ops != NULL);
    return rec_cpu.init_ret;
}
static bool probe_cpu_can(eai_accel_backend_t *b, const eai_op_t *op)
{
    (void)b; (void)op;
    rec_cpu.can_handle_calls++;
    return true;
}
static eai_status_t probe_cpu_exec(eai_accel_backend_t *b, const eai_compute_graph_t *g)
{
    (void)b;
    rec_cpu.execute_calls++;
    rec_cpu.executed_graph = g;
    return rec_cpu.execute_ret;
}
static void probe_cpu_shutdown(eai_accel_backend_t *b) { (void)b; rec_cpu.shutdown_calls++; }

static eai_status_t probe_acc_init(eai_accel_backend_t *b, const eai_kv_t *c, int n)
{
    (void)b; (void)c; (void)n;
    rec_acc.init_calls++;
    return EAI_OK;
}
static bool probe_acc_can(eai_accel_backend_t *b, const eai_op_t *op)
{
    (void)b; (void)op;
    rec_acc.can_handle_calls++;
    return rec_acc.claim_ops;
}
static eai_status_t probe_acc_exec(eai_accel_backend_t *b, const eai_compute_graph_t *g)
{
    (void)b; (void)g;
    rec_acc.execute_calls++;
    return EAI_OK;
}
static void probe_acc_shutdown(eai_accel_backend_t *b) { (void)b; rec_acc.shutdown_calls++; }

static const eai_accel_backend_ops_t probe_cpu_ops = {
    .name = "probe-cpu", .type = EAI_BACKEND_CPU,
    .init = probe_cpu_init, .can_handle = probe_cpu_can,
    .execute = probe_cpu_exec, .shutdown = probe_cpu_shutdown,
};
static const eai_accel_backend_ops_t probe_acc_ops = {
    .name = "probe-vulkan", .type = EAI_BACKEND_VULKAN,
    .init = probe_acc_init, .can_handle = probe_acc_can,
    .execute = probe_acc_exec, .shutdown = probe_acc_shutdown,
};

static void probes_reset(void)
{
    memset(&rec_cpu, 0, sizeof(rec_cpu));
    memset(&rec_acc, 0, sizeof(rec_acc));
    rec_cpu.init_ret = EAI_OK;
    rec_cpu.execute_ret = EAI_OK;
}

static void test_registry_rejects_null_and_duplicates(void)
{
    TEST(registry_rejects_null_and_duplicates);
    eai_accel_reset();
    eai_accel_backend_ops_t unnamed = probe_cpu_ops;
    unnamed.name = NULL;
    if (eai_accel_register(NULL) != EAI_ERR_INVALID) { FAIL("NULL ops accepted"); return; }
    if (eai_accel_register(&unnamed) != EAI_ERR_INVALID) { FAIL("NULL name accepted"); return; }
    if (eai_accel_register(&probe_cpu_ops) != EAI_OK) { FAIL("register"); return; }

    /* Duplicate by name, even through a different ops table. */
    eai_accel_backend_ops_t same_name = probe_acc_ops;
    same_name.name = "probe-cpu";
    if (eai_accel_register(&same_name) != EAI_ERR_INVALID) { FAIL("duplicate name accepted"); return; }

    const eai_accel_backend_ops_t *list[4];
    if (eai_accel_list(list, 4) != 1 || list[0] != &probe_cpu_ops) {
        FAIL("rejected registrations changed the registry"); return;
    }
    eai_accel_reset();
    PASS();
}

static void test_registry_capacity(void)
{
    TEST(registry_capacity);
    eai_accel_reset();
    static eai_accel_backend_ops_t many[EAI_MAX_ACCEL_BACKENDS + 1];
    static char names[EAI_MAX_ACCEL_BACKENDS + 1][16];
    for (int i = 0; i <= EAI_MAX_ACCEL_BACKENDS; i++) {
        many[i] = probe_acc_ops;
        snprintf(names[i], sizeof(names[i]), "be%d", i);
        many[i].name = names[i];
    }
    for (int i = 0; i < EAI_MAX_ACCEL_BACKENDS; i++) {
        if (eai_accel_register(&many[i]) != EAI_OK) { FAIL("register within capacity"); return; }
    }
    if (eai_accel_register(&many[EAI_MAX_ACCEL_BACKENDS]) != EAI_ERR_NOMEM) {
        FAIL("register past capacity not EAI_ERR_NOMEM"); return;
    }
    if (eai_accel_find("be8") != NULL) { FAIL("overflow backend findable"); return; }
    if (eai_accel_find("be7") != &many[7]) { FAIL("last slot not findable"); return; }

    /* reset empties the registry and frees every slot. */
    eai_accel_reset();
    if (eai_accel_find("be0") != NULL) { FAIL("find after reset"); return; }
    const eai_accel_backend_ops_t *list[1];
    if (eai_accel_list(list, 1) != 0) { FAIL("list after reset"); return; }
    if (eai_accel_register(&many[EAI_MAX_ACCEL_BACKENDS]) != EAI_OK) { FAIL("register after reset"); return; }
    eai_accel_reset();
    PASS();
}

static void test_registry_find_and_list(void)
{
    TEST(registry_find_and_list);
    eai_accel_reset();
    eai_accel_register(&probe_acc_ops);
    eai_accel_register(&probe_cpu_ops);

    if (eai_accel_find(NULL) != NULL) { FAIL("find NULL"); return; }
    if (eai_accel_find("probe") != NULL) { FAIL("prefix matched"); return; }
    if (eai_accel_find("probe-vulkan") != &probe_acc_ops) { FAIL("find by name"); return; }
    if (eai_accel_find_by_type(EAI_BACKEND_CPU) != &probe_cpu_ops) { FAIL("find CPU by type"); return; }
    if (eai_accel_find_by_type(EAI_BACKEND_VULKAN) != &probe_acc_ops) { FAIL("find Vulkan by type"); return; }
    if (eai_accel_find_by_type(EAI_BACKEND_CUDA) != NULL) { FAIL("unregistered type found"); return; }

    const eai_accel_backend_ops_t *list[4] = {NULL, NULL, NULL, NULL};
    if (eai_accel_list(list, 4) != 2) { FAIL("list count"); return; }
    if (list[0] != &probe_acc_ops || list[1] != &probe_cpu_ops || list[2] != NULL) {
        FAIL("list order or bounds"); return;
    }
    /* max smaller than the registry: only max entries are written. */
    list[0] = list[1] = NULL;
    if (eai_accel_list(list, 1) != 1 || list[0] != &probe_acc_ops || list[1] != NULL) {
        FAIL("list truncation"); return;
    }
    eai_accel_reset();
    PASS();
}

static void test_dispatch_invalid_graph(void)
{
    TEST(dispatch_invalid_graph);
    probes_reset();
    eai_accel_reset();
    eai_accel_register(&probe_cpu_ops);
    eai_op_t op = { .type = EAI_OP_RELU };
    eai_compute_graph_t no_ops = { .ops = NULL, .op_count = 1 };
    eai_compute_graph_t zero_ops = { .ops = &op, .op_count = 0 };
    eai_compute_graph_t neg_ops = { .ops = &op, .op_count = -1 };
    if (eai_accel_dispatch(NULL) != EAI_ERR_INVALID ||
        eai_accel_dispatch(&no_ops) != EAI_ERR_INVALID ||
        eai_accel_dispatch(&zero_ops) != EAI_ERR_INVALID ||
        eai_accel_dispatch(&neg_ops) != EAI_ERR_INVALID) {
        FAIL("invalid graph not rejected"); return;
    }
    if (rec_cpu.init_calls != 0 || rec_cpu.execute_calls != 0) {
        FAIL("backend used for an invalid graph"); return;
    }
    eai_accel_reset();
    PASS();
}

static void test_dispatch_without_cpu_backend(void)
{
    TEST(dispatch_without_cpu_backend);
    probes_reset();
    eai_accel_reset();
    eai_accel_register(&probe_acc_ops);
    eai_op_t op = { .type = EAI_OP_RELU };
    eai_compute_graph_t g = { .ops = &op, .op_count = 1 };
    if (eai_accel_dispatch(&g) != EAI_ERR_DELEGATE) { FAIL("expected EAI_ERR_DELEGATE"); return; }
    if (rec_acc.execute_calls != 0) { FAIL("accelerator executed without CPU fallback"); return; }
    eai_accel_reset();
    PASS();
}

static void test_dispatch_runs_cpu_backend(void)
{
    TEST(dispatch_runs_cpu_backend);
    probes_reset();
    eai_accel_reset();
    eai_accel_register(&probe_cpu_ops);
    eai_op_t ops[3] = { { .type = EAI_OP_RELU }, { .type = EAI_OP_ADD }, { .type = EAI_OP_MUL } };
    eai_compute_graph_t g = { .ops = ops, .op_count = 3 };
    if (eai_accel_dispatch(&g) != EAI_OK) { FAIL("dispatch"); return; }
    if (rec_cpu.init_calls != 1 || !rec_cpu.backend_had_ops) { FAIL("CPU backend not initialised"); return; }
    if (rec_cpu.execute_calls != 1 || rec_cpu.executed_graph != &g) { FAIL("graph not executed once"); return; }
    if (rec_cpu.shutdown_calls != 1) { FAIL("CPU backend not shut down"); return; }
    eai_accel_reset();
    PASS();
}

static void test_dispatch_propagates_backend_errors(void)
{
    TEST(dispatch_propagates_backend_errors);
    eai_op_t op = { .type = EAI_OP_RELU };
    eai_compute_graph_t g = { .ops = &op, .op_count = 1 };

    probes_reset();
    eai_accel_reset();
    eai_accel_register(&probe_cpu_ops);
    rec_cpu.init_ret = EAI_ERR_NOMEM;
    if (eai_accel_dispatch(&g) != EAI_ERR_NOMEM) { FAIL("init error not returned"); return; }
    if (rec_cpu.execute_calls != 0) { FAIL("executed after failed init"); return; }

    probes_reset();
    rec_cpu.execute_ret = EAI_ERR_RUNTIME;
    if (eai_accel_dispatch(&g) != EAI_ERR_RUNTIME) { FAIL("execute error not returned"); return; }
    if (rec_cpu.shutdown_calls != 1) { FAIL("not shut down after failed execute"); return; }
    eai_accel_reset();
    PASS();
}

static void test_dispatch_consults_accelerators(void)
{
    TEST(dispatch_consults_accelerators);
    probes_reset();
    eai_accel_reset();
    eai_accel_register(&probe_cpu_ops);
    eai_accel_register(&probe_acc_ops);
    eai_op_t ops[2] = { { .type = EAI_OP_MATMUL }, { .type = EAI_OP_RELU } };
    eai_compute_graph_t g = { .ops = ops, .op_count = 2 };

    /* Accelerator declines every op: asked once per op, CPU runs the graph. */
    if (eai_accel_dispatch(&g) != EAI_OK) { FAIL("dispatch (declined)"); return; }
    if (rec_acc.can_handle_calls != 2) { FAIL("accelerator not asked once per op"); return; }
    if (rec_cpu.can_handle_calls != 0) { FAIL("CPU backend asked as an accelerator"); return; }
    if (rec_cpu.execute_calls != 1) { FAIL("CPU fallback did not run"); return; }

    /* Accelerator claiming ops must not make dispatch fail. */
    probes_reset();
    rec_acc.claim_ops = true;
    if (eai_accel_dispatch(&g) != EAI_OK) { FAIL("dispatch (claimed)"); return; }
    if (rec_acc.can_handle_calls != 2) { FAIL("accelerator not asked once per op"); return; }
    eai_accel_reset();
    PASS();
}

static void test_compute_graph_destroy(void)
{
    TEST(compute_graph_destroy);
    eai_compute_graph_destroy(NULL); /* must not crash */

    eai_compute_graph_t g;
    memset(&g, 0, sizeof(g));
    g.tensor_count = 2;
    g.tensors = calloc(2, sizeof(eai_tensor_t));
    g.op_count = 1;
    g.ops = calloc(1, sizeof(eai_op_t));
    if (!g.tensors || !g.ops) { FAIL("alloc"); free(g.tensors); free(g.ops); return; }
    int64_t shape[] = {4};
    eai_tensor_create(&g.tensors[0], EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&g.tensors[1], EAI_DTYPE_F32, shape, 1);
    g.ops[0].input_indices = malloc(sizeof(int));
    g.ops[0].output_indices = malloc(sizeof(int));

    /* Frees everything it owns (leaks show up under ASan/valgrind) and
     * leaves the graph zeroed so a second destroy is harmless. */
    eai_compute_graph_destroy(&g);
    if (g.tensors || g.ops || g.op_count || g.tensor_count) { FAIL("graph not cleared"); return; }
    eai_compute_graph_destroy(&g);
    PASS();
}

int main(void)
{
    printf("=== EAI Accelerator Tests ===\n\n");

    test_tensor_create();
    test_tensor_view();
    test_dtype_size();
    test_backend_register();
    test_cpu_matmul();
    test_cpu_softmax();
    test_registry_rejects_null_and_duplicates();
    test_registry_capacity();
    test_registry_find_and_list();
    test_dispatch_invalid_graph();
    test_dispatch_without_cpu_backend();
    test_dispatch_runs_cpu_backend();
    test_dispatch_propagates_backend_errors();
    test_dispatch_consults_accelerators();
    test_compute_graph_destroy();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
