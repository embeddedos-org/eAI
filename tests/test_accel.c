// SPDX-License-Identifier: MIT
// Tests for tensor library and accelerator backend

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "eai/accel.h"

extern const eai_accel_backend_ops_t eai_accel_cpu_ops;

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

static eai_status_t dummy_accel_init(eai_accel_backend_t *b, const eai_kv_t *c, int n)
{
    (void)b; (void)c; (void)n;
    return EAI_OK;
}

static void test_registry_and_list_guards(void)
{
    TEST(registry_and_list_guards);
    eai_accel_reset();

    /* Reject empty name, out-of-range type, or NULL init/execute callbacks. */
    eai_accel_backend_ops_t empty_name = {
        .name = "", .type = EAI_BACKEND_CPU, .init = dummy_accel_init,
        .execute = eai_accel_cpu_ops.execute
    };
    eai_accel_backend_ops_t bad_type = {
        .name = "badtype", .type = (eai_backend_type_t)99,
        .init = dummy_accel_init, .execute = eai_accel_cpu_ops.execute
    };
    eai_accel_backend_ops_t no_exec = {
        .name = "noexec", .type = EAI_BACKEND_CPU, .init = dummy_accel_init, .execute = NULL
    };
    if (eai_accel_register(&empty_name) != EAI_ERR_INVALID ||
        eai_accel_register(&bad_type) != EAI_ERR_INVALID ||
        eai_accel_register(&no_exec) != EAI_ERR_INVALID) {
        FAIL("register accepted invalid backend ops");
        return;
    }

    if (eai_accel_register(&eai_accel_cpu_ops) != EAI_OK) {
        FAIL("valid CPU registration failed");
        return;
    }

    /* eai_accel_list must guard NULL out and max <= 0 safely. */
    const eai_accel_backend_ops_t *list_buf[2];
    if (eai_accel_list(NULL, 4) != 0 ||
        eai_accel_list(list_buf, 0) != 0 ||
        eai_accel_list(list_buf, -5) != 0) {
        FAIL("eai_accel_list failed NULL or non-positive max guard");
        return;
    }

    /* Missing shutdown is optional once init & execute succeed cleanly. */
    eai_accel_reset();
    eai_accel_backend_ops_t no_shutdown = {
        .name = "cpu-min", .type = EAI_BACKEND_CPU,
        .init = dummy_accel_init, .execute = eai_accel_cpu_ops.execute,
        .shutdown = NULL
    };
    if (eai_accel_register(&no_shutdown) != EAI_OK) {
        FAIL("failed to register CPU backend without shutdown");
        return;
    }
    int64_t sh[] = {2};
    eai_tensor_t in, out;
    if (eai_tensor_create(&in, EAI_DTYPE_F32, sh, 1) != EAI_OK) {
        FAIL("input tensor create failed");
        eai_accel_reset();
        return;
    }
    if (eai_tensor_create(&out, EAI_DTYPE_F32, sh, 1) != EAI_OK) {
        eai_tensor_destroy(&in);
        FAIL("output tensor create failed");
        eai_accel_reset();
        return;
    }
    int in_idx[] = {0};
    int out_idx[] = {1};
    eai_op_t op = {
        .type = EAI_OP_RELU, .input_count = 1, .output_count = 1,
        .input_indices = in_idx, .output_indices = out_idx
    };
    /* Deliberate shallow alias of in/out; ts must not be destroyed. */
    eai_tensor_t ts[] = {in, out};
    eai_compute_graph_t bad_g = {
        .ops = &op, .op_count = 1, .tensors = NULL, .tensor_count = 2
    };
    eai_compute_graph_t ok_g = {
        .ops = &op, .op_count = 1, .tensors = ts, .tensor_count = 2
    };
    eai_status_t st_bad = eai_accel_dispatch(&bad_g);
    eai_status_t st_ok  = eai_accel_dispatch(&ok_g);
    eai_tensor_destroy(&in);
    eai_tensor_destroy(&out);
    eai_accel_reset();
    if (st_bad != EAI_ERR_INVALID || st_ok != EAI_OK) {
        FAIL("dispatch graph/shutdown handling failed");
        return;
    }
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
    test_registry_and_list_guards();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
