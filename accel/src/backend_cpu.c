// SPDX-License-Identifier: MIT
// CPU reference backend for accelerator dispatch

#include "eai/accel.h"
#include "eai/log.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <errno.h>

#define LOG_MOD "accel-cpu"

static eai_status_t cpu_init(eai_accel_backend_t *backend, const eai_kv_t *config, int config_count)
{
    (void)config; (void)config_count;
    EAI_LOG_INFO(LOG_MOD, "CPU reference backend initialized");
    return EAI_OK;
}

/* Number of input tensors the kernel for `type` reads, or 0 when this backend
 * has no kernel for it. Every kernel below writes one output. */
static int cpu_kernel_inputs(eai_op_type_t type)
{
    switch (type) {
        case EAI_OP_ATTENTION:
            return 3;
        case EAI_OP_MATMUL:
        case EAI_OP_ADD:
        case EAI_OP_MUL:
        case EAI_OP_CONV2D:
        case EAI_OP_EMBEDDING:
            return 2;
        case EAI_OP_RELU:
        case EAI_OP_SOFTMAX:
        case EAI_OP_LAYERNORM:
        case EAI_OP_RESHAPE:
        case EAI_OP_TRANSPOSE:
            return 1;
        default:
            return 0;
    }
}

static eai_dtype_t cpu_expected_input_dtype(eai_op_type_t type, int input_slot)
{
    if (type == EAI_OP_EMBEDDING && input_slot == 1)
        return EAI_DTYPE_INT32;
    return EAI_DTYPE_F32;
}

static bool cpu_can_handle(eai_accel_backend_t *backend, const eai_op_t *op)
{
    (void)backend;
    return (op != NULL) && cpu_kernel_inputs(op->type) > 0;
}

static eai_status_t cpu_prepare(eai_accel_backend_t *backend, const eai_compute_graph_t *graph)
{
    (void)backend; (void)graph;
    return EAI_OK;
}

/* ---- Kernel implementations ---- */

static void cpu_matmul_f32(const float *a, const float *b, float *c,
                           int M, int N, int K)
{
    for (int i = 0; i < M; i++) {
        for (int j = 0; j < N; j++) {
            float sum = 0.0f;
            for (int k = 0; k < K; k++) {
                sum += a[i * K + k] * b[k * N + j];
            }
            c[i * N + j] = sum;
        }
    }
}

static void cpu_relu_f32(const float *in, float *out, int n)
{
    for (int i = 0; i < n; i++) {
        out[i] = (in[i] > 0.0f) ? in[i] : 0.0f;
    }
}

static void cpu_softmax_f32(const float *in, float *out, int n)
{
    float max_val = in[0];
    for (int i = 1; i < n; i++) {
        if (in[i] > max_val) max_val = in[i];
    }

    float sum = 0.0f;
    for (int i = 0; i < n; i++) {
        out[i] = expf(in[i] - max_val);
        sum += out[i];
    }

    float inv_sum = 1.0f / sum;
    for (int i = 0; i < n; i++) {
        out[i] *= inv_sum;
    }
}

static void cpu_layernorm_f32(const float *in, float *out, int n,
                               const float *gamma, const float *beta, float eps)
{
    float mean = 0.0f;
    for (int i = 0; i < n; i++) mean += in[i];
    mean /= (float)n;

    float var = 0.0f;
    for (int i = 0; i < n; i++) {
        float d = in[i] - mean;
        var += d * d;
    }
    var /= (float)n;

    float inv_std = 1.0f / sqrtf(var + eps);
    for (int i = 0; i < n; i++) {
        float norm = (in[i] - mean) * inv_std;
        out[i] = (gamma ? gamma[i] : 1.0f) * norm + (beta ? beta[i] : 0.0f);
    }
}

static const char *cpu_find_attr(const eai_op_t *op, const char *key, bool *found)
{
    *found = false;
    if (!op || !op->attrs || op->attr_count <= 0 || !key)
        return NULL;
    for (int i = 0; i < op->attr_count; i++) {
        if (op->attrs[i].key && strcmp(op->attrs[i].key, key) == 0) {
            *found = true;
            return op->attrs[i].value;
        }
    }
    return NULL;
}

static bool cpu_parse_int_token(const char *s, int *out, const char **endp)
{
    if (!s || !((s[0] >= '0' && s[0] <= '9') || (s[0] == '-' && s[1] >= '0' && s[1] <= '9')))
        return false;
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (end == s || errno == ERANGE || v < INT_MIN || v > INT_MAX)
        return false;
    *out = (int)v;
    *endp = end;
    return true;
}

