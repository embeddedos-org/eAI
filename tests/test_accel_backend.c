// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Comprehensive tests for accelerator backend registry, dispatch, and CPU kernels

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "eai/accel.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

extern const eai_accel_backend_ops_t eai_accel_cpu_ops;

/* Ensure CPU backend is registered exactly once */
static int backend_registered = 0;
static void ensure_cpu_registered(void)
{
    if (!backend_registered) {
        eai_accel_reset(); /* Clean slate */
        eai_accel_register(&eai_accel_cpu_ops);
        backend_registered = 1;
    }
}

/* ---- Registry tests ---- */

static void test_register_null_ops(void)
{
    TEST(register_null_ops);
    eai_status_t st = eai_accel_register(NULL);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for NULL ops"); return; }
    PASS();
}

static void test_register_null_name(void)
{
    TEST(register_null_name);
    eai_accel_backend_ops_t bad_ops;
    memset(&bad_ops, 0, sizeof(bad_ops));
    bad_ops.name = NULL;
    eai_status_t st = eai_accel_register(&bad_ops);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for NULL name"); return; }
    PASS();
}

static void test_register_duplicate(void)
{
    TEST(register_duplicate);
    ensure_cpu_registered();
    /* Registering "cpu" again should fail */
    eai_status_t st = eai_accel_register(&eai_accel_cpu_ops);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for duplicate"); return; }
    PASS();
}

static void test_find_null_name(void)
{
    TEST(find_null_name);
    const eai_accel_backend_ops_t *found = eai_accel_find(NULL);
    if (found != NULL) { FAIL("expected NULL for NULL name"); return; }
    PASS();
}

static void test_find_nonexistent(void)
{
    TEST(find_nonexistent);
    const eai_accel_backend_ops_t *found = eai_accel_find("nonexistent_backend_xyz");
    if (found != NULL) { FAIL("expected NULL for nonexistent backend"); return; }
    PASS();
}

static void test_find_by_type_cpu(void)
{
    TEST(find_by_type_cpu);
    ensure_cpu_registered();
    const eai_accel_backend_ops_t *found = eai_accel_find_by_type(EAI_BACKEND_CPU);
    if (!found) { FAIL("expected to find CPU backend"); return; }
    if (found->type != EAI_BACKEND_CPU) { FAIL("type mismatch"); return; }
    if (strcmp(found->name, "cpu") != 0) { FAIL("name mismatch"); return; }
    PASS();
}

static void test_find_by_type_nonexistent(void)
{
    TEST(find_by_type_nonexistent);
    const eai_accel_backend_ops_t *found = eai_accel_find_by_type(EAI_BACKEND_CUDA);
    if (found != NULL) { FAIL("expected NULL for unregistered type"); return; }
    PASS();
}

static void test_accel_list(void)
{
    TEST(accel_list);
    ensure_cpu_registered();
    const eai_accel_backend_ops_t *out[EAI_MAX_ACCEL_BACKENDS];
    int count = eai_accel_list(out, EAI_MAX_ACCEL_BACKENDS);
    if (count < 1) { FAIL("list returned 0 backends"); return; }

    /* Verify cpu is in the list */
    int found_cpu = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(out[i]->name, "cpu") == 0) { found_cpu = 1; break; }
    }
    if (!found_cpu) { FAIL("cpu not found in list"); return; }
    PASS();
}

static void test_accel_list_limited(void)
{
    TEST(accel_list_limited);
    ensure_cpu_registered();
    const eai_accel_backend_ops_t *out[1];
    int count = eai_accel_list(out, 1);
    if (count != 1) { FAIL("expected exactly 1"); return; }
    PASS();
}

/* ---- CPU backend info ---- */

static void test_cpu_backend_info(void)
{
    TEST(cpu_backend_info);
    ensure_cpu_registered();
    eai_accel_backend_t backend;
    memset(&backend, 0, sizeof(backend));
    backend.ops = &eai_accel_cpu_ops;

    eai_accel_backend_info_t info;
    memset(&info, 0, sizeof(info));
    eai_status_t st = eai_accel_cpu_ops.get_info(&backend, &info);
    if (st != EAI_OK) { FAIL("get_info failed"); return; }
    if (strlen(info.name) == 0) { FAIL("info name is empty"); return; }
    if (info.type != EAI_BACKEND_CPU) { FAIL("info type not CPU"); return; }
    printf("(%s) ", info.name);
    PASS();
}

static void test_cpu_backend_info_null(void)
{
    TEST(cpu_backend_info_null);
    eai_accel_backend_t backend;
    memset(&backend, 0, sizeof(backend));
    eai_status_t st = eai_accel_cpu_ops.get_info(&backend, NULL);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for NULL info"); return; }
    PASS();
}

static void test_cpu_can_handle_null_op(void)
{
    TEST(cpu_can_handle_null_op);
    eai_accel_backend_t backend;
    memset(&backend, 0, sizeof(backend));
    bool can = eai_accel_cpu_ops.can_handle(&backend, NULL);
    if (can) { FAIL("should not handle NULL op"); return; }
    PASS();
}

static void test_cpu_can_handle_valid_op(void)
{
    TEST(cpu_can_handle_valid_op);
    eai_accel_backend_t backend;
    memset(&backend, 0, sizeof(backend));
    eai_op_t op = { .type = EAI_OP_RELU };
    bool can = eai_accel_cpu_ops.can_handle(&backend, &op);
    if (!can) { FAIL("CPU should handle all valid ops"); return; }
    PASS();
}

/* ---- Dispatch edge cases ---- */

static void test_dispatch_null_graph(void)
{
    TEST(dispatch_null_graph);
    ensure_cpu_registered();
    eai_status_t st = eai_accel_dispatch(NULL);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for NULL graph"); return; }
    PASS();
}

static void test_dispatch_null_ops_in_graph(void)
{
    TEST(dispatch_null_ops_in_graph);
    ensure_cpu_registered();
    eai_compute_graph_t graph;
    memset(&graph, 0, sizeof(graph));
    graph.ops = NULL;
    graph.op_count = 1;
    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for NULL ops"); return; }
    PASS();
}

static void test_dispatch_zero_op_count(void)
{
    TEST(dispatch_zero_op_count);
    ensure_cpu_registered();
    eai_op_t op = { .type = EAI_OP_RELU };
    eai_compute_graph_t graph = { .ops = &op, .op_count = 0 };
    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for op_count=0"); return; }
    PASS();
}

/* ---- CPU kernel: ReLU ---- */

static void test_cpu_relu(void)
{
    TEST(cpu_relu);
    ensure_cpu_registered();

    int64_t shape[] = {6};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, shape, 1);

    float *fi = (float *)in.data;
    fi[0] = -3.0f; fi[1] = -0.5f; fi[2] = 0.0f;
    fi[3] = 0.5f;  fi[4] = 3.0f;  fi[5] = -100.0f;

    int in_idx[] = {0};
    int out_idx[] = {1};
    eai_op_t op = {
        .type = EAI_OP_RELU, .input_count = 1, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_tensor_t tensors[] = {in, out};
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 2 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_OK) { FAIL("dispatch failed"); goto cleanup; }

    float *fo = (float *)tensors[1].data;
    if (fo[0] != 0.0f)  { FAIL("relu(-3) should be 0"); goto cleanup; }
    if (fo[1] != 0.0f)  { FAIL("relu(-0.5) should be 0"); goto cleanup; }
    if (fo[2] != 0.0f)  { FAIL("relu(0) should be 0"); goto cleanup; }
    if (fabsf(fo[3] - 0.5f) > 1e-6f) { FAIL("relu(0.5) should be 0.5"); goto cleanup; }
    if (fabsf(fo[4] - 3.0f) > 1e-6f) { FAIL("relu(3) should be 3"); goto cleanup; }
    if (fo[5] != 0.0f)  { FAIL("relu(-100) should be 0"); goto cleanup; }
    PASS();

cleanup:
    eai_tensor_destroy(&in);
    eai_tensor_destroy(&out);
}

/* ---- CPU kernel: Add ---- */

static void test_cpu_add(void)
{
    TEST(cpu_add);
    ensure_cpu_registered();

    int64_t shape[] = {4};
    eai_tensor_t a, b, c;
    eai_tensor_create(&a, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&b, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&c, EAI_DTYPE_F32, shape, 1);

    float *fa = (float *)a.data;
    float *fb = (float *)b.data;
    fa[0] = 1.0f; fa[1] = -2.0f; fa[2] = 0.0f; fa[3] = 100.5f;
    fb[0] = 3.0f; fb[1] = 2.0f;  fb[2] = 0.0f; fb[3] = -0.5f;

    int in_idx[] = {0, 1};
    int out_idx[] = {2};
    eai_op_t op = {
        .type = EAI_OP_ADD, .input_count = 2, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_tensor_t tensors[] = {a, b, c};
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 3 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_OK) { FAIL("dispatch failed"); goto cleanup; }

    float *fc = (float *)tensors[2].data;
    if (fabsf(fc[0] - 4.0f) > 1e-6f) { FAIL("1+3 != 4"); goto cleanup; }
    if (fabsf(fc[1] - 0.0f) > 1e-6f) { FAIL("-2+2 != 0"); goto cleanup; }
    if (fabsf(fc[2] - 0.0f) > 1e-6f) { FAIL("0+0 != 0"); goto cleanup; }
    if (fabsf(fc[3] - 100.0f) > 1e-6f) { FAIL("100.5+(-0.5) != 100"); goto cleanup; }
    PASS();

cleanup:
    eai_tensor_destroy(&a);
    eai_tensor_destroy(&b);
    eai_tensor_destroy(&c);
}

/* ---- CPU kernel: Mul ---- */

static void test_cpu_mul(void)
{
    TEST(cpu_mul);
    ensure_cpu_registered();

    int64_t shape[] = {4};
    eai_tensor_t a, b, c;
    eai_tensor_create(&a, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&b, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&c, EAI_DTYPE_F32, shape, 1);

    float *fa = (float *)a.data;
    float *fb = (float *)b.data;
    fa[0] = 2.0f; fa[1] = -3.0f; fa[2] = 0.0f; fa[3] = 0.5f;
    fb[0] = 3.0f; fb[1] = -2.0f; fb[2] = 99.0f; fb[3] = 4.0f;

    int in_idx[] = {0, 1};
    int out_idx[] = {2};
    eai_op_t op = {
        .type = EAI_OP_MUL, .input_count = 2, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_tensor_t tensors[] = {a, b, c};
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 3 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_OK) { FAIL("dispatch failed"); goto cleanup; }

    float *fc = (float *)tensors[2].data;
    if (fabsf(fc[0] - 6.0f) > 1e-6f) { FAIL("2*3 != 6"); goto cleanup; }
    if (fabsf(fc[1] - 6.0f) > 1e-6f) { FAIL("-3*-2 != 6"); goto cleanup; }
    if (fabsf(fc[2] - 0.0f) > 1e-6f) { FAIL("0*99 != 0"); goto cleanup; }
    if (fabsf(fc[3] - 2.0f) > 1e-6f) { FAIL("0.5*4 != 2"); goto cleanup; }
    PASS();

cleanup:
    eai_tensor_destroy(&a);
    eai_tensor_destroy(&b);
    eai_tensor_destroy(&c);
}

/* ---- CPU kernel: LayerNorm ---- */

static void test_cpu_layernorm(void)
{
    TEST(cpu_layernorm);
    ensure_cpu_registered();

    int64_t shape[] = {4};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, shape, 1);

    /* Set all values equal — normalized should be ~0 */
    float *fi = (float *)in.data;
    fi[0] = 5.0f; fi[1] = 5.0f; fi[2] = 5.0f; fi[3] = 5.0f;

    int in_idx[] = {0};
    int out_idx[] = {1};
    eai_op_t op = {
        .type = EAI_OP_LAYERNORM, .input_count = 1, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_tensor_t tensors[] = {in, out};
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 2 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_OK) { FAIL("dispatch failed"); goto cleanup; }

    float *fo = (float *)tensors[1].data;
    /* Constant input → normalized values should be near 0 */
    for (int i = 0; i < 4; i++) {
        if (fabsf(fo[i]) > 0.1f) { FAIL("layernorm of constant != ~0"); goto cleanup; }
    }
    PASS();

cleanup:
    eai_tensor_destroy(&in);
    eai_tensor_destroy(&out);
}

/* ---- CPU kernel: LayerNorm, non-constant input ---- */

/*
 * test_cpu_layernorm above feeds a constant input, where the variance is zero
 * and every candidate denominator drives the output to ~0, so it cannot tell
 * sqrt(var + eps) apart from the (std + eps) form that issue #106 found in the
 * Python reference. This test uses a near-constant input, where the two differ
 * by more than an order of magnitude, and checks the kernel against a
 * double-precision sqrt(var + eps) reference.
 */
static void test_cpu_layernorm_nonconstant(void)
{
    TEST(cpu_layernorm_nonconstant);
    ensure_cpu_registered();

    int64_t shape[] = {4};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, shape, 1);

    /* Near-constant: var ~ 5e-9, which is far below eps = 1e-5. */
    const float input[4] = {1.0f, 1.0f, 1.0001f, 0.9999f};
    float *fi = (float *)in.data;
    for (int i = 0; i < 4; i++) fi[i] = input[i];

    int in_idx[] = {0};
    int out_idx[] = {1};
    eai_op_t op = {
        .type = EAI_OP_LAYERNORM, .input_count = 1, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_tensor_t tensors[] = {in, out};
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 2 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_OK) { FAIL("dispatch failed"); goto cleanup; }

    /* Reference, in double: the dispatcher passes eps = 1e-5, gamma/beta NULL. */
    const double eps = 1e-5;
    double mean = 0.0;
    for (int i = 0; i < 4; i++) mean += (double)input[i];
    mean /= 4.0;
    double var = 0.0;
    for (int i = 0; i < 4; i++) { double dv = (double)input[i] - mean; var += dv * dv; }
    var /= 4.0;
    const double inv_std = 1.0 / sqrt(var + eps);

    float *fo = (float *)tensors[1].data;
    double sum_sq = 0.0;
    for (int i = 0; i < 4; i++) {
        double want = ((double)input[i] - mean) * inv_std;
        if (fabs((double)fo[i] - want) > 1e-3) { FAIL("output does not match sqrt(var + eps)"); goto cleanup; }
        sum_sq += (double)fo[i] * (double)fo[i];
    }

    /*
     * Scale check. With sqrt(var + eps) this is ~5e-4; with the (std + eps)
     * denominator it is ~0.77, the same number issue #106 reports.
     */
    if (sum_sq / 4.0 >= 0.01) { FAIL("normalized scale matches (std + eps), not sqrt(var + eps)"); goto cleanup; }

    PASS();

cleanup:
    eai_tensor_destroy(&in);
    eai_tensor_destroy(&out);
}

/* ---- CPU kernel: Softmax numerical stability ---- */

static void test_cpu_softmax_large_values(void)
{
    TEST(cpu_softmax_large_values);
    ensure_cpu_registered();

    int64_t shape[] = {3};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, shape, 1);

    /* Large values should not overflow due to max-subtraction trick */
    float *fi = (float *)in.data;
    fi[0] = 1000.0f; fi[1] = 1001.0f; fi[2] = 1002.0f;

    int in_idx[] = {0};
    int out_idx[] = {1};
    eai_op_t op = {
        .type = EAI_OP_SOFTMAX, .input_count = 1, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_tensor_t tensors[] = {in, out};
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 2 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_OK) { FAIL("dispatch failed"); goto cleanup; }

    float *fo = (float *)tensors[1].data;
    float sum = fo[0] + fo[1] + fo[2];
    if (fabsf(sum - 1.0f) > 0.01f) { FAIL("softmax sum != 1.0 for large values"); goto cleanup; }
    /* Check no NaN/Inf */
    for (int i = 0; i < 3; i++) {
        if (fo[i] != fo[i]) { FAIL("NaN in output"); goto cleanup; }  /* NaN check */
        if (fo[i] < 0.0f || fo[i] > 1.0f) { FAIL("output out of [0,1]"); goto cleanup; }
    }
    /* Largest input should have largest probability */
    if (fo[2] <= fo[0]) { FAIL("softmax ordering wrong"); goto cleanup; }
    PASS();

cleanup:
    eai_tensor_destroy(&in);
    eai_tensor_destroy(&out);
}

/* ---- CPU kernel: Identity matmul ---- */

static void test_cpu_matmul_identity(void)
{
    TEST(cpu_matmul_identity);
    ensure_cpu_registered();

    int64_t shape[] = {3, 3};
    eai_tensor_t a, eye, c;
    eai_tensor_create(&a, EAI_DTYPE_F32, shape, 2);
    eai_tensor_create(&eye, EAI_DTYPE_F32, shape, 2);
    eai_tensor_create(&c, EAI_DTYPE_F32, shape, 2);

    /* A = [1..9], eye = identity */
    float *fa = (float *)a.data;
    for (int i = 0; i < 9; i++) fa[i] = (float)(i + 1);
    float *fe = (float *)eye.data;
    memset(fe, 0, 9 * sizeof(float));
    fe[0] = 1.0f; fe[4] = 1.0f; fe[8] = 1.0f;

    int in_idx[] = {0, 1};
    int out_idx[] = {2};
    eai_op_t op = {
        .type = EAI_OP_MATMUL, .input_count = 2, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_tensor_t tensors[] = {a, eye, c};
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 3 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_OK) { FAIL("dispatch failed"); goto cleanup; }

    /* A * I = A */
    float *fc = (float *)tensors[2].data;
    for (int i = 0; i < 9; i++) {
        if (fabsf(fc[i] - fa[i]) > 1e-5f) {
            char msg[64];
            snprintf(msg, sizeof(msg), "A*I[%d]: expected %f got %f", i, fa[i], fc[i]);
            FAIL(msg);
            goto cleanup;
        }
    }
    PASS();

cleanup:
    eai_tensor_destroy(&a);
    eai_tensor_destroy(&eye);
    eai_tensor_destroy(&c);
}

/* ---- compute_graph_destroy safety ---- */

static void test_graph_destroy_null(void)
{
    TEST(graph_destroy_null);
    eai_compute_graph_destroy(NULL); /* should not crash */
    PASS();
}

static void test_graph_destroy_empty(void)
{
    TEST(graph_destroy_empty);
    eai_compute_graph_t graph;
    memset(&graph, 0, sizeof(graph));
    eai_compute_graph_destroy(&graph); /* should not crash */
    if (graph.ops != NULL) { FAIL("ops should be NULL after destroy"); return; }
    if (graph.tensors != NULL) { FAIL("tensors should be NULL after destroy"); return; }
    PASS();
}

/* ---- What the CPU backend does not implement, it refuses ---- */

static void test_cpu_can_handle_only_implemented_ops(void)
{
    TEST(cpu_can_handle_only_implemented_ops);
    eai_accel_backend_t backend;
    memset(&backend, 0, sizeof(backend));

    eai_op_type_t supported[] = {
        EAI_OP_MATMUL, EAI_OP_CONV2D, EAI_OP_RELU, EAI_OP_SOFTMAX,
        EAI_OP_LAYERNORM, EAI_OP_EMBEDDING, EAI_OP_ATTENTION,
        EAI_OP_ADD, EAI_OP_MUL, EAI_OP_RESHAPE, EAI_OP_TRANSPOSE,
    };
    for (size_t i = 0; i < sizeof(supported) / sizeof(supported[0]); i++) {
        eai_op_t op = { .type = supported[i] };
        if (!eai_accel_cpu_ops.can_handle(&backend, &op)) {
            FAIL("CPU backend should handle built-in op"); return;
        }
    }

    eai_op_t custom = { .type = EAI_OP_CUSTOM };
    if (eai_accel_cpu_ops.can_handle(&backend, &custom)) {
        FAIL("CPU backend has no CUSTOM kernel"); return;
    }
    eai_op_t invalid = { .type = (eai_op_type_t)999 };
    if (eai_accel_cpu_ops.can_handle(&backend, &invalid)) {
        FAIL("CPU backend should reject unknown op type"); return;
    }
    PASS();
}

/* An op with no kernel used to be logged and skipped, and the graph reported
 * EAI_OK with its output never written. */
static void test_cpu_refuses_unimplemented_op(void)
{
    TEST(cpu_refuses_unimplemented_op);
    ensure_cpu_registered();

    int64_t shape[] = {4};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, shape, 1);
    for (int i = 0; i < 4; i++) {
        ((float *)in.data)[i] = 1.0f;
        ((float *)out.data)[i] = -7.0f;
    }

    int in_idx[] = {0};
    int out_idx[] = {1};
    eai_op_t op = {
        .type = EAI_OP_CUSTOM, .input_count = 1, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_tensor_t tensors[] = {in, out};
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 2 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_ERR_UNSUPPORTED) { FAIL("expected UNSUPPORTED for CUSTOM"); goto cleanup; }
    for (int i = 0; i < 4; i++) {
        if (((float *)tensors[1].data)[i] != -7.0f) { FAIL("output was written"); goto cleanup; }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
}

/* Every kernel reads its tensors as float32. A 2x2 INT8 tensor holds 4
 * bytes; the float kernel read and wrote 16, past the end of each buffer. */