static bool cpu_parse_pair_attr(const eai_op_t *op, const char *key,
                                int def0, int def1, int min_val,
                                int *out0, int *out1)
{
    bool found = false;
    const char *val = cpu_find_attr(op, key, &found);
    if (!found) {
        *out0 = def0;
        *out1 = def1;
        return true;
    }
    if (!val)
        return false;

    const char *end = NULL;
    int v0 = 0, v1 = 0;
    if (!cpu_parse_int_token(val, &v0, &end))
        return false;
    if (*end == '\0') {
        v1 = v0;
    } else if (*end == ',') {
        const char *end2 = NULL;
        if (!cpu_parse_int_token(end + 1, &v1, &end2) || *end2 != '\0')
            return false;
    } else {
        return false;
    }

    if (v0 < min_val || v1 < min_val)
        return false;
    *out0 = v0;
    *out1 = v1;
    return true;
}

static bool cpu_parse_perm_attr(const eai_op_t *op, int ndim, int perm[EAI_TENSOR_MAX_DIMS])
{
    bool found = false;
    const char *val = cpu_find_attr(op, "perm", &found);
    if (!found) {
        for (int d = 0; d < ndim; d++)
            perm[d] = ndim - 1 - d;
        return true;
    }
    if (!val)
        return false;

    bool seen[EAI_TENSOR_MAX_DIMS] = {0};
    const char *p = val;
    for (int d = 0; d < ndim; d++) {
        const char *end = NULL;
        int axis = 0;
        if (!cpu_parse_int_token(p, &axis, &end))
            return false;
        if (axis < 0 || axis >= ndim || seen[axis])
            return false;
        seen[axis] = true;
        perm[d] = axis;
        if (d < ndim - 1) {
            if (*end != ',') return false;
            p = end + 1;
        } else {
            if (*end != '\0') return false;
        }
    }
    return true;
}

static bool cpu_parse_bool_attr(const eai_op_t *op, const char *key, bool def, bool *out)
{
    bool found = false;
    const char *val = cpu_find_attr(op, key, &found);
    if (!found) {
        *out = def;
        return true;
    }
    if (!val)
        return false;
    if (strcmp(val, "1") == 0 || strcmp(val, "true") == 0) {
        *out = true;
        return true;
    }
    if (strcmp(val, "0") == 0 || strcmp(val, "false") == 0) {
        *out = false;
        return true;
    }
    return false;
}

typedef struct {
    int  stride_h;
    int  stride_w;
    int  pad_h;
    int  pad_w;
    int  perm[EAI_TENSOR_MAX_DIMS];
    bool causal;
} cpu_op_attrs_t;

static bool cpu_parse_op_attrs(const eai_op_t *op, int in0_ndim, cpu_op_attrs_t *out)
{
    memset(out, 0, sizeof(*out));
    out->stride_h = 1;
    out->stride_w = 1;

    switch (op->type) {
        case EAI_OP_TRANSPOSE:
            return cpu_parse_perm_attr(op, in0_ndim, out->perm);
        case EAI_OP_CONV2D:
            return cpu_parse_pair_attr(op, "stride", 1, 1, 1, &out->stride_h, &out->stride_w) &&
                   cpu_parse_pair_attr(op, "padding", 0, 0, 0, &out->pad_h, &out->pad_w);
        case EAI_OP_ATTENTION:
            return cpu_parse_bool_attr(op, "causal", false, &out->causal);
        default:
            return true;
    }
}

static void cpu_conv2d_f32(const eai_tensor_t *in_t, const eai_tensor_t *w_t,
                           eai_tensor_t *out_t, int sh, int sw, int ph, int pw)
{
    const float *in = (const float *)in_t->data;
    const float *w = (const float *)w_t->data;
    float *out = (float *)out_t->data;

    int N = (int)in_t->shape[0], C_in = (int)in_t->shape[1];
    int H = (int)in_t->shape[2], W = (int)in_t->shape[3];
    int C_out = (int)w_t->shape[0];
    int KH = (int)w_t->shape[2], KW = (int)w_t->shape[3];
    int H_out = (int)out_t->shape[2], W_out = (int)out_t->shape[3];

    for (int n = 0; n < N; n++) {
        for (int co = 0; co < C_out; co++) {
            for (int oh = 0; oh < H_out; oh++) {
                int64_t h_base = (int64_t)oh * sh - ph;
                for (int ow = 0; ow < W_out; ow++) {
                    int64_t w_base = (int64_t)ow * sw - pw;
                    float acc = 0.0f;
                    for (int ci = 0; ci < C_in; ci++) {
                        for (int kh = 0; kh < KH; kh++) {
                            int64_t ih = h_base + kh;
                            if (ih < 0 || ih >= H) continue;
                            for (int kw = 0; kw < KW; kw++) {
                                int64_t iw = w_base + kw;
                                if (iw < 0 || iw >= W) continue;
                                size_t in_off = (((size_t)n * (size_t)C_in + (size_t)ci) * (size_t)H + (size_t)ih) * (size_t)W + (size_t)iw;
                                size_t w_off = (((size_t)co * (size_t)C_in + (size_t)ci) * (size_t)KH + (size_t)kh) * (size_t)KW + (size_t)kw;
                                acc += in[in_off] * w[w_off];
                            }
                        }
                    }
                    size_t out_off = (((size_t)n * (size_t)C_out + (size_t)co) * (size_t)H_out + (size_t)oh) * (size_t)W_out + (size_t)ow;
                    out[out_off] = acc;
                }
            }
        }
    }
}

static eai_status_t cpu_embedding_f32(const eai_tensor_t *table_t, const eai_tensor_t *idx_t,
                                      eai_tensor_t *out_t, int n_idx)
{
    const float *table = (const float *)table_t->data;
    const int32_t *ids = (const int32_t *)idx_t->data;
    float *out = (float *)out_t->data;
    int64_t vocab = table_t->shape[0];
    size_t dim = (size_t)table_t->shape[1];

    for (int i = 0; i < n_idx; i++) {
        int32_t id = ids[i];
        if (id < 0 || (int64_t)id >= vocab)
            return EAI_ERR_INVALID;
        memcpy(out + (size_t)i * dim, table + (size_t)id * dim, dim * sizeof(float));
    }
    return EAI_OK;
}

static void cpu_transpose_f32(const eai_tensor_t *in_t, eai_tensor_t *out_t,
                              const int perm[EAI_TENSOR_MAX_DIMS], int n_out)
{
    const float *in = (const float *)in_t->data;
    float *out = (float *)out_t->data;
    int ndim = in_t->ndim;

    size_t in_stride[EAI_TENSOR_MAX_DIMS];
    size_t s = 1;
    for (int d = ndim - 1; d >= 0; d--) {
        in_stride[d] = s;
        s *= (size_t)in_t->shape[d];
    }

    size_t perm_stride[EAI_TENSOR_MAX_DIMS];
    for (int d = 0; d < ndim; d++)
        perm_stride[d] = in_stride[perm[d]];

    int64_t coord[EAI_TENSOR_MAX_DIMS] = {0};
    for (int out_i = 0; out_i < n_out; out_i++) {
        size_t in_off = 0;
        for (int d = 0; d < ndim; d++)
            in_off += (size_t)coord[d] * perm_stride[d];
        out[out_i] = in[in_off];

        for (int d = ndim - 1; d >= 0; d--) {
            coord[d]++;
            if (coord[d] < out_t->shape[d]) break;
            coord[d] = 0;
        }
    }
}

static eai_status_t cpu_attention_f32(const eai_tensor_t *q_t, const eai_tensor_t *k_t,
                                      const eai_tensor_t *v_t, eai_tensor_t *out_t,
                                      bool causal)
{
    const float *q = (const float *)q_t->data;
    const float *k = (const float *)k_t->data;
    const float *v = (const float *)v_t->data;
    float *out = (float *)out_t->data;

    int ndim = q_t->ndim;
    int Sq = (int)q_t->shape[ndim - 2];
    int D = (int)q_t->shape[ndim - 1];
    int Skv = (int)k_t->shape[ndim - 2];
    int Dv = (int)v_t->shape[ndim - 1];

    size_t batch = 1;
    for (int d = 0; d < ndim - 2; d++)
        batch *= (size_t)q_t->shape[d];

    float stack_scores[256];
    float *scores = stack_scores;
    if (Skv > (int)(sizeof(stack_scores) / sizeof(stack_scores[0]))) {
        scores = (float *)malloc((size_t)Skv * sizeof(float));
        if (!scores)
            return EAI_ERR_NOMEM;
    }

    float scale = 1.0f / sqrtf((float)D);
    size_t q_batch_stride = (size_t)Sq * (size_t)D;
    size_t k_batch_stride = (size_t)Skv * (size_t)D;
    size_t v_batch_stride = (size_t)Skv * (size_t)Dv;
    size_t o_batch_stride = (size_t)Sq * (size_t)Dv;

    for (size_t b = 0; b < batch; b++) {
        const float *qb = q + b * q_batch_stride;
        const float *kb = k + b * k_batch_stride;
        const float *vb = v + b * v_batch_stride;
        float *ob = out + b * o_batch_stride;

        for (int qi = 0; qi < Sq; qi++) {
            const float *qr = qb + (size_t)qi * (size_t)D;
            float *orow = ob + (size_t)qi * (size_t)Dv;
            int k_limit = causal ? (((int64_t)qi + 1 < Skv) ? (qi + 1) : Skv) : Skv;

            float max_val = -INFINITY;
            for (int kj = 0; kj < k_limit; kj++) {
                const float *kr = kb + (size_t)kj * (size_t)D;
                float dot = 0.0f;
                for (int d = 0; d < D; d++)
                    dot += qr[d] * kr[d];
                float s = dot * scale;
                scores[kj] = s;
                if (kj == 0 || s > max_val)
                    max_val = s;
            }

            float sum_exp = 0.0f;
            for (int kj = 0; kj < k_limit; kj++) {
                float e = expf(scores[kj] - max_val);
                scores[kj] = e;
                sum_exp += e;
            }

            for (int d = 0; d < Dv; d++)
                orow[d] = 0.0f;
            for (int kj = 0; kj < k_limit; kj++) {
                float w = scores[kj] / sum_exp;
                const float *vr = vb + (size_t)kj * (size_t)Dv;
                for (int d = 0; d < Dv; d++)
                    orow[d] += w * vr[d];
            }
        }
    }

    if (scores != stack_scores)
        free(scores);
    return EAI_OK;
}