static void test_cpu_refuses_non_f32_tensor(void)
{
    TEST(cpu_refuses_non_f32_tensor);
    ensure_cpu_registered();

    int64_t shape[] = {2, 2};
    eai_tensor_t a, b, c;
    eai_tensor_create(&a, EAI_DTYPE_INT8, shape, 2);
    eai_tensor_create(&b, EAI_DTYPE_INT8, shape, 2);
    eai_tensor_create(&c, EAI_DTYPE_INT8, shape, 2);
    memset(a.data, 1, 4);
    memset(b.data, 1, 4);
    memset(c.data, 0x5A, 4);

    int in_idx[] = {0, 1};
    int out_idx[] = {2};
    eai_op_t op = {
        .type = EAI_OP_MATMUL, .input_count = 2, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_tensor_t tensors[] = {a, b, c};
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 3 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_ERR_UNSUPPORTED) { FAIL("expected UNSUPPORTED for INT8 tensors"); goto cleanup; }
    for (int i = 0; i < 4; i++) {
        if (((uint8_t *)tensors[2].data)[i] != 0x5A) { FAIL("output was written"); goto cleanup; }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
    eai_tensor_destroy(&tensors[2]);
}

static void test_cpu_refuses_tensor_index_out_of_range(void)
{
    TEST(cpu_refuses_tensor_index_out_of_range);
    ensure_cpu_registered();

    int64_t shape[] = {4};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, shape, 1);

    int in_idx[] = {5};
    int out_idx[] = {1};
    eai_op_t op = {
        .type = EAI_OP_RELU, .input_count = 1, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    /* On the heap, so that reading tensors[5] or tensors[-1] is an error a
     * sanitizer build reports rather than a read of whatever is on the stack. */
    eai_tensor_t *tensors = malloc(2 * sizeof(*tensors));
    if (!tensors) { FAIL("malloc"); return; }
    tensors[0] = in;
    tensors[1] = out;
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 2 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for tensor index 5 of 2"); goto cleanup; }

    in_idx[0] = -1;
    st = eai_accel_dispatch(&graph);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for tensor index -1"); goto cleanup; }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
    free(tensors);
}

/* A tensor that was never given a buffer (or was destroyed) is refused, not
 * dereferenced. */
static void test_cpu_refuses_tensor_without_data(void)
{
    TEST(cpu_refuses_tensor_without_data);
    ensure_cpu_registered();

    int64_t shape[] = {4};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, shape, 1);
    memset(&out, 0, sizeof(out));
    out.dtype = EAI_DTYPE_F32;
    out.ndim = 1;
    out.shape[0] = 4;

    int in_idx[] = {0};
    int out_idx[] = {1};
    eai_op_t op = {
        .type = EAI_OP_RELU, .input_count = 1, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_tensor_t tensors[] = {in, out};
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 2 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for a tensor with no data"); goto cleanup; }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
}

/* The graph is checked as a whole before any kernel runs: a graph whose
 * second op cannot be executed does not leave its first op's output behind. */
static void test_cpu_runs_no_op_of_a_graph_it_refuses(void)
{
    TEST(cpu_runs_no_op_of_a_graph_it_refuses);
    ensure_cpu_registered();

    int64_t shape[] = {4};
    eai_tensor_t in, mid, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&mid, EAI_DTYPE_F32, shape, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, shape, 1);
    for (int i = 0; i < 4; i++) {
        ((float *)in.data)[i] = 2.0f;
        ((float *)mid.data)[i] = -7.0f;
    }

    int relu_in[] = {0};
    int relu_out[] = {1};
    int conv_in[] = {1};
    int conv_out[] = {2};
    eai_op_t ops[] = {
        { .type = EAI_OP_RELU, .input_count = 1, .output_count = 1,
          .input_indices = relu_in, .output_indices = relu_out },
        { .type = EAI_OP_CUSTOM, .input_count = 1, .output_count = 1,
          .input_indices = conv_in, .output_indices = conv_out },
    };
    eai_tensor_t tensors[] = {in, mid, out};
    eai_compute_graph_t graph = { .ops = ops, .op_count = 2, .tensors = tensors, .tensor_count = 3 };

    eai_status_t st = eai_accel_dispatch(&graph);
    if (st != EAI_ERR_UNSUPPORTED) { FAIL("expected UNSUPPORTED"); goto cleanup; }
    for (int i = 0; i < 4; i++) {
        if (((float *)tensors[1].data)[i] != -7.0f) { FAIL("RELU ran before the refusal"); goto cleanup; }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
    eai_tensor_destroy(&tensors[2]);
}

/* ---- The CPU kernels do not trust tensor shapes (#94) ----
 *
 * cpu_execute() took an element count or a dimension from one operand and
 * applied it to the others. Each test below is one row of the table in #94;
 * every one of them wrote or read past a heap buffer before the fix, which
 * `-fsanitize=address` reports as a heap-buffer-overflow in the kernel.
 *
 * These assert on the returned status, so they fail on the unfixed backend
 * without needing a sanitizer: it returned EAI_OK for every one of them.
 */

/* Build a float32 tensor whose buffer is deliberately larger than the shape
 * it reports, with a known pattern past the end. data_size stays honest, so
 * the backend sees the real size while an overrun lands somewhere observable
 * instead of in the allocator's metadata. */
#define CANARY_BYTE 0xC7

static eai_status_t dispatch_binary(eai_op_type_t type, eai_tensor_t *tensors,
                                    int tensor_count, int a, int b, int out)
{
    int in_idx[2] = {a, b};
    int out_idx[1] = {out};
    eai_op_t op = {
        .type = type, .input_count = 2, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_compute_graph_t graph = {
        .ops = &op, .op_count = 1,
        .tensors = tensors, .tensor_count = tensor_count,
    };
    return eai_accel_dispatch(&graph);
}

static eai_status_t dispatch_unary(eai_op_type_t type, eai_tensor_t *tensors,
                                   int tensor_count, int in, int out)
{
    int in_idx[1] = {in};
    int out_idx[1] = {out};
    eai_op_t op = {
        .type = type, .input_count = 1, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
    };
    eai_compute_graph_t graph = {
        .ops = &op, .op_count = 1,
        .tensors = tensors, .tensor_count = tensor_count,
    };
    return eai_accel_dispatch(&graph);
}

/* ADD over a[8], b[4], c[4]: the loop ran numel(a) = 8 times over buffers
 * holding 4 floats. The headline reproduction in #94. */
static void test_cpu_refuses_elementwise_shape_mismatch(void)
{
    TEST(cpu_refuses_elementwise_shape_mismatch);
    ensure_cpu_registered();

    int64_t s8[] = {8}, s4[] = {4};
    eai_tensor_t a, b, c;
    eai_tensor_create(&a, EAI_DTYPE_F32, s8, 1);
    eai_tensor_create(&b, EAI_DTYPE_F32, s4, 1);
    eai_tensor_create(&c, EAI_DTYPE_F32, s4, 1);
    eai_tensor_t tensors[] = {a, b, c};

    eai_status_t st = dispatch_binary(EAI_OP_ADD, tensors, 3, 0, 1, 2);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for ADD a[8]+b[4]"); goto cleanup; }

    /* MUL walks the same loop. */
    st = dispatch_binary(EAI_OP_MUL, tensors, 3, 0, 1, 2);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for MUL a[8]*b[4]"); goto cleanup; }

    /* An output too small for its inputs is the same defect. */
    eai_tensor_t t2[] = {tensors[1], tensors[1], tensors[0]};
    st = dispatch_binary(EAI_OP_ADD, t2, 3, 0, 1, 2);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for ADD b[4]+b[4] into c[8]"); goto cleanup; }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
    eai_tensor_destroy(&tensors[2]);
}

/* The same overflow caught without a sanitizer: the output buffer is longer
 * than the tensor says it is, and the bytes past the reported end carry a
 * known pattern. The unfixed kernel wrote 8 floats into a 4-float tensor and
 * destroyed it. */
static void test_cpu_elementwise_mismatch_leaves_canary_intact(void)
{
    TEST(cpu_elementwise_mismatch_leaves_canary_intact);
    ensure_cpu_registered();

    enum { REPORTED = 4, ALLOCATED = 16 };
    float *buf = malloc(ALLOCATED * sizeof(float));
    if (!buf) { FAIL("malloc"); return; }
    memset(buf, CANARY_BYTE, ALLOCATED * sizeof(float));

    int64_t s8[] = {8};
    eai_tensor_t a, b;
    eai_tensor_create(&a, EAI_DTYPE_F32, s8, 1);
    eai_tensor_create(&b, EAI_DTYPE_F32, s8, 1);
    for (int i = 0; i < 8; i++) {
        ((float *)a.data)[i] = 1.0f;
        ((float *)b.data)[i] = 2.0f;
    }

    /* c reports 4 elements; its buffer really holds 16. */
    eai_tensor_t c;
    memset(&c, 0, sizeof(c));
    c.dtype = EAI_DTYPE_F32;
    c.ndim = 1;
    c.shape[0] = REPORTED;
    c.strides[0] = 1;
    c.data = buf;
    c.data_size = REPORTED * sizeof(float);
    c.owns_data = false;

    eai_tensor_t tensors[] = {a, b, c};
    eai_status_t st = dispatch_binary(EAI_OP_ADD, tensors, 3, 0, 1, 2);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for ADD a[8]+b[8] into c[4]"); goto cleanup; }

    /* Nothing at all should have been written: the graph was refused. */
    const unsigned char *bytes = (const unsigned char *)buf;
    for (size_t i = 0; i < ALLOCATED * sizeof(float); i++) {
        if (bytes[i] != CANARY_BYTE) { FAIL("output buffer was written past its length"); goto cleanup; }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
    free(buf);
}

/* RELU in[8] -> out[4]: the count came from the input alone. */
static void test_cpu_refuses_unary_shape_mismatch(void)
{
    TEST(cpu_refuses_unary_shape_mismatch);
    ensure_cpu_registered();

    int64_t s8[] = {8}, s4[] = {4};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, s8, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, s4, 1);
    eai_tensor_t tensors[] = {in, out};

    eai_status_t st = dispatch_unary(EAI_OP_RELU, tensors, 2, 0, 1);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for RELU in[8] -> out[4]"); goto cleanup; }
    st = dispatch_unary(EAI_OP_SOFTMAX, tensors, 2, 0, 1);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for SOFTMAX in[8] -> out[4]"); goto cleanup; }
    st = dispatch_unary(EAI_OP_LAYERNORM, tensors, 2, 0, 1);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for LAYERNORM in[8] -> out[4]"); goto cleanup; }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
}

/* MATMUL a[2,3] x b[2,2]: K came from a, so the kernel read a row of b that
 * does not exist. */
static void test_cpu_refuses_matmul_inner_dimension_mismatch(void)
{
    TEST(cpu_refuses_matmul_inner_dimension_mismatch);
    ensure_cpu_registered();

    int64_t s23[] = {2, 3}, s22[] = {2, 2};
    eai_tensor_t a, b, c;
    eai_tensor_create(&a, EAI_DTYPE_F32, s23, 2);
    eai_tensor_create(&b, EAI_DTYPE_F32, s22, 2);
    eai_tensor_create(&c, EAI_DTYPE_F32, s22, 2);
    eai_tensor_t tensors[] = {a, b, c};

    eai_status_t st = dispatch_binary(EAI_OP_MATMUL, tensors, 3, 0, 1, 2);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for a[2,3] x b[2,2]"); goto cleanup; }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
    eai_tensor_destroy(&tensors[2]);
}

/* MATMUL 2x2 inputs into a [1,1] output: four floats written into one. A
 * 1-D operand is refused too - the kernel indexes shape[1] unconditionally. */
static void test_cpu_refuses_matmul_output_shape_mismatch(void)
{
    TEST(cpu_refuses_matmul_output_shape_mismatch);
    ensure_cpu_registered();

    int64_t s22[] = {2, 2}, s11[] = {1, 1}, s4[] = {4};
    eai_tensor_t a, b, small, flat;
    eai_tensor_create(&a, EAI_DTYPE_F32, s22, 2);
    eai_tensor_create(&b, EAI_DTYPE_F32, s22, 2);
    eai_tensor_create(&small, EAI_DTYPE_F32, s11, 2);
    eai_tensor_create(&flat, EAI_DTYPE_F32, s4, 1);
    eai_tensor_t tensors[] = {a, b, small, flat};

    eai_status_t st = dispatch_binary(EAI_OP_MATMUL, tensors, 4, 0, 1, 2);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for 2x2 x 2x2 -> [1,1]"); goto cleanup; }

    st = dispatch_binary(EAI_OP_MATMUL, tensors, 4, 0, 1, 3);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for a 1-D matmul output"); goto cleanup; }

    st = dispatch_binary(EAI_OP_MATMUL, tensors, 4, 3, 1, 0);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for a 1-D matmul input"); goto cleanup; }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
    eai_tensor_destroy(&tensors[2]);
    eai_tensor_destroy(&tensors[3]);
}

/* A tensor of shape {0} holds nothing, but cpu_softmax_f32 reads in[0]
 * before its loop starts. */
static void test_cpu_refuses_zero_element_tensor(void)
{
    TEST(cpu_refuses_zero_element_tensor);
    ensure_cpu_registered();

    int64_t s0[] = {0};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, s0, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, s0, 1);
    eai_tensor_t tensors[] = {in, out};

    eai_status_t st = dispatch_unary(EAI_OP_SOFTMAX, tensors, 2, 0, 1);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for a tensor of shape {0}"); goto cleanup; }
    st = dispatch_unary(EAI_OP_LAYERNORM, tensors, 2, 0, 1);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for LAYERNORM on {0}"); goto cleanup; }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
}

/* A negative dimension made every loop bound in the kernels meaningless and
 * still reported EAI_OK. */
static void test_cpu_refuses_negative_dimension(void)
{
    TEST(cpu_refuses_negative_dimension);
    ensure_cpu_registered();

    int64_t s4[] = {4};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, s4, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, s4, 1);
    eai_tensor_t tensors[] = {in, out};
    tensors[0].shape[0] = -1;
    tensors[1].shape[0] = -1;

    eai_status_t st = dispatch_unary(EAI_OP_SOFTMAX, tensors, 2, 0, 1);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for shape[0] = -1"); goto cleanup; }
    PASS();
cleanup:
    tensors[0].shape[0] = 4;
    tensors[1].shape[0] = 4;
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
}