/* A tensor a kernel may touch: inside the graph, backed by data, expected dtype.
 * The kernels cast `data` based on the validated dtype, so any other dtype
 * would be read or written with the wrong element width. */
static eai_status_t cpu_check_tensor(const eai_compute_graph_t *graph, int index,
                                     eai_dtype_t expected_dtype)
{
    if (!graph->tensors || index < 0 || index >= graph->tensor_count)
        return EAI_ERR_INVALID;
    if (!graph->tensors[index].data)
        return EAI_ERR_INVALID;
    if (graph->tensors[index].dtype != expected_dtype)
        return EAI_ERR_UNSUPPORTED;
    return EAI_OK;
}

/* The element count a float32 kernel may walk, or an error when the shape
 * cannot be trusted to produce one.
 *
 * Every kernel below takes an `int` count and treats `data` as a flat float
 * array with no bound of its own, so each of these is a guard on an indexing
 * step that has nothing else stopping it:
 *
 *   - a non-positive dimension gives a count of zero or less; cpu_softmax_f32
 *     reads in[0] before its loop, and a negative count makes every loop
 *     bound meaningless.
 *   - a count that does not fit an `int` is truncated by the (int) cast at
 *     the call site, so a 2^32+1000 element tensor walks 1000 elements of a
 *     buffer that was never sized for either number.
 *   - `data_size` is the only record of how large the buffer behind `data`
 *     really is. A tensor whose shape claims more floats than its buffer
 *     holds is refused rather than indexed.
 */
static eai_status_t cpu_tensor_elems(const eai_tensor_t *t, int *out)
{
    if (t->ndim <= 0 || t->ndim > EAI_TENSOR_MAX_DIMS)
        return EAI_ERR_INVALID;

    int64_t n = 1;
    for (int i = 0; i < t->ndim; i++) {
        int64_t d = t->shape[i];
        if (d <= 0 || d > INT_MAX) return EAI_ERR_INVALID;
        if (n > INT_MAX / d) return EAI_ERR_INVALID;  /* no signed overflow */
        n *= d;
    }

    size_t elem_sz = eai_dtype_size(t->dtype);
    if (elem_sz == 0 || t->data_size / elem_sz < (size_t)n)
        return EAI_ERR_INVALID;

    *out = (int)n;
    return EAI_OK;
}

/* Shape agreement between the operands of one op.
 *
 * cpu_execute() takes dimensions and element counts from one operand and
 * applies them to the others without comparing them. Everything a kernel
 * assumes about its operands is checked here, before it can index anything:
 * the extents agree, and every operand is contiguous, because the kernels
 * walk `data` as a flat float array. */
/* Do the two tensors' addressable bytes intersect? data_size is each tensor's
 * own extent, which for a view is the span from its base to its last
 * addressable element. */
static bool cpu_ranges_overlap(const eai_tensor_t *x, const eai_tensor_t *y)
{
    const uint8_t *xb = (const uint8_t *)x->data;
    const uint8_t *yb = (const uint8_t *)y->data;

    if (!xb || !yb) return false;
    if (x->data_size == 0 || y->data_size == 0) return xb == yb;
    return xb < yb + y->data_size && yb < xb + x->data_size;
}

/* Whether a tensor's elements lie densely in row-major order, which is
 * what every kernel below assumes when it indexes `data` as a flat float
 * array. A view borrows its source's strides, so a view narrower than its
 * source is strided: a flat walk reads the wrong elements in-bounds.
 * A dimension of size 1 takes no step, so its stride is irrelevant;
 * every other dimension must step by exactly the product of the sizes
 * after it. Callers run cpu_tensor_elems() first, so the shapes are
 * positive and the element count fits an int, and the running product
 * below cannot overflow. */
static bool cpu_tensor_is_contiguous(const eai_tensor_t *t)
{
    int64_t expect = 1;
    for (int i = t->ndim - 1; i >= 0; i--) {
        if (t->shape[i] != 1 && t->strides[i] != expect)
            return false;
        expect *= t->shape[i];
    }
    return true;
}

static eai_status_t cpu_check_op_shapes(const eai_compute_graph_t *graph,
                                        const eai_op_t *op)
{
    const eai_tensor_t *in0 = &graph->tensors[op->input_indices[0]];
    const eai_tensor_t *out = &graph->tensors[op->output_indices[0]];
    int n_in0 = 0, n_out = 0, n_b = 0;
    eai_status_t st;

    if ((st = cpu_tensor_elems(in0, &n_in0)) != EAI_OK) return st;
    if ((st = cpu_tensor_elems(out, &n_out)) != EAI_OK) return st;

    /* Every kernel below indexes `data` as a flat float array. A strided
     * view passes the extent checks above (its span covers its elements)
     * but a flat walk reads the wrong ones in-bounds, so refuse it here,
     * at op entry, until the kernels learn strides. Silent wrong data is
     * worse than an error. */
    if (!cpu_tensor_is_contiguous(in0) || !cpu_tensor_is_contiguous(out))
        return EAI_ERR_INVALID;

    switch (op->type) {
        case EAI_OP_MATMUL: {
            const eai_tensor_t *b = &graph->tensors[op->input_indices[1]];
            if ((st = cpu_tensor_elems(b, &n_b)) != EAI_OK) return st;
            if (!cpu_tensor_is_contiguous(b)) return EAI_ERR_INVALID;

            /* cpu_matmul_f32 reads M and K from a and N from b, then indexes
             * a[i*K+k], b[k*N+j] and c[i*N+j]. Nothing else relates the three
             * shapes, so K must be shared and the output must be exactly the
             * [M, N] the kernel is about to write. */
            if (in0->ndim != 2 || b->ndim != 2 || out->ndim != 2)
                return EAI_ERR_INVALID;
            if (in0->shape[1] != b->shape[0])
                return EAI_ERR_INVALID;
            if (out->shape[0] != in0->shape[0] || out->shape[1] != b->shape[1])
                return EAI_ERR_INVALID;

            /* The kernel writes c[i*N+j] while still reading a and b, so an
             * output that shares storage with an input silently returns a
             * wrong answer. Compare the byte ranges rather than the base
             * pointers: two views of one source can overlap while starting at
             * different addresses, and equal pointers are only the special
             * case where the overlap begins at offset zero. Disjoint views of
             * the same source stay legal. */
            if (cpu_ranges_overlap(out, in0) || cpu_ranges_overlap(out, b))
                return EAI_ERR_INVALID;
            return EAI_OK;
        }
        case EAI_OP_ADD:
        case EAI_OP_MUL: {
            const eai_tensor_t *b = &graph->tensors[op->input_indices[1]];
            if ((st = cpu_tensor_elems(b, &n_b)) != EAI_OK) return st;
            if (!cpu_tensor_is_contiguous(b)) return EAI_ERR_INVALID;
            /* The loop runs numel(a) times and indexes all three buffers. */
            if (n_b != n_in0 || n_out != n_in0) return EAI_ERR_INVALID;
            return EAI_OK;
        }
        case EAI_OP_RELU:
        case EAI_OP_SOFTMAX:
        case EAI_OP_LAYERNORM:
            /* numel(in) drives both the reads of `in` and the writes of
             * `out`; these kernels are safe to run in place. */
            if (n_out != n_in0) return EAI_ERR_INVALID;
            return EAI_OK;
        case EAI_OP_RESHAPE:
            if (n_out != n_in0) return EAI_ERR_INVALID;
            if (out->data != in0->data && cpu_ranges_overlap(out, in0))
                return EAI_ERR_INVALID;
            return EAI_OK;
        case EAI_OP_TRANSPOSE: {
            cpu_op_attrs_t attrs;
            if (!cpu_parse_op_attrs(op, in0->ndim, &attrs))
                return EAI_ERR_INVALID;
            if (out->ndim != in0->ndim)
                return EAI_ERR_INVALID;
            for (int d = 0; d < in0->ndim; d++) {
                if (out->shape[d] != in0->shape[attrs.perm[d]])
                    return EAI_ERR_INVALID;
            }
            if (cpu_ranges_overlap(out, in0))
                return EAI_ERR_INVALID;
            return EAI_OK;
        }
        case EAI_OP_EMBEDDING: {
            const eai_tensor_t *idx = &graph->tensors[op->input_indices[1]];
            if ((st = cpu_tensor_elems(idx, &n_b)) != EAI_OK) return st;
            if (!cpu_tensor_is_contiguous(idx)) return EAI_ERR_INVALID;
            if (in0->ndim != 2) return EAI_ERR_INVALID;
            if (idx->ndim > EAI_TENSOR_MAX_DIMS - 1) return EAI_ERR_INVALID;
            if (out->ndim != idx->ndim + 1) return EAI_ERR_INVALID;
            for (int d = 0; d < idx->ndim; d++) {
                if (out->shape[d] != idx->shape[d])
                    return EAI_ERR_INVALID;
            }
            if (out->shape[idx->ndim] != in0->shape[1])
                return EAI_ERR_INVALID;

            const int32_t *ids = (const int32_t *)idx->data;
            int64_t vocab = in0->shape[0];
            for (int i = 0; i < n_b; i++) {
                if (ids[i] < 0 || (int64_t)ids[i] >= vocab)
                    return EAI_ERR_INVALID;
            }
            if (cpu_ranges_overlap(out, in0) || cpu_ranges_overlap(out, idx))
                return EAI_ERR_INVALID;
            return EAI_OK;
        }
        case EAI_OP_CONV2D: {
            const eai_tensor_t *w = &graph->tensors[op->input_indices[1]];
            if ((st = cpu_tensor_elems(w, &n_b)) != EAI_OK) return st;
            if (!cpu_tensor_is_contiguous(w)) return EAI_ERR_INVALID;
            if (in0->ndim != 4 || w->ndim != 4 || out->ndim != 4)
                return EAI_ERR_INVALID;
            if (w->shape[1] != in0->shape[1] ||
                out->shape[0] != in0->shape[0] ||
                out->shape[1] != w->shape[0])
                return EAI_ERR_INVALID;

            cpu_op_attrs_t attrs;
            if (!cpu_parse_op_attrs(op, in0->ndim, &attrs))
                return EAI_ERR_INVALID;

            int64_t h_padded = in0->shape[2] + 2 * (int64_t)attrs.pad_h;
            int64_t w_padded = in0->shape[3] + 2 * (int64_t)attrs.pad_w;
            if (h_padded < w->shape[2] || w_padded < w->shape[3])
                return EAI_ERR_INVALID;

            int64_t exp_h = (h_padded - w->shape[2]) / attrs.stride_h + 1;
            int64_t exp_w = (w_padded - w->shape[3]) / attrs.stride_w + 1;
            if (out->shape[2] != exp_h || out->shape[3] != exp_w)
                return EAI_ERR_INVALID;
            if (cpu_ranges_overlap(out, in0) || cpu_ranges_overlap(out, w))
                return EAI_ERR_INVALID;
            return EAI_OK;
        }
        case EAI_OP_ATTENTION: {
            const eai_tensor_t *k = &graph->tensors[op->input_indices[1]];
            const eai_tensor_t *v = &graph->tensors[op->input_indices[2]];
            if ((st = cpu_tensor_elems(k, &n_b)) != EAI_OK) return st;
            if ((st = cpu_tensor_elems(v, &n_b)) != EAI_OK) return st;
            if (!cpu_tensor_is_contiguous(k) || !cpu_tensor_is_contiguous(v))
                return EAI_ERR_INVALID;
            if (in0->ndim < 2 || k->ndim != in0->ndim ||
                v->ndim != in0->ndim || out->ndim != in0->ndim)
                return EAI_ERR_INVALID;
            for (int d = 0; d < in0->ndim - 2; d++) {
                if (k->shape[d] != in0->shape[d] ||
                    v->shape[d] != in0->shape[d] ||
                    out->shape[d] != in0->shape[d])
                    return EAI_ERR_INVALID;
            }
            int sq_ax = in0->ndim - 2;
            int d_ax = in0->ndim - 1;
            if (k->shape[d_ax] != in0->shape[d_ax] ||
                v->shape[sq_ax] != k->shape[sq_ax] ||
                out->shape[sq_ax] != in0->shape[sq_ax] ||
                out->shape[d_ax] != v->shape[d_ax])
                return EAI_ERR_INVALID;
            cpu_op_attrs_t attrs;
            if (!cpu_parse_op_attrs(op, in0->ndim, &attrs))
                return EAI_ERR_INVALID;
            if (cpu_ranges_overlap(out, in0) ||
                cpu_ranges_overlap(out, k) ||
                cpu_ranges_overlap(out, v))
                return EAI_ERR_INVALID;
            return EAI_OK;
        }
        default:
            /* Not reachable: cpu_kernel_inputs() already refused it. */
            return EAI_ERR_UNSUPPORTED;
    }
}