/* eai_tensor_numel() returns int64_t and every kernel call casts it to int.
 * An element count of 2^32 + 1000 truncated to 1000 and walked a buffer
 * sized for neither number. */
static void test_cpu_refuses_element_count_that_overflows_int(void)
{
    TEST(cpu_refuses_element_count_that_overflows_int);
    ensure_cpu_registered();

    int64_t s4[] = {4};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, s4, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, s4, 1);
    eai_tensor_t tensors[] = {in, out};
    /* 2^32 + 1000, which truncates to 1000 in an int. */
    tensors[0].shape[0] = 4294968296LL;
    tensors[1].shape[0] = 4294968296LL;

    eai_status_t st = dispatch_unary(EAI_OP_RELU, tensors, 2, 0, 1);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for an element count past INT_MAX"); goto cleanup; }
    PASS();
cleanup:
    tensors[0].shape[0] = 4;
    tensors[1].shape[0] = 4;
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
}

/* A RELU whose input is a view claiming more elements than its source holds.
 * The view is now refused at creation; the dispatch is checked too, so this
 * stays a regression test for the backend if views ever change again. */
static void test_cpu_refuses_oversized_view(void)
{
    TEST(cpu_refuses_oversized_view);
    ensure_cpu_registered();

    int64_t s4[] = {4}, s8[] = {8};
    eai_tensor_t src, view, out;
    eai_tensor_create(&src, EAI_DTYPE_F32, s4, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, s8, 1);

    eai_status_t vst = eai_tensor_create_view(&view, &src, NULL, s8, 1);
    if (vst == EAI_OK) {
        /* If a view may still outgrow its source, the backend must refuse it. */
        eai_tensor_t tensors[] = {view, out};
        eai_status_t st = dispatch_unary(EAI_OP_RELU, tensors, 2, 0, 1);
        if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for a view larger than its source"); goto cleanup; }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&src);
    eai_tensor_destroy(&out);
}

/* MATMUL accumulates into c while still reading a and b. With c aliasing a,
 * the backend returned EAI_OK and the wrong numbers: 19 130 43 290 where
 * 19 22 43 50 was correct. */
static void test_cpu_refuses_matmul_output_aliasing_input(void)
{
    TEST(cpu_refuses_matmul_output_aliasing_input);
    ensure_cpu_registered();

    int64_t s22[] = {2, 2};
    eai_tensor_t a, b;
    eai_tensor_create(&a, EAI_DTYPE_F32, s22, 2);
    eai_tensor_create(&b, EAI_DTYPE_F32, s22, 2);
    const float av[] = {1, 2, 3, 4}, bv[] = {5, 6, 7, 8};
    memcpy(a.data, av, sizeof(av));
    memcpy(b.data, bv, sizeof(bv));
    eai_tensor_t tensors[] = {a, b};

    eai_status_t st = dispatch_binary(EAI_OP_MATMUL, tensors, 2, 0, 1, 0);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID when the output aliases an input"); goto cleanup; }

    /* Refused means untouched. */
    for (int i = 0; i < 4; i++) {
        if (((float *)tensors[0].data)[i] != av[i]) { FAIL("input was overwritten"); goto cleanup; }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
}

/* Two views of one source can overlap while starting at different addresses,
 * so a guard comparing only base pointers lets the kernel write over the
 * input it is still reading. Views [0,0] and [1,0] of a [3,2] source share
 * its middle row: with a = [1,2,3,4] the unguarded run returned
 * [19,22,249,290] instead of [19,22,43,50]. */
static void test_cpu_refuses_matmul_output_overlapping_input_view(void)
{
    TEST(cpu_refuses_matmul_output_overlapping_input_view);
    ensure_cpu_registered();

    int64_t s32[] = {3, 2}, s22[] = {2, 2};
    int64_t off0[] = {0, 0}, off1[] = {1, 0};
    eai_tensor_t src, b, va, vc;
    eai_tensor_create(&src, EAI_DTYPE_F32, s32, 2);
    eai_tensor_create(&b, EAI_DTYPE_F32, s22, 2);
    const float sv[] = {1, 2, 3, 4, 0, 0}, bv[] = {5, 6, 7, 8};
    memcpy(src.data, sv, sizeof(sv));
    memcpy(b.data, bv, sizeof(bv));

    if (eai_tensor_create_view(&va, &src, off0, s22, 2) != EAI_OK) {
        FAIL("a [2,2] view at [0,0] of a [3,2] source should be valid"); goto cleanup;
    }
    if (eai_tensor_create_view(&vc, &src, off1, s22, 2) != EAI_OK) {
        FAIL("a [2,2] view at [1,0] of a [3,2] source should be valid"); goto cleanup;
    }
    if (va.data == vc.data) { FAIL("the views should start at different addresses"); goto cleanup; }

    eai_tensor_t tensors[] = {va, b, vc};
    eai_status_t st = dispatch_binary(EAI_OP_MATMUL, tensors, 3, 0, 1, 2);
    if (st != EAI_ERR_INVALID) {
        FAIL("expected INVALID when the output view overlaps an input view"); goto cleanup;
    }

    /* Refused means untouched: the source still holds its original rows. */
    for (int i = 0; i < 6; i++) {
        if (((float *)src.data)[i] != sv[i]) { FAIL("the source was overwritten"); goto cleanup; }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&src);
    eai_tensor_destroy(&b);
}

/* Disjoint views of one source are legal and must keep working, or the
 * overlap check would have been a blanket ban on views. Rows 0 and 2 of a
 * [4,2] source do not intersect. */
static void test_cpu_allows_matmul_over_disjoint_views(void)
{
    TEST(cpu_allows_matmul_over_disjoint_views);
    ensure_cpu_registered();

    int64_t s42[] = {4, 2}, s22[] = {2, 2};
    int64_t off0[] = {0, 0}, off2[] = {2, 0};
    eai_tensor_t src, b, va, vc;
    eai_tensor_create(&src, EAI_DTYPE_F32, s42, 2);
    eai_tensor_create(&b, EAI_DTYPE_F32, s22, 2);
    const float sv[] = {1, 2, 3, 4, 0, 0, 0, 0}, bv[] = {5, 6, 7, 8};
    memcpy(src.data, sv, sizeof(sv));
    memcpy(b.data, bv, sizeof(bv));

    if (eai_tensor_create_view(&va, &src, off0, s22, 2) != EAI_OK ||
        eai_tensor_create_view(&vc, &src, off2, s22, 2) != EAI_OK) {
        FAIL("disjoint views of a [4,2] source should be valid"); goto cleanup;
    }

    eai_tensor_t tensors[] = {va, b, vc};
    if (dispatch_binary(EAI_OP_MATMUL, tensors, 3, 0, 1, 2) != EAI_OK) {
        FAIL("a matmul over disjoint views was refused"); goto cleanup;
    }

    /* [1,2;3,4] x [5,6;7,8] = [19,22;43,50], written to rows 2-3. */
    const float want[] = {19, 22, 43, 50};
    for (int i = 0; i < 4; i++) {
        if (((float *)src.data)[4 + i] != want[i]) { FAIL("wrong matmul result"); goto cleanup; }
    }
    /* The input rows are untouched. */
    for (int i = 0; i < 4; i++) {
        if (((float *)src.data)[i] != sv[i]) { FAIL("the input rows were modified"); goto cleanup; }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&src);
    eai_tensor_destroy(&b);
}

/* The checks must not cost well-formed graphs anything: a matmul whose
 * output happens to be a separate buffer of the right shape still runs. */
static void test_cpu_still_runs_well_formed_graphs(void)
{
    TEST(cpu_still_runs_well_formed_graphs);
    ensure_cpu_registered();

    int64_t s22[] = {2, 2};
    eai_tensor_t a, b, c;
    eai_tensor_create(&a, EAI_DTYPE_F32, s22, 2);
    eai_tensor_create(&b, EAI_DTYPE_F32, s22, 2);
    eai_tensor_create(&c, EAI_DTYPE_F32, s22, 2);
    const float av[] = {1, 2, 3, 4}, bv[] = {5, 6, 7, 8};
    memcpy(a.data, av, sizeof(av));
    memcpy(b.data, bv, sizeof(bv));
    eai_tensor_t tensors[] = {a, b, c};

    eai_status_t st = dispatch_binary(EAI_OP_MATMUL, tensors, 3, 0, 1, 2);
    if (st != EAI_OK) { FAIL("a well-formed matmul was refused"); goto cleanup; }

    const float want[] = {19, 22, 43, 50};
    for (int i = 0; i < 4; i++) {
        if (fabsf(((float *)tensors[2].data)[i] - want[i]) > 1e-5f) {
            FAIL("well-formed matmul gave the wrong answer"); goto cleanup;
        }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
    eai_tensor_destroy(&tensors[2]);
}

/* A strided view passes the extent checks (its span covers its elements)
 * but the kernels walk `data` as a flat array, so RELU over the first
 * column of a [2,2] source would read {-5, 2} instead of {-5, 3} and
 * answer {0, 2} instead of {0, 3} -- wrong, in-bounds, and silent.
 * The backend refuses the view at op entry instead. A strided output
 * is refused the same way: the kernel would write the wrong slots. */
static void test_cpu_refuses_strided_view(void)
{
    TEST(cpu_refuses_strided_view);
    ensure_cpu_registered();

    int64_t s22[] = {2, 2}, s21[] = {2, 1};
    int64_t off[] = {0, 0};
    eai_tensor_t src, view, out, in;
    eai_tensor_create(&src, EAI_DTYPE_F32, s22, 2);
    eai_tensor_create(&out, EAI_DTYPE_F32, s21, 2);
    eai_tensor_create(&in, EAI_DTYPE_F32, s21, 2);
    const float sv[] = {-5.0f, 2.0f, 3.0f, -7.0f};
    memcpy(src.data, sv, sizeof(sv));
    const float iv[] = {-5.0f, 3.0f};
    memcpy(in.data, iv, sizeof(iv));
    float *fo = (float *)out.data;
    fo[0] = 42.0f; fo[1] = 42.0f; /* canary: a refused op writes nothing */

    if (eai_tensor_create_view(&view, &src, off, s21, 2) != EAI_OK) {
        FAIL("a [2,1] view at [0,0] of a [2,2] source should be valid"); goto cleanup;
    }
    if (view.strides[0] == 1) {
        FAIL("the view should be strided, not contiguous"); goto cleanup;
    }

    /* Strided input: refused. */
    eai_tensor_t tensors[] = {view, out};
    eai_status_t st = dispatch_unary(EAI_OP_RELU, tensors, 2, 0, 1);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for a strided view input"); goto cleanup; }
    if (fo[0] != 42.0f || fo[1] != 42.0f) { FAIL("the output was written by a refused op"); goto cleanup; }

    /* Strided output: refused too, with a contiguous input. */
    eai_tensor_t tensors2[] = {in, view};
    st = dispatch_unary(EAI_OP_RELU, tensors2, 2, 0, 1);
    if (st != EAI_ERR_INVALID) { FAIL("expected INVALID for a strided view output"); goto cleanup; }
    for (int i = 0; i < 4; i++) {
        if (((float *)src.data)[i] != sv[i]) { FAIL("the source was overwritten"); goto cleanup; }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&src);
    eai_tensor_destroy(&out);
    eai_tensor_destroy(&in);
}

/* A view that IS contiguous must keep working, or the refusal would be a
 * blanket ban on views. A [2,2] view at [0,0] of a [4,2] source has the
 * strides a fresh [2,2] tensor would have, so RELU runs on it. */
static void test_cpu_allows_contiguous_view(void)
{
    TEST(cpu_allows_contiguous_view);
    ensure_cpu_registered();

    int64_t s42[] = {4, 2}, s22[] = {2, 2};
    int64_t off[] = {0, 0};
    eai_tensor_t src, view, out;
    eai_tensor_create(&src, EAI_DTYPE_F32, s42, 2);
    eai_tensor_create(&out, EAI_DTYPE_F32, s22, 2);
    const float sv[] = {-1.0f, 2.0f, 3.0f, -4.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    memcpy(src.data, sv, sizeof(sv));

    if (eai_tensor_create_view(&view, &src, off, s22, 2) != EAI_OK) {
        FAIL("a [2,2] view at [0,0] of a [4,2] source should be valid"); goto cleanup;
    }

    eai_tensor_t tensors[] = {view, out};
    if (dispatch_unary(EAI_OP_RELU, tensors, 2, 0, 1) != EAI_OK) {
        FAIL("a contiguous view was refused"); goto cleanup;
    }

    const float want[] = {0.0f, 2.0f, 3.0f, 0.0f};
    for (int i = 0; i < 4; i++) {
        if (((float *)tensors[1].data)[i] != want[i]) { FAIL("wrong RELU result over a contiguous view"); goto cleanup; }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&src);
    eai_tensor_destroy(&out);
}

/* ---- New CPU kernels: RESHAPE, TRANSPOSE, EMBEDDING, CONV2D, ATTENTION ---- */

static void test_cpu_reshape(void)
{
    TEST(cpu_reshape);
    ensure_cpu_registered();

    int64_t s_in[] = {2, 3}, s_out[] = {3, 2};
    eai_tensor_t in, out;
    eai_tensor_create(&in, EAI_DTYPE_F32, s_in, 2);
    eai_tensor_create(&out, EAI_DTYPE_F32, s_out, 2);
    for (int i = 0; i < 6; i++)
        ((float *)in.data)[i] = (float)(i + 1);

    eai_tensor_t tensors[] = {in, out};
    if (dispatch_unary(EAI_OP_RESHAPE, tensors, 2, 0, 1) != EAI_OK) {
        FAIL("reshape dispatch failed"); goto cleanup;
    }
    for (int i = 0; i < 6; i++) {
        if (fabsf(((float *)tensors[1].data)[i] - (float)(i + 1)) > 1e-6f) {
            FAIL("wrong reshaped output"); goto cleanup;
        }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
}

static void test_cpu_reshape_inplace_and_errors(void)
{
    TEST(cpu_reshape_inplace_and_errors);
    ensure_cpu_registered();

    int64_t s_in[] = {2, 3}, s_bad[] = {2, 4};
    eai_tensor_t in, bad_out;
    eai_tensor_create(&in, EAI_DTYPE_F32, s_in, 2);
    eai_tensor_create(&bad_out, EAI_DTYPE_F32, s_bad, 2);
    for (int i = 0; i < 6; i++)
        ((float *)in.data)[i] = (float)(i + 10);

    /* Exact aliasing (in-place) succeeds and preserves elements. */
    eai_tensor_t in_place_t[] = {in};
    if (dispatch_unary(EAI_OP_RESHAPE, in_place_t, 1, 0, 0) != EAI_OK) {
        FAIL("in-place reshape failed"); goto cleanup;
    }
    for (int i = 0; i < 6; i++) {
        if (fabsf(((float *)in.data)[i] - (float)(i + 10)) > 1e-6f) {
            FAIL("in-place reshape altered values"); goto cleanup;
        }
    }

    /* Element count mismatch must fail. */
    eai_tensor_t mismatch_t[] = {in, bad_out};
    if (dispatch_unary(EAI_OP_RESHAPE, mismatch_t, 2, 0, 1) != EAI_ERR_INVALID) {
        FAIL("expected INVALID for reshape numel mismatch"); goto cleanup;
    }

    /* Partial overlapping views must be rejected. */
    eai_tensor_t v_a, v_b;
    int64_t off_a[] = {0, 0}, off_b[] = {0, 1}, vs[] = {1, 2};
    eai_tensor_create_view(&v_a, &in, off_a, vs, 2);
    eai_tensor_create_view(&v_b, &in, off_b, vs, 2);
    eai_tensor_t overlap_t[] = {v_a, v_b};
    eai_status_t st = dispatch_unary(EAI_OP_RESHAPE, overlap_t, 2, 0, 1);
    eai_tensor_destroy(&v_a);
    eai_tensor_destroy(&v_b);
    if (st != EAI_ERR_INVALID) {
        FAIL("expected INVALID for overlapping reshape views"); goto cleanup;
    }
    PASS();
cleanup:
    eai_tensor_destroy(&in);
    eai_tensor_destroy(&bad_out);
}

static void test_cpu_transpose_2d_and_3d(void)
{
    TEST(cpu_transpose_2d_and_3d);
    ensure_cpu_registered();

    /* Default perm (no attrs) on 2D [2, 3] -> [3, 2]. */
    int64_t s2_in[] = {2, 3}, s2_out[] = {3, 2};
    eai_tensor_t in2, out2;
    eai_tensor_create(&in2, EAI_DTYPE_F32, s2_in, 2);
    eai_tensor_create(&out2, EAI_DTYPE_F32, s2_out, 2);
    for (int i = 0; i < 6; i++)
        ((float *)in2.data)[i] = (float)(i + 1);

    eai_tensor_t t2[] = {in2, out2};
    if (dispatch_unary(EAI_OP_TRANSPOSE, t2, 2, 0, 1) != EAI_OK) {
        FAIL("2D transpose failed"); goto cleanup_2d;
    }
    /* [[1,2,3],[4,5,6]]^T == [[1,4],[2,5],[3,6]] */
    const float exp2[] = {1, 4, 2, 5, 3, 6};
    for (int i = 0; i < 6; i++) {
        if (fabsf(((float *)t2[1].data)[i] - exp2[i]) > 1e-6f) {
            FAIL("wrong 2D transpose value"); goto cleanup_2d;
        }
    }

    /* 3D [2, 3, 4] with perm="2,0,1" -> [4, 2, 3]. */
    int64_t s3_in[] = {2, 3, 4}, s3_out[] = {4, 2, 3};
    eai_tensor_t in3, out3;
    eai_tensor_create(&in3, EAI_DTYPE_F32, s3_in, 3);
    eai_tensor_create(&out3, EAI_DTYPE_F32, s3_out, 3);
    for (int i = 0; i < 24; i++)
        ((float *)in3.data)[i] = (float)i;

    int in_idx[] = {0}, out_idx[] = {1};
    eai_kv_t attr = { .key = "perm", .value = "2,0,1" };
    eai_op_t op = {
        .type = EAI_OP_TRANSPOSE, .input_count = 1, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
        .attrs = &attr, .attr_count = 1,
    };
    eai_tensor_t t3[] = {in3, out3};
    eai_compute_graph_t g = { .ops = &op, .op_count = 1, .tensors = t3, .tensor_count = 2 };
    if (eai_accel_dispatch(&g) != EAI_OK) {
        eai_tensor_destroy(&t3[0]);
        eai_tensor_destroy(&t3[1]);
        FAIL("3D transpose failed"); goto cleanup_2d;
    }
    for (int d0 = 0; d0 < 4; d0++) {
        for (int d1 = 0; d1 < 2; d1++) {
            for (int d2 = 0; d2 < 3; d2++) {
                float got = ((float *)t3[1].data)[(d0 * 2 + d1) * 3 + d2];
                float want = ((float *)t3[0].data)[(d1 * 3 + d2) * 4 + d0];
                if (fabsf(got - want) > 1e-6f) {
                    eai_tensor_destroy(&t3[0]);
                    eai_tensor_destroy(&t3[1]);
                    FAIL("wrong 3D transpose element"); goto cleanup_2d;
                }
            }
        }
    }
    eai_tensor_destroy(&t3[0]);
    eai_tensor_destroy(&t3[1]);
    PASS();
cleanup_2d:
    eai_tensor_destroy(&t2[0]);
    eai_tensor_destroy(&t2[1]);
}

static void test_cpu_transpose_refuses_invalid(void)
{
    TEST(cpu_transpose_refuses_invalid);
    ensure_cpu_registered();

    int64_t s_in[] = {2, 3}, s_out[] = {3, 2};
    eai_tensor_t in, out, same_shape;
    eai_tensor_create(&in, EAI_DTYPE_F32, s_in, 2);
    eai_tensor_create(&out, EAI_DTYPE_F32, s_out, 2);
    eai_tensor_create(&same_shape, EAI_DTYPE_F32, s_in, 2);

    const char *bad_perms[] = {"0,0", "0,2", "1,a", "1", "1,0,2", ""};
    int in_idx[] = {0}, out_idx[] = {1};
    eai_tensor_t tensors[] = {in, out};
    for (size_t i = 0; i < sizeof(bad_perms) / sizeof(bad_perms[0]); i++) {
        eai_kv_t attr = { .key = "perm", .value = bad_perms[i] };
        eai_op_t op = {
            .type = EAI_OP_TRANSPOSE, .input_count = 1, .output_count = 1,
            .input_indices = in_idx, .output_indices = out_idx,
            .attrs = &attr, .attr_count = 1,
        };
        eai_compute_graph_t g = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 2 };
        if (eai_accel_dispatch(&g) != EAI_ERR_INVALID) {
            FAIL("expected INVALID for malformed perm"); goto cleanup;
        }
    }

    /* Output shape mismatch for default reverse perm. */
    eai_tensor_t bad_t[] = {in, same_shape};
    if (dispatch_unary(EAI_OP_TRANSPOSE, bad_t, 2, 0, 1) != EAI_ERR_INVALID) {
        FAIL("expected INVALID for output shape mismatch"); goto cleanup;
    }

    /* In-place overlap must fail for square transpose [2,2]. */
    int64_t s_sq[] = {2, 2};
    eai_tensor_t sq;
    eai_tensor_create(&sq, EAI_DTYPE_F32, s_sq, 2);
    eai_tensor_t sq_t[] = {sq};
    eai_status_t st = dispatch_unary(EAI_OP_TRANSPOSE, sq_t, 1, 0, 0);
    eai_tensor_destroy(&sq);
    if (st != EAI_ERR_INVALID) {
        FAIL("expected INVALID for in-place transpose"); goto cleanup;
    }
    PASS();
cleanup:
    eai_tensor_destroy(&in);
    eai_tensor_destroy(&out);
    eai_tensor_destroy(&same_shape);
}

static void test_cpu_embedding(void)
{
    TEST(cpu_embedding);
    ensure_cpu_registered();

    int64_t s_tbl[] = {4, 3}, s_idx[] = {2, 2}, s_out[] = {2, 2, 3};
    eai_tensor_t tbl, idx, out;
    eai_tensor_create(&tbl, EAI_DTYPE_F32, s_tbl, 2);
    eai_tensor_create(&idx, EAI_DTYPE_INT32, s_idx, 2);
    eai_tensor_create(&out, EAI_DTYPE_F32, s_out, 3);

    for (int i = 0; i < 12; i++)
        ((float *)tbl.data)[i] = (float)(i + 1) * 0.5f;
    int32_t ids[] = {3, 0, 2, 3};
    memcpy(idx.data, ids, sizeof(ids));

    eai_tensor_t tensors[] = {tbl, idx, out};
    if (dispatch_binary(EAI_OP_EMBEDDING, tensors, 3, 0, 1, 2) != EAI_OK) {
        FAIL("embedding dispatch failed"); goto cleanup;
    }
    for (int i = 0; i < 4; i++) {
        for (int d = 0; d < 3; d++) {
            float got = ((float *)tensors[2].data)[i * 3 + d];
            float want = ((float *)tbl.data)[ids[i] * 3 + d];
            if (fabsf(got - want) > 1e-6f) {
                FAIL("wrong embedding row"); goto cleanup;
            }
        }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&tensors[0]);
    eai_tensor_destroy(&tensors[1]);
    eai_tensor_destroy(&tensors[2]);
}

static void test_cpu_embedding_refuses_invalid(void)
{
    TEST(cpu_embedding_refuses_invalid);
    ensure_cpu_registered();

    int64_t s_tbl[] = {4, 3}, s_idx[] = {2}, s_out[] = {2, 3}, s_bad_out[] = {2, 4};
    eai_tensor_t tbl, idx, fidx, out, bad_out;
    eai_tensor_create(&tbl, EAI_DTYPE_F32, s_tbl, 2);
    eai_tensor_create(&idx, EAI_DTYPE_INT32, s_idx, 1);
    eai_tensor_create(&fidx, EAI_DTYPE_F32, s_idx, 1);
    eai_tensor_create(&out, EAI_DTYPE_F32, s_out, 2);
    eai_tensor_create(&bad_out, EAI_DTYPE_F32, s_bad_out, 2);
    for (int i = 0; i < 6; i++)
        ((float *)out.data)[i] = -9.0f;

    /* Float32 indices must return UNSUPPORTED. */
    eai_tensor_t t_fidx[] = {tbl, fidx, out};
    if (dispatch_binary(EAI_OP_EMBEDDING, t_fidx, 3, 0, 1, 2) != EAI_ERR_UNSUPPORTED) {
        FAIL("expected UNSUPPORTED for F32 indices"); goto cleanup;
    }

    /* Out-of-bounds positive index. */
    ((int32_t *)idx.data)[0] = 0;
    ((int32_t *)idx.data)[1] = 4;
    eai_tensor_t t_oob[] = {tbl, idx, out};
    if (dispatch_binary(EAI_OP_EMBEDDING, t_oob, 3, 0, 1, 2) != EAI_ERR_INVALID) {
        FAIL("expected INVALID for index == vocab"); goto cleanup;
    }

    /* Negative index must refuse and leave output untouched. */
    ((int32_t *)idx.data)[0] = -1;
    ((int32_t *)idx.data)[1] = 1;
    if (dispatch_binary(EAI_OP_EMBEDDING, t_oob, 3, 0, 1, 2) != EAI_ERR_INVALID) {
        FAIL("expected INVALID for negative index"); goto cleanup;
    }
    for (int i = 0; i < 6; i++) {
        if (((float *)out.data)[i] != -9.0f) { FAIL("output mutated on error"); goto cleanup; }
    }

    /* Output shape mismatch. */
    ((int32_t *)idx.data)[0] = 0;
    ((int32_t *)idx.data)[1] = 1;
    eai_tensor_t t_bad_out[] = {tbl, idx, bad_out};
    if (dispatch_binary(EAI_OP_EMBEDDING, t_bad_out, 3, 0, 1, 2) != EAI_ERR_INVALID) {
        FAIL("expected INVALID for embedding output shape mismatch"); goto cleanup;
    }
    PASS();
cleanup:
    eai_tensor_destroy(&tbl);
    eai_tensor_destroy(&idx);
    eai_tensor_destroy(&fidx);
    eai_tensor_destroy(&out);
    eai_tensor_destroy(&bad_out);
}

static void test_cpu_conv2d(void)
{
    TEST(cpu_conv2d);
    ensure_cpu_registered();

    /* Basic 1x1x3x3 * 1x1x2x2 -> 1x1x2x2 with default stride=1, padding=0. */
    int64_t si1[] = {1, 1, 3, 3}, sw1[] = {1, 1, 2, 2}, so1[] = {1, 1, 2, 2};
    eai_tensor_t in1, w1, out1;
    eai_tensor_create(&in1, EAI_DTYPE_F32, si1, 4);
    eai_tensor_create(&w1, EAI_DTYPE_F32, sw1, 4);
    eai_tensor_create(&out1, EAI_DTYPE_F32, so1, 4);
    for (int i = 0; i < 9; i++) ((float *)in1.data)[i] = (float)(i + 1);
    const float kern1[] = {1, 0, 0, -1};
    memcpy(w1.data, kern1, sizeof(kern1));

    eai_tensor_t t1[] = {in1, w1, out1};
    if (dispatch_binary(EAI_OP_CONV2D, t1, 3, 0, 1, 2) != EAI_OK) {
        FAIL("conv2d basic failed"); goto cleanup1;
    }
    /* Top-left: 1 - 5 = -4; Top-right: 2 - 6 = -4; Bot-left: 4 - 8 = -4; Bot-right: 5 - 9 = -4 */
    for (int i = 0; i < 4; i++) {
        if (fabsf(((float *)t1[2].data)[i] - (-4.0f)) > 1e-5f) {
            FAIL("wrong basic conv2d result"); goto cleanup1;
        }
    }

    /* Multi-batch/channel with stride=2, padding=1: [2,2,4,4] * [3,2,3,3] -> [2,3,2,2]. */
    int64_t si2[] = {2, 2, 4, 4}, sw2[] = {3, 2, 3, 3}, so2[] = {2, 3, 2, 2};
    eai_tensor_t in2, w2, out2;
    eai_tensor_create(&in2, EAI_DTYPE_F32, si2, 4);
    eai_tensor_create(&w2, EAI_DTYPE_F32, sw2, 4);
    eai_tensor_create(&out2, EAI_DTYPE_F32, so2, 4);
    for (int i = 0; i < 2 * 2 * 4 * 4; i++) ((float *)in2.data)[i] = (float)((i % 7) - 3) * 0.25f;
    for (int i = 0; i < 3 * 2 * 3 * 3; i++) ((float *)w2.data)[i] = (float)((i % 5) - 2) * 0.5f;

    int in_idx[] = {0, 1}, out_idx[] = {2};
    eai_kv_t attrs[] = {
        { .key = "stride", .value = "2" },
        { .key = "padding", .value = "1" },
    };
    eai_op_t op = {
        .type = EAI_OP_CONV2D, .input_count = 2, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx,
        .attrs = attrs, .attr_count = 2,
    };
    eai_tensor_t t2[] = {in2, w2, out2};
    eai_compute_graph_t g = { .ops = &op, .op_count = 1, .tensors = t2, .tensor_count = 3 };
    if (eai_accel_dispatch(&g) != EAI_OK) {
        eai_tensor_destroy(&t2[0]); eai_tensor_destroy(&t2[1]); eai_tensor_destroy(&t2[2]);
        FAIL("strided padded conv2d failed"); goto cleanup1;
    }
    for (int n = 0; n < 2; n++) {
        for (int co = 0; co < 3; co++) {
            for (int oh = 0; oh < 2; oh++) {
                for (int ow = 0; ow < 2; ow++) {
                    float expected = 0.0f;
                    for (int ci = 0; ci < 2; ci++) {
                        for (int kh = 0; kh < 3; kh++) {
                            int ih = oh * 2 - 1 + kh;
                            if (ih < 0 || ih >= 4) continue;
                            for (int kw = 0; kw < 3; kw++) {
                                int iw = ow * 2 - 1 + kw;
                                if (iw < 0 || iw >= 4) continue;
                                expected += ((float *)t2[0].data)[((n * 2 + ci) * 4 + ih) * 4 + iw] *
                                            ((float *)t2[1].data)[((co * 2 + ci) * 3 + kh) * 3 + kw];
                            }
                        }
                    }
                    float got = ((float *)t2[2].data)[((n * 3 + co) * 2 + oh) * 2 + ow];
                    if (fabsf(got - expected) > 1e-5f) {
                        eai_tensor_destroy(&t2[0]); eai_tensor_destroy(&t2[1]); eai_tensor_destroy(&t2[2]);
                        FAIL("strided padded conv2d value mismatch"); goto cleanup1;
                    }
                }
            }
        }
    }
    eai_tensor_destroy(&t2[0]);
    eai_tensor_destroy(&t2[1]);
    eai_tensor_destroy(&t2[2]);
    PASS();
cleanup1:
    eai_tensor_destroy(&t1[0]);
    eai_tensor_destroy(&t1[1]);
    eai_tensor_destroy(&t1[2]);
}

static void test_cpu_conv2d_refuses_invalid(void)
{
    TEST(cpu_conv2d_refuses_invalid);
    ensure_cpu_registered();

    int64_t si[] = {1, 1, 3, 3}, sw[] = {1, 1, 2, 2}, so[] = {1, 1, 2, 2}, sbad[] = {1, 1, 3, 3};
    eai_tensor_t in, w, out, bad_out;
    eai_tensor_create(&in, EAI_DTYPE_F32, si, 4);
    eai_tensor_create(&w, EAI_DTYPE_F32, sw, 4);
    eai_tensor_create(&out, EAI_DTYPE_F32, so, 4);
    eai_tensor_create(&bad_out, EAI_DTYPE_F32, sbad, 4);

    int in_idx[] = {0, 1}, out_idx[] = {2};
    eai_tensor_t tensors[] = {in, w, out};

    eai_kv_t bad_attrs[] = {
        { .key = "stride", .value = "0" },
        { .key = "padding", .value = "-1" },
        { .key = "stride", .value = "2,x" },
    };
    for (size_t i = 0; i < sizeof(bad_attrs) / sizeof(bad_attrs[0]); i++) {
        eai_op_t op = {
            .type = EAI_OP_CONV2D, .input_count = 2, .output_count = 1,
            .input_indices = in_idx, .output_indices = out_idx,
            .attrs = &bad_attrs[i], .attr_count = 1,
        };
        eai_compute_graph_t g = { .ops = &op, .op_count = 1, .tensors = tensors, .tensor_count = 3 };
        if (eai_accel_dispatch(&g) != EAI_ERR_INVALID) {
            FAIL("expected INVALID for bad conv2d attr"); goto cleanup;
        }
    }

    eai_tensor_t bad_t[] = {in, w, bad_out};
    if (dispatch_binary(EAI_OP_CONV2D, bad_t, 3, 0, 1, 2) != EAI_ERR_INVALID) {
        FAIL("expected INVALID for conv2d output shape mismatch"); goto cleanup;
    }

    /* Output aliasing input must be refused. */
    int64_t sk1[] = {1, 1, 1, 1};
    eai_tensor_t k1;
    eai_tensor_create(&k1, EAI_DTYPE_F32, sk1, 4);
    eai_tensor_t alias_t[] = {in, k1};
    int a_in[] = {0, 1}, a_out[] = {0};
    eai_op_t a_op = {
        .type = EAI_OP_CONV2D, .input_count = 2, .output_count = 1,
        .input_indices = a_in, .output_indices = a_out,
    };
    eai_compute_graph_t g_alias = { .ops = &a_op, .op_count = 1, .tensors = alias_t, .tensor_count = 2 };
    eai_status_t st = eai_accel_dispatch(&g_alias);
    eai_tensor_destroy(&k1);
    if (st != EAI_ERR_INVALID) {
        FAIL("expected INVALID for conv2d overlapping output"); goto cleanup;
    }
    PASS();
cleanup:
    eai_tensor_destroy(&in);
    eai_tensor_destroy(&w);
    eai_tensor_destroy(&out);
    eai_tensor_destroy(&bad_out);
}

static void test_cpu_attention_and_causal(void)
{
    TEST(cpu_attention_and_causal);
    ensure_cpu_registered();

    /* 2D non-causal [2, 2]. */
    int64_t s2[] = {2, 2};
    eai_tensor_t q, k, v, out;
    eai_tensor_create(&q, EAI_DTYPE_F32, s2, 2);
    eai_tensor_create(&k, EAI_DTYPE_F32, s2, 2);
    eai_tensor_create(&v, EAI_DTYPE_F32, s2, 2);
    eai_tensor_create(&out, EAI_DTYPE_F32, s2, 2);
    const float qk_vals[] = {1.0f, 0.0f, 0.0f, 1.0f};
    const float v_vals[]  = {10.0f, 0.0f, 0.0f, 20.0f};
    memcpy(q.data, qk_vals, sizeof(qk_vals));
    memcpy(k.data, qk_vals, sizeof(qk_vals));
    memcpy(v.data, v_vals, sizeof(v_vals));

    int in3[] = {0, 1, 2}, out1[] = {3};
    eai_op_t op = {
        .type = EAI_OP_ATTENTION, .input_count = 3, .output_count = 1,
        .input_indices = in3, .output_indices = out1,
    };
    eai_tensor_t t2[] = {q, k, v, out};
    eai_compute_graph_t g = { .ops = &op, .op_count = 1, .tensors = t2, .tensor_count = 4 };
    if (eai_accel_dispatch(&g) != EAI_OK) {
        FAIL("2D attention failed"); goto cleanup;
    }
    float s_diag = 1.0f / sqrtf(2.0f);
    float e_diag = expf(s_diag);
    float w_self = e_diag / (e_diag + 1.0f);
    float w_other = 1.0f / (e_diag + 1.0f);
    if (fabsf(((float *)t2[3].data)[0] - 10.0f * w_self) > 1e-5f ||
        fabsf(((float *)t2[3].data)[1] - 20.0f * w_other) > 1e-5f ||
        fabsf(((float *)t2[3].data)[2] - 10.0f * w_other) > 1e-5f ||
        fabsf(((float *)t2[3].data)[3] - 20.0f * w_self) > 1e-5f) {
        FAIL("wrong 2D attention weights"); goto cleanup;
    }

    /* Causal 3D [2, 3, 2]: row q=0 only attends to k=0 so out[b,0,:] == V[b,0,:]. */
    int64_t s3[] = {2, 3, 2};
    eai_tensor_t qb, kb, vb, ob;
    eai_tensor_create(&qb, EAI_DTYPE_F32, s3, 3);
    eai_tensor_create(&kb, EAI_DTYPE_F32, s3, 3);
    eai_tensor_create(&vb, EAI_DTYPE_F32, s3, 3);
    eai_tensor_create(&ob, EAI_DTYPE_F32, s3, 3);
    for (int i = 0; i < 12; i++) {
        ((float *)qb.data)[i] = 0.5f * (float)((i % 3) + 1);
        ((float *)kb.data)[i] = 0.25f * (float)((i % 4) + 1);
        ((float *)vb.data)[i] = (float)(i + 100);
    }
    eai_kv_t causal_attr = { .key = "causal", .value = "true" };
    eai_op_t op_c = {
        .type = EAI_OP_ATTENTION, .input_count = 3, .output_count = 1,
        .input_indices = in3, .output_indices = out1,
        .attrs = &causal_attr, .attr_count = 1,
    };
    eai_tensor_t t3[] = {qb, kb, vb, ob};
    eai_compute_graph_t g_c = { .ops = &op_c, .op_count = 1, .tensors = t3, .tensor_count = 4 };
    eai_status_t st = eai_accel_dispatch(&g_c);
    if (st == EAI_OK) {
        for (int b = 0; b < 2; b++) {
            for (int d = 0; d < 2; d++) {
                float got = ((float *)t3[3].data)[b * 6 + d];
                float want = ((float *)t3[2].data)[b * 6 + d];
                if (fabsf(got - want) > 1e-5f) st = EAI_ERR_INVALID;
            }
        }
    }
    eai_tensor_destroy(&qb); eai_tensor_destroy(&kb);
    eai_tensor_destroy(&vb); eai_tensor_destroy(&ob);
    if (st != EAI_OK) { FAIL("causal batched attention check failed"); goto cleanup; }

    /* Skv > 256 exercises heap scratch allocation cleanly. */
    int64_t sq_l[] = {1, 2}, sk_l[] = {300, 2}, sv_l[] = {300, 2};
    eai_tensor_t ql, kl, vl, ol;
    eai_tensor_create(&ql, EAI_DTYPE_F32, sq_l, 2);
    eai_tensor_create(&kl, EAI_DTYPE_F32, sk_l, 2);
    eai_tensor_create(&vl, EAI_DTYPE_F32, sv_l, 2);
    eai_tensor_create(&ol, EAI_DTYPE_F32, sq_l, 2);
    for (int i = 0; i < 300; i++) {
        ((float *)vl.data)[i * 2] = 3.0f;
        ((float *)vl.data)[i * 2 + 1] = -2.0f;
    }
    eai_tensor_t tl[] = {ql, kl, vl, ol};
    eai_compute_graph_t gl = { .ops = &op, .op_count = 1, .tensors = tl, .tensor_count = 4 };
    st = eai_accel_dispatch(&gl);
    if (st == EAI_OK &&
        (fabsf(((float *)tl[3].data)[0] - 3.0f) > 1e-4f ||
         fabsf(((float *)tl[3].data)[1] - (-2.0f)) > 1e-4f)) {
        st = EAI_ERR_INVALID;
    }
    eai_tensor_destroy(&ql); eai_tensor_destroy(&kl);
    eai_tensor_destroy(&vl); eai_tensor_destroy(&ol);
    if (st != EAI_OK) { FAIL("long-seq attention failed"); goto cleanup; }

    PASS();
cleanup:
    eai_tensor_destroy(&q);
    eai_tensor_destroy(&k);
    eai_tensor_destroy(&v);
    eai_tensor_destroy(&out);
}

static void test_cpu_attention_refuses_invalid(void)
{
    TEST(cpu_attention_refuses_invalid);
    ensure_cpu_registered();

    int64_t s_q[] = {2, 2}, s_kbad_d[] = {2, 3}, s_vbad_s[] = {3, 2};
    eai_tensor_t q, k, v, out, k_bad, v_bad;
    eai_tensor_create(&q, EAI_DTYPE_F32, s_q, 2);
    eai_tensor_create(&k, EAI_DTYPE_F32, s_q, 2);
    eai_tensor_create(&v, EAI_DTYPE_F32, s_q, 2);
    eai_tensor_create(&out, EAI_DTYPE_F32, s_q, 2);
    eai_tensor_create(&k_bad, EAI_DTYPE_F32, s_kbad_d, 2);
    eai_tensor_create(&v_bad, EAI_DTYPE_F32, s_vbad_s, 2);

    int in3[] = {0, 1, 2}, out1[] = {3};
    eai_tensor_t t_kd[] = {q, k_bad, v, out};
    eai_op_t op = {
        .type = EAI_OP_ATTENTION, .input_count = 3, .output_count = 1,
        .input_indices = in3, .output_indices = out1,
    };
    eai_compute_graph_t g = { .ops = &op, .op_count = 1, .tensors = t_kd, .tensor_count = 4 };
    if (eai_accel_dispatch(&g) != EAI_ERR_INVALID) {
        FAIL("expected INVALID for K dim mismatch"); goto cleanup;
    }

    eai_tensor_t t_vs[] = {q, k, v_bad, out};
    g.tensors = t_vs;
    if (eai_accel_dispatch(&g) != EAI_ERR_INVALID) {
        FAIL("expected INVALID for V seq mismatch"); goto cleanup;
    }

    eai_kv_t bad_causal = { .key = "causal", .value = "maybe" };
    eai_op_t op_bc = {
        .type = EAI_OP_ATTENTION, .input_count = 3, .output_count = 1,
        .input_indices = in3, .output_indices = out1,
        .attrs = &bad_causal, .attr_count = 1,
    };
    eai_tensor_t t_ok[] = {q, k, v, out};
    g.ops = &op_bc;
    g.tensors = t_ok;
    if (eai_accel_dispatch(&g) != EAI_ERR_INVALID) {
        FAIL("expected INVALID for malformed causal attr"); goto cleanup;
    }

    /* Output aliasing Q must fail. */
    int out_alias[] = {0};
    op.output_indices = out_alias;
    g.ops = &op;
    if (eai_accel_dispatch(&g) != EAI_ERR_INVALID) {
        FAIL("expected INVALID for attention output aliasing Q"); goto cleanup;
    }
    PASS();
cleanup:
    eai_tensor_destroy(&q); eai_tensor_destroy(&k);
    eai_tensor_destroy(&v); eai_tensor_destroy(&out);
    eai_tensor_destroy(&k_bad); eai_tensor_destroy(&v_bad);
}

static void test_cpu_multiop_pipeline(void)
{
    TEST(cpu_multiop_pipeline);
    ensure_cpu_registered();

    /* Graph: EMBEDDING -> RESHAPE -> ATTENTION -> RELU.
     * Table [2, 2], ids [2], emb [2, 2] -> reshape [1, 2, 2]
     * -> attention(Q=reshaped, K=reshaped, V=reshaped) -> relu. */
    int64_t s_tbl[] = {2, 2}, s_ids[] = {2}, s_2d[] = {2, 2}, s_3d[] = {1, 2, 2};
    eai_tensor_t tbl, ids, emb, rsh, att, rel;
    eai_tensor_create(&tbl, EAI_DTYPE_F32, s_tbl, 2);
    eai_tensor_create(&ids, EAI_DTYPE_INT32, s_ids, 1);
    eai_tensor_create(&emb, EAI_DTYPE_F32, s_2d, 2);
    eai_tensor_create(&rsh, EAI_DTYPE_F32, s_3d, 3);
    eai_tensor_create(&att, EAI_DTYPE_F32, s_3d, 3);
    eai_tensor_create(&rel, EAI_DTYPE_F32, s_3d, 3);

    ((float *)tbl.data)[0] = 2.0f; ((float *)tbl.data)[1] = -4.0f;
    ((float *)tbl.data)[2] = 0.0f; ((float *)tbl.data)[3] = 2.0f;
    ((int32_t *)ids.data)[0] = 0;
    ((int32_t *)ids.data)[1] = 1;

    int i0[] = {0, 1}, o0[] = {2};
    int i1[] = {2},    o1[] = {3};
    int i2[] = {3, 3, 3}, o2[] = {4};
    int i3[] = {4},    o3[] = {5};
    eai_op_t ops[] = {
        { .type = EAI_OP_EMBEDDING, .input_count = 2, .output_count = 1,
          .input_indices = i0, .output_indices = o0 },
        { .type = EAI_OP_RESHAPE, .input_count = 1, .output_count = 1,
          .input_indices = i1, .output_indices = o1 },
        { .type = EAI_OP_ATTENTION, .input_count = 3, .output_count = 1,
          .input_indices = i2, .output_indices = o2 },
        { .type = EAI_OP_RELU, .input_count = 1, .output_count = 1,
          .input_indices = i3, .output_indices = o3 },
    };
    eai_tensor_t tensors[] = {tbl, ids, emb, rsh, att, rel};
    eai_compute_graph_t g = { .ops = ops, .op_count = 4, .tensors = tensors, .tensor_count = 6 };
    if (eai_accel_dispatch(&g) != EAI_OK) {
        FAIL("multiop pipeline failed"); goto cleanup;
    }
    /* Every RELU output must be >= 0 and non-trivial. */
    for (int i = 0; i < 4; i++) {
        if (((float *)tensors[5].data)[i] < 0.0f) {
            FAIL("negative value after RELU"); goto cleanup;
        }
    }
    PASS();
cleanup:
    for (int i = 0; i < 6; i++) eai_tensor_destroy(&tensors[i]);
}

/* Regression test: op 0 overwrites a buffer aliased by EMBEDDING's INT32 index
 * tensor after cpu_check_graph() already passed with in-bounds initial indices. */
static void test_cpu_embedding_aliasing_midgraph_refuses_oob(void)
{
    TEST(cpu_embedding_aliasing_midgraph_refuses_oob);
    ensure_cpu_registered();

    int64_t s2[] = {2}, s_tbl[] = {4, 2}, s_out[] = {2, 2};
    eai_tensor_t src, tbl, emb_out;
    eai_tensor_create(&src, EAI_DTYPE_F32, s2, 1);
    eai_tensor_create(&tbl, EAI_DTYPE_F32, s_tbl, 2);
    eai_tensor_create(&emb_out, EAI_DTYPE_F32, s_out, 2);

    int32_t shared_buf[2] = {1, 2};
    int32_t oob = 1000000;
    float oob_bits = 0.0f;
    memcpy(&oob_bits, &oob, sizeof(oob));
    ((float *)src.data)[0] = oob_bits;
    ((float *)src.data)[1] = oob_bits;
    for (int i = 0; i < 4; i++) ((float *)emb_out.data)[i] = -5.0f;

    eai_tensor_t rsh_out = {
        .dtype = EAI_DTYPE_F32, .ndim = 1, .shape = {2}, .strides = {1},
        .data = shared_buf, .data_size = sizeof(shared_buf), .owns_data = false,
    };
    eai_tensor_t ids = {
        .dtype = EAI_DTYPE_INT32, .ndim = 1, .shape = {2}, .strides = {1},
        .data = shared_buf, .data_size = sizeof(shared_buf), .owns_data = false,
    };

    int i0[] = {0}, o0[] = {1};
    int i1[] = {2, 3}, o1[] = {4};
    eai_op_t ops[] = {
        { .type = EAI_OP_RESHAPE, .input_count = 1, .output_count = 1,
          .input_indices = i0, .output_indices = o0 },
        { .type = EAI_OP_EMBEDDING, .input_count = 2, .output_count = 1,
          .input_indices = i1, .output_indices = o1 },
    };
    eai_tensor_t tensors[] = {src, rsh_out, tbl, ids, emb_out};
    eai_compute_graph_t g = { .ops = ops, .op_count = 2, .tensors = tensors, .tensor_count = 5 };

    if (eai_accel_dispatch(&g) != EAI_ERR_INVALID) {
        FAIL("expected INVALID when prior op mutates embedding index out of range"); goto cleanup;
    }
    for (int i = 0; i < 4; i++) {
        if (((float *)emb_out.data)[i] != -5.0f) {
            FAIL("out-of-bounds embedding wrote output"); goto cleanup;
        }
    }
    PASS();
cleanup:
    eai_tensor_destroy(&src);
    eai_tensor_destroy(&tbl);
    eai_tensor_destroy(&emb_out);
}

int main(void)
{
    printf("=== EAI Accel Backend Tests (Comprehensive) ===\n\n");

    test_register_null_ops();
    test_register_null_name();
    test_register_duplicate();
    test_find_null_name();
    test_find_nonexistent();
    test_find_by_type_cpu();
    test_find_by_type_nonexistent();
    test_accel_list();
    test_accel_list_limited();
    test_cpu_backend_info();
    test_cpu_backend_info_null();
    test_cpu_can_handle_null_op();
    test_cpu_can_handle_valid_op();
    test_dispatch_null_graph();
    test_dispatch_null_ops_in_graph();
    test_dispatch_zero_op_count();
    test_cpu_relu();
    test_cpu_add();
    test_cpu_mul();
    test_cpu_layernorm();
    test_cpu_layernorm_nonconstant();
    test_cpu_softmax_large_values();
    test_cpu_matmul_identity();
    test_cpu_can_handle_only_implemented_ops();
    test_cpu_refuses_unimplemented_op();
    test_cpu_refuses_non_f32_tensor();
    test_cpu_refuses_tensor_index_out_of_range();
    test_cpu_refuses_tensor_without_data();
    test_cpu_runs_no_op_of_a_graph_it_refuses();
    test_cpu_refuses_elementwise_shape_mismatch();
    test_cpu_elementwise_mismatch_leaves_canary_intact();
    test_cpu_refuses_unary_shape_mismatch();
    test_cpu_refuses_matmul_inner_dimension_mismatch();
    test_cpu_refuses_matmul_output_shape_mismatch();
    test_cpu_refuses_zero_element_tensor();
    test_cpu_refuses_negative_dimension();
    test_cpu_refuses_element_count_that_overflows_int();
    test_cpu_refuses_oversized_view();
    test_cpu_refuses_matmul_output_aliasing_input();
    test_cpu_refuses_matmul_output_overlapping_input_view();
    test_cpu_allows_matmul_over_disjoint_views();
    test_cpu_still_runs_well_formed_graphs();
    test_cpu_refuses_strided_view();
    test_cpu_allows_contiguous_view();
    test_cpu_reshape();
    test_cpu_reshape_inplace_and_errors();
    test_cpu_transpose_2d_and_3d();
    test_cpu_transpose_refuses_invalid();
    test_cpu_embedding();
    test_cpu_embedding_refuses_invalid();
    test_cpu_conv2d();
    test_cpu_conv2d_refuses_invalid();
    test_cpu_attention_and_causal();
    test_cpu_attention_refuses_invalid();
    test_cpu_multiop_pipeline();
    test_cpu_embedding_aliasing_midgraph_refuses_oob();
    test_graph_destroy_null();
    test_graph_destroy_empty();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