/* Check the whole graph for structural, metadata, and initial-content errors
 * before any kernel runs. Graph refusal is atomic for structural/metadata
 * violations (and static index checks); runtime checks inside kernels
 * (dynamic embedding index mutations or attention scratch OOM) still fail
 * safely when reached. */
static eai_status_t cpu_check_graph(const eai_compute_graph_t *graph)
{
    for (int i = 0; i < graph->op_count; i++) {
        const eai_op_t *op = &graph->ops[i];
        int inputs = cpu_kernel_inputs(op->type);

        if (inputs == 0) {
            EAI_LOG_WARN(LOG_MOD, "no CPU kernel for op type: %d", op->type);
            return EAI_ERR_UNSUPPORTED;
        }
        if (op->input_count < inputs || op->output_count < 1 ||
            !op->input_indices || !op->output_indices ||
            op->attr_count < 0 || (op->attr_count > 0 && !op->attrs))
            return EAI_ERR_INVALID;

        for (int j = 0; j < inputs; j++) {
            eai_status_t st = cpu_check_tensor(
                graph, op->input_indices[j],
                cpu_expected_input_dtype(op->type, j));
            if (st != EAI_OK) return st;
        }
        eai_status_t st = cpu_check_tensor(graph, op->output_indices[0], EAI_DTYPE_F32);
        if (st != EAI_OK) return st;

        /* Only now that every index is known to be in range and every tensor
         * known to be float32 with a buffer can the shapes be compared. */
        st = cpu_check_op_shapes(graph, op);
        if (st != EAI_OK) return st;
    }
    return EAI_OK;
}

static eai_status_t cpu_execute(eai_accel_backend_t *backend, const eai_compute_graph_t *graph)
{
    if (!graph || !graph->ops) return EAI_ERR_INVALID;
    (void)backend;

    eai_status_t check = cpu_check_graph(graph);
    if (check != EAI_OK) return check;

    for (int i = 0; i < graph->op_count; i++) {
        const eai_op_t *op = &graph->ops[i];

        switch (op->type) {
            case EAI_OP_MATMUL: {
                if (op->input_count < 2 || op->output_count < 1) return EAI_ERR_INVALID;
                eai_tensor_t *a = &graph->tensors[op->input_indices[0]];
                eai_tensor_t *b = &graph->tensors[op->input_indices[1]];
                eai_tensor_t *c = &graph->tensors[op->output_indices[0]];
                int M = (int)a->shape[0], K = (int)a->shape[1], N = (int)b->shape[1];
                cpu_matmul_f32((float *)a->data, (float *)b->data, (float *)c->data, M, N, K);
                break;
            }
            case EAI_OP_RELU: {
                if (op->input_count < 1 || op->output_count < 1) return EAI_ERR_INVALID;
                eai_tensor_t *in = &graph->tensors[op->input_indices[0]];
                eai_tensor_t *out = &graph->tensors[op->output_indices[0]];
                cpu_relu_f32((float *)in->data, (float *)out->data, (int)eai_tensor_numel(in));
                break;
            }
            case EAI_OP_SOFTMAX: {
                if (op->input_count < 1 || op->output_count < 1) return EAI_ERR_INVALID;
                eai_tensor_t *in = &graph->tensors[op->input_indices[0]];
                eai_tensor_t *out = &graph->tensors[op->output_indices[0]];
                cpu_softmax_f32((float *)in->data, (float *)out->data, (int)eai_tensor_numel(in));
                break;
            }
            case EAI_OP_LAYERNORM: {
                if (op->input_count < 1 || op->output_count < 1) return EAI_ERR_INVALID;
                eai_tensor_t *in = &graph->tensors[op->input_indices[0]];
                eai_tensor_t *out = &graph->tensors[op->output_indices[0]];
                cpu_layernorm_f32((float *)in->data, (float *)out->data,
                                  (int)eai_tensor_numel(in), NULL, NULL, 1e-5f);
                break;
            }
            case EAI_OP_ADD: {
                if (op->input_count < 2 || op->output_count < 1) return EAI_ERR_INVALID;
                eai_tensor_t *a = &graph->tensors[op->input_indices[0]];
                eai_tensor_t *b = &graph->tensors[op->input_indices[1]];
                eai_tensor_t *c = &graph->tensors[op->output_indices[0]];
                int n = (int)eai_tensor_numel(a);
                float *fa = (float *)a->data, *fb = (float *)b->data, *fc = (float *)c->data;
                for (int j = 0; j < n; j++) fc[j] = fa[j] + fb[j];
                break;
            }
            case EAI_OP_MUL: {
                if (op->input_count < 2 || op->output_count < 1) return EAI_ERR_INVALID;
                eai_tensor_t *a = &graph->tensors[op->input_indices[0]];
                eai_tensor_t *b = &graph->tensors[op->input_indices[1]];
                eai_tensor_t *c = &graph->tensors[op->output_indices[0]];
                int n = (int)eai_tensor_numel(a);
                float *fa = (float *)a->data, *fb = (float *)b->data, *fc = (float *)c->data;
                for (int j = 0; j < n; j++) fc[j] = fa[j] * fb[j];
                break;
            }
            case EAI_OP_RESHAPE: {
                eai_tensor_t *in = &graph->tensors[op->input_indices[0]];
                eai_tensor_t *out = &graph->tensors[op->output_indices[0]];
                if (out->data != in->data) {
                    int n = (int)eai_tensor_numel(in);
                    memcpy(out->data, in->data, (size_t)n * sizeof(float));
                }
                break;
            }
            case EAI_OP_TRANSPOSE: {
                eai_tensor_t *in = &graph->tensors[op->input_indices[0]];
                eai_tensor_t *out = &graph->tensors[op->output_indices[0]];
                cpu_op_attrs_t attrs;
                if (!cpu_parse_op_attrs(op, in->ndim, &attrs))
                    return EAI_ERR_INVALID;
                cpu_transpose_f32(in, out, attrs.perm, (int)eai_tensor_numel(out));
                break;
            }
            case EAI_OP_EMBEDDING: {
                eai_tensor_t *table = &graph->tensors[op->input_indices[0]];
                eai_tensor_t *idx = &graph->tensors[op->input_indices[1]];
                eai_tensor_t *out = &graph->tensors[op->output_indices[0]];
                eai_status_t st = cpu_embedding_f32(table, idx, out, (int)eai_tensor_numel(idx));
                if (st != EAI_OK) return st;
                break;
            }
            case EAI_OP_CONV2D: {
                eai_tensor_t *in = &graph->tensors[op->input_indices[0]];
                eai_tensor_t *w = &graph->tensors[op->input_indices[1]];
                eai_tensor_t *out = &graph->tensors[op->output_indices[0]];
                cpu_op_attrs_t attrs;
                if (!cpu_parse_op_attrs(op, in->ndim, &attrs))
                    return EAI_ERR_INVALID;
                cpu_conv2d_f32(in, w, out, attrs.stride_h, attrs.stride_w,
                               attrs.pad_h, attrs.pad_w);
                break;
            }
            case EAI_OP_ATTENTION: {
                eai_tensor_t *q = &graph->tensors[op->input_indices[0]];
                eai_tensor_t *k = &graph->tensors[op->input_indices[1]];
                eai_tensor_t *v = &graph->tensors[op->input_indices[2]];
                eai_tensor_t *out = &graph->tensors[op->output_indices[0]];
                cpu_op_attrs_t attrs;
                if (!cpu_parse_op_attrs(op, q->ndim, &attrs))
                    return EAI_ERR_INVALID;
                eai_status_t st = cpu_attention_f32(q, k, v, out, attrs.causal);
                if (st != EAI_OK) return st;
                break;
            }
            default:
                /* Not reachable: cpu_check_graph() refused the graph. */
                return EAI_ERR_UNSUPPORTED;
        }
    }

    return EAI_OK;
}

static eai_status_t cpu_get_info(eai_accel_backend_t *backend, eai_accel_backend_info_t *info)
{
    (void)backend;
    if (!info) return EAI_ERR_INVALID;
    strncpy(info->name, "CPU Reference", sizeof(info->name) - 1);
    info->type = EAI_BACKEND_CPU;
    info->memory_bytes = 0;
    info->compute_units = 1;
    return EAI_OK;
}

static void cpu_shutdown(eai_accel_backend_t *backend)
{
    (void)backend;
    EAI_LOG_INFO(LOG_MOD, "CPU reference backend shut down");
}

const eai_accel_backend_ops_t eai_accel_cpu_ops = {
    .name       = "cpu",
    .type       = EAI_BACKEND_CPU,
    .init       = cpu_init,
    .can_handle = cpu_can_handle,
    .prepare    = cpu_prepare,
    .execute    = cpu_execute,
    .get_info   = cpu_get_info,
    .shutdown   = cpu_shutdown,
};
