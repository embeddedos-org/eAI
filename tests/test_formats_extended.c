// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Extended format tests — covers numeric KV types, tensor info, format_load,
// ONNX with multiple fields, and more GGUF edge cases

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "eai/gguf.h"
#include "eai/onnx.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* format_registry.c externs */
typedef enum { EAI_FORMAT_UNKNOWN = 0, EAI_FORMAT_GGUF = 1, EAI_FORMAT_ONNX = 2 } eai_format_t;
extern eai_format_t eai_format_detect(const char *path);
extern eai_status_t eai_format_load(const char *path, void *ctx, eai_format_t *out_format);

/* Helper: write a GGUF string to file (uint64_t len + bytes) */
static void write_gguf_string(FILE *fp, const char *str)
{
    uint64_t len = strlen(str);
    fwrite(&len, 8, 1, fp);
    fwrite(str, 1, (size_t)len, fp);
}

/* ========== GGUF: numeric KV types ========== */

static const char *create_gguf_with_int_kv(void)
{
    static const char *path = "test_gguf_int_kv.gguf";
    FILE *fp = fopen(path, "wb");
    if (!fp) return NULL;

    uint32_t magic = 0x46554747;
    uint32_t version = 3;
    uint64_t n_tensors = 0;
    uint64_t n_kv = 2;
    fwrite(&magic, 4, 1, fp);
    fwrite(&version, 4, 1, fp);
    fwrite(&n_tensors, 8, 1, fp);
    fwrite(&n_kv, 8, 1, fp);

    /* KV 1: INT32 key */
    write_gguf_string(fp, "model.layers");
    uint32_t type_i32 = 5; /* GGUF_TYPE_INT32 */
    fwrite(&type_i32, 4, 1, fp);
    int32_t layers = 32;
    fwrite(&layers, 4, 1, fp);

    /* KV 2: UINT32 key */
    write_gguf_string(fp, "model.vocab_size");
    uint32_t type_u32 = 4; /* GGUF_TYPE_UINT32 */
    fwrite(&type_u32, 4, 1, fp);
    uint32_t vocab = 32000;
    fwrite(&vocab, 4, 1, fp);

    fclose(fp);
    return path;
}

static void test_gguf_get_int_i32(void)
{
    TEST(gguf_get_int_i32);
    const char *path = create_gguf_with_int_kv();
    if (!path) { FAIL("cannot create GGUF"); return; }

    gguf_context_t ctx;
    eai_status_t st = eai_gguf_load(path, &ctx);
    if (st != EAI_OK) { FAIL("load failed"); return; }

    int val = eai_gguf_get_int(&ctx, "model.layers", -1);
    if (val != 32) {
        char msg[64];
        snprintf(msg, sizeof(msg), "expected 32, got %d", val);
        FAIL(msg);
        eai_gguf_free(&ctx);
        return;
    }
    eai_gguf_free(&ctx);
    PASS();
}

static void test_gguf_get_int_u32(void)
{
    TEST(gguf_get_int_u32);
    const char *path = create_gguf_with_int_kv();
    if (!path) { FAIL("cannot create GGUF"); return; }

    gguf_context_t ctx;
    eai_gguf_load(path, &ctx);

    int val = eai_gguf_get_int(&ctx, "model.vocab_size", -1);
    if (val != 32000) {
        char msg[64];
        snprintf(msg, sizeof(msg), "expected 32000, got %d", val);
        FAIL(msg);
        eai_gguf_free(&ctx);
        return;
    }
    eai_gguf_free(&ctx);
    PASS();
}

static void test_gguf_get_int_wrong_type(void)
{
    TEST(gguf_get_int_wrong_type);
    /* Load the original string-based GGUF — key is type STRING */
    static const char *path = "test_gguf_str_tmp.gguf";
    FILE *fp = fopen(path, "wb");
    if (!fp) { FAIL("create failed"); return; }

    uint32_t magic = 0x46554747;
    uint32_t version = 3;
    uint64_t n_tensors = 0, n_kv = 1;
    fwrite(&magic, 4, 1, fp);
    fwrite(&version, 4, 1, fp);
    fwrite(&n_tensors, 8, 1, fp);
    fwrite(&n_kv, 8, 1, fp);
    write_gguf_string(fp, "some.string_key");
    uint32_t type_str = 8;
    fwrite(&type_str, 4, 1, fp);
    write_gguf_string(fp, "hello");
    fclose(fp);

    gguf_context_t ctx;
    eai_gguf_load(path, &ctx);

    /* Asking get_int for a STRING key should return default */
    int val = eai_gguf_get_int(&ctx, "some.string_key", 42);
    if (val != 42) { FAIL("should return default for STRING type"); eai_gguf_free(&ctx); return; }

    eai_gguf_free(&ctx);
    remove(path);
    PASS();
}

static void test_gguf_get_int_u16_i16(void)
{
    TEST(gguf_get_int_u16_i16);
    static const char *path = "test_gguf_16bit_kv.gguf";
    FILE *fp = fopen(path, "wb");
    if (!fp) { FAIL("create failed"); return; }

    uint32_t magic = 0x46554747;
    uint32_t version = 3;
    uint64_t n_tensors = 0, n_kv = 4;
    fwrite(&magic, 4, 1, fp);
    fwrite(&version, 4, 1, fp);
    fwrite(&n_tensors, 8, 1, fp);
    fwrite(&n_kv, 8, 1, fp);

    /* KV 1: UINT16 key */
    write_gguf_string(fp, "model.u16_param");
    uint32_t type_u16 = GGUF_TYPE_UINT16;
    fwrite(&type_u16, 4, 1, fp);
    uint16_t u16_val = 4096;
    fwrite(&u16_val, 2, 1, fp);

    /* KV 2: INT16 key */
    write_gguf_string(fp, "model.i16_param");
    uint32_t type_i16 = GGUF_TYPE_INT16;
    fwrite(&type_i16, 4, 1, fp);
    int16_t i16_val = -512;
    fwrite(&i16_val, 2, 1, fp);

    /* KV 3: ARRAY of UINT16 (verifies stream offset stays aligned) */
    write_gguf_string(fp, "model.u16_arr");
    uint32_t type_arr = GGUF_TYPE_ARRAY;
    uint64_t arr_count = 2;
    fwrite(&type_arr, 4, 1, fp);
    fwrite(&type_u16, 4, 1, fp);
    fwrite(&arr_count, 8, 1, fp);
    uint16_t arr_vals[2] = { 10, 20 };
    fwrite(arr_vals, 2, 2, fp);

    /* KV 4: trailing STRING key (fails if earlier 16-bit KVs misaligned fp) */
    write_gguf_string(fp, "model.trailing");
    uint32_t type_str = GGUF_TYPE_STRING;
    fwrite(&type_str, 4, 1, fp);
    write_gguf_string(fp, "aligned");
    fclose(fp);

    gguf_context_t ctx;
    eai_status_t st = eai_gguf_load(path, &ctx);
    if (st != EAI_OK) { FAIL("load failed"); remove(path); return; }

    if (eai_gguf_get_int(&ctx, "model.u16_param", -1) != 4096) {
        FAIL("expected 4096 for UINT16 key");
        eai_gguf_free(&ctx);
        remove(path);
        return;
    }
    if (eai_gguf_get_int(&ctx, "model.i16_param", 0) != -512) {
        FAIL("expected -512 for INT16 key");
        eai_gguf_free(&ctx);
        remove(path);
        return;
    }
    const char *trailing = eai_gguf_get_str(&ctx, "model.trailing");
    if (!trailing || strcmp(trailing, "aligned") != 0) {
        FAIL("stream misaligned after 16-bit KVs");
        eai_gguf_free(&ctx);
        remove(path);
        return;
    }

    eai_gguf_free(&ctx);
    remove(path);
    PASS();
}

/* ========== GGUF: tensor info + data ========== */

static const char *create_gguf_with_tensor(void)
{
    static const char *path = "test_gguf_tensor.gguf";
    FILE *fp = fopen(path, "wb");
    if (!fp) return NULL;

    uint32_t magic = 0x46554747;
    uint32_t version = 3;
    uint64_t n_tensors = 1;
    uint64_t n_kv = 0;
    fwrite(&magic, 4, 1, fp);
    fwrite(&version, 4, 1, fp);
    fwrite(&n_tensors, 8, 1, fp);
    fwrite(&n_kv, 8, 1, fp);

    /* Tensor info: name, ndim, shape[], dtype, offset */
    write_gguf_string(fp, "weight.0");
    uint32_t ndim = 2;
    fwrite(&ndim, 4, 1, fp);
    uint64_t shape0 = 4, shape1 = 3;
    fwrite(&shape0, 8, 1, fp);
    fwrite(&shape1, 8, 1, fp);
    uint32_t dtype = 0; /* F32 in GGML = 0 */
    fwrite(&dtype, 4, 1, fp);
    uint64_t offset = 0;
    fwrite(&offset, 8, 1, fp);

    /* Align to 32 bytes */
    long pos = ftell(fp);
    long aligned = (pos + 31) & ~31L;
    for (long i = pos; i < aligned; i++) {
        uint8_t zero = 0;
        fwrite(&zero, 1, 1, fp);
    }

    /* Tensor data: 4x3 = 12 floats */
    for (int i = 0; i < 12; i++) {
        float val = (float)(i + 1);
        fwrite(&val, 4, 1, fp);
    }

    fclose(fp);
    return path;
}

static void test_gguf_load_with_tensor(void)
{
    TEST(gguf_load_with_tensor);
    const char *path = create_gguf_with_tensor();
    if (!path) { FAIL("cannot create GGUF with tensor"); return; }

    gguf_context_t ctx;
    eai_status_t st = eai_gguf_load(path, &ctx);
    if (st != EAI_OK) { FAIL("load failed"); return; }

    if (ctx.n_tensors != 1) { FAIL("n_tensors != 1"); eai_gguf_free(&ctx); return; }
    if (!ctx.tensors) { FAIL("tensors array is NULL"); eai_gguf_free(&ctx); return; }
    if (!ctx.tensors[0].name) { FAIL("tensor name is NULL"); eai_gguf_free(&ctx); return; }
    if (strcmp(ctx.tensors[0].name, "weight.0") != 0) { FAIL("wrong tensor name"); eai_gguf_free(&ctx); return; }
    if (ctx.tensors[0].ndim != 2) { FAIL("ndim != 2"); eai_gguf_free(&ctx); return; }
    if (ctx.tensors[0].shape[0] != 4) { FAIL("shape[0] != 4"); eai_gguf_free(&ctx); return; }
    if (ctx.tensors[0].shape[1] != 3) { FAIL("shape[1] != 3"); eai_gguf_free(&ctx); return; }

    eai_gguf_free(&ctx);
    PASS();
}

static void test_gguf_get_tensor_by_name(void)
{
    TEST(gguf_get_tensor_by_name);
    const char *path = create_gguf_with_tensor();
    if (!path) { FAIL("cannot create GGUF"); return; }

    gguf_context_t ctx;
    eai_gguf_load(path, &ctx);

    eai_tensor_t tensor;
    eai_status_t st = eai_gguf_get_tensor(&ctx, "weight.0", &tensor);
    if (st != EAI_OK) { FAIL("get_tensor failed"); eai_gguf_free(&ctx); return; }
    if (tensor.ndim != 2) { FAIL("ndim != 2"); eai_gguf_free(&ctx); return; }
    if (tensor.shape[0] != 4) { FAIL("shape[0] != 4"); eai_gguf_free(&ctx); return; }
    if (tensor.shape[1] != 3) { FAIL("shape[1] != 3"); eai_gguf_free(&ctx); return; }
    if (!tensor.data) { FAIL("data is NULL"); eai_gguf_free(&ctx); return; }
    if (tensor.owns_data) { FAIL("should not own data (view into GGUF)"); eai_gguf_free(&ctx); return; }

    /* Verify data content: first float should be 1.0 */
    float *fdata = (float *)tensor.data;
    if (fabsf(fdata[0] - 1.0f) > 0.01f) {
        char msg[64];
        snprintf(msg, sizeof(msg), "data[0] = %f, expected 1.0", fdata[0]);
        FAIL(msg);
        eai_gguf_free(&ctx);
        return;
    }

    eai_gguf_free(&ctx);
    PASS();
}

static void test_gguf_get_tensor_data_values(void)
{
    TEST(gguf_get_tensor_data_values);
    const char *path = create_gguf_with_tensor();
    if (!path) { FAIL("cannot create GGUF"); return; }

    gguf_context_t ctx;
    eai_gguf_load(path, &ctx);

    eai_tensor_t tensor;
    eai_gguf_get_tensor(&ctx, "weight.0", &tensor);

    float *fdata = (float *)tensor.data;
    /* We wrote 1.0, 2.0, ..., 12.0 */
    for (int i = 0; i < 12; i++) {
        float expected = (float)(i + 1);
        if (fabsf(fdata[i] - expected) > 0.01f) {
            char msg[64];
            snprintf(msg, sizeof(msg), "data[%d] = %f, expected %f", i, fdata[i], expected);
            FAIL(msg);
            eai_gguf_free(&ctx);
            return;
        }
    }

    eai_gguf_free(&ctx);
    PASS();
}

static void test_gguf_reject_tensor_ndim_overflow(void)
{
    TEST(gguf_reject_tensor_ndim_overflow);
    const char *path = "test_gguf_bad_ndim.gguf";
    FILE *fp = fopen(path, "wb");
    if (!fp) { FAIL("cannot create file"); return; }

    uint32_t magic = 0x46554747;
    uint32_t version = 3;
    uint64_t n_tensors = 1;
    uint64_t n_kv = 0;
    fwrite(&magic, 4, 1, fp);
    fwrite(&version, 4, 1, fp);
    fwrite(&n_tensors, 8, 1, fp);
    fwrite(&n_kv, 8, 1, fp);

    write_gguf_string(fp, "bad.tensor");
    uint32_t ndim = EAI_TENSOR_MAX_DIMS + 4; /* 12 > 8 */
    fwrite(&ndim, 4, 1, fp);
    for (uint32_t d = 0; d < ndim; d++) {
        uint64_t dim = 2;
        fwrite(&dim, 8, 1, fp);
    }
    uint32_t dtype = 0;
    uint64_t offset = 0;
    fwrite(&dtype, 4, 1, fp);
    fwrite(&offset, 8, 1, fp);
    fclose(fp);

    gguf_context_t ctx;
    eai_status_t st = eai_gguf_load(path, &ctx);
    remove(path);
    if (st != EAI_ERR_FORMAT) {
        eai_gguf_free(&ctx);
        FAIL("expected EAI_ERR_FORMAT for ndim > EAI_TENSOR_MAX_DIMS");
        return;
    }
    PASS();
}

/* ========== GGUF: multiple KV types in single file ========== */

static const char *create_gguf_multi_kv(void)
{
    static const char *path = "test_gguf_multi_kv.gguf";
    FILE *fp = fopen(path, "wb");
    if (!fp) return NULL;

    uint32_t magic = 0x46554747;
    uint32_t version = 3;
    uint64_t n_tensors = 0;
    uint64_t n_kv = 3;
    fwrite(&magic, 4, 1, fp);
    fwrite(&version, 4, 1, fp);
    fwrite(&n_tensors, 8, 1, fp);
    fwrite(&n_kv, 8, 1, fp);

    /* KV 1: FLOAT32 */
    write_gguf_string(fp, "training.lr");
    uint32_t type_f32 = 6; /* GGUF_TYPE_FLOAT32 */
    fwrite(&type_f32, 4, 1, fp);
    float lr = 0.001f;
    fwrite(&lr, 4, 1, fp);

    /* KV 2: BOOL */
    write_gguf_string(fp, "model.is_finetuned");
    uint32_t type_bool = 7; /* GGUF_TYPE_BOOL */
    fwrite(&type_bool, 4, 1, fp);
    uint8_t is_ft = 1;
    fwrite(&is_ft, 1, 1, fp);

    /* KV 3: STRING */
    write_gguf_string(fp, "model.name");
    uint32_t type_str = 8;
    fwrite(&type_str, 4, 1, fp);
    write_gguf_string(fp, "test-model");

    fclose(fp);
    return path;
}

static void test_gguf_multi_kv_types(void)
{
    TEST(gguf_multi_kv_types);
    const char *path = create_gguf_multi_kv();
    if (!path) { FAIL("create failed"); return; }

    gguf_context_t ctx;
    eai_status_t st = eai_gguf_load(path, &ctx);
    if (st != EAI_OK) { FAIL("load failed"); return; }
    if (ctx.n_kv != 3) { FAIL("n_kv != 3"); eai_gguf_free(&ctx); return; }

    /* Read string KV */
    const char *name = eai_gguf_get_str(&ctx, "model.name");
    if (!name || strcmp(name, "test-model") != 0) { FAIL("string KV mismatch"); eai_gguf_free(&ctx); return; }

    /* INT for float type should return default */
    int int_val = eai_gguf_get_int(&ctx, "training.lr", -1);
    if (int_val != -1) { FAIL("float key should return default for get_int"); eai_gguf_free(&ctx); return; }

    eai_gguf_free(&ctx);
    PASS();
}

/* ========== ONNX: richer protobuf ========== */

/* Create a fixture nobody else can be holding, and hand back the open file.
 * The candidate name is <tag>.<time>.<counter>.tmp, but the name alone is not
 * the guarantee: two processes can produce the same timestamp and counter, so
 * probing with "rb" first and opening with "wb" after would be a TOCTOU race
 * and could truncate a fixture another process was about to load. The reserve
 * is therefore the create itself -- "wbx" is C11 exclusive-create and fails if
 * the file already exists, so exactly one process can win a given name. The
 * caller writes through the returned handle and never reopens the path.
 * Supported by glibc (long predates C11) and by MSVC. */
static FILE *create_unique_fixture(const char *tag, char *out, size_t outsz)
{
    static unsigned counter = 0;
    for (int attempt = 0; attempt < 1000; attempt++) {
        snprintf(out, outsz, "%s.%llu.%u.tmp", tag,
                 (unsigned long long)time(NULL), counter++);
        FILE *fp = fopen(out, "wbx");
        if (fp) return fp; /* we created it, so it is ours to remove */
    }
    return NULL;
}


static const char *create_onnx_multi_field(void)
{
    static char path[256];
    FILE *fp = create_unique_fixture("test_onnx_multi", path, sizeof(path));
    if (!fp) return NULL;

    /* Field 1 (ir_version) = 8: tag = (1<<3)|0 = 0x08, value = 8 */
    uint8_t f1[] = { 0x08, 0x08 };
    fwrite(f1, 1, sizeof(f1), fp);

    /* Field 2 (opset_import) — LEN-prefixed, tag = (8<<3)|2 = 0x42 */
    /* Just a dummy 2-byte nested message */
    uint8_t f8[] = { 0x42, 0x02, 0x08, 0x0D }; /* nested: field1=varint(13) */
    fwrite(f8, 1, sizeof(f8), fp);

    /* Field 7 (graph) — LEN-prefixed, tag = (7<<3)|2 = 0x3A;
     * nested field 2 (GraphProto.name) = string("g1"), tag = (2<<3)|2 = 0x12. */
    uint8_t f7[] = { 0x3A, 0x04, 0x12, 0x02, 0x67, 0x31 };
    fwrite(f7, 1, sizeof(f7), fp);

    fclose(fp);
    return path;
}

static void test_onnx_multi_field(void)
{
    TEST(onnx_multi_field);
    const char *path = create_onnx_multi_field();
    if (!path) { FAIL("create failed"); return; }

    onnx_context_t ctx;
    eai_status_t st = eai_onnx_load(path, &ctx);
    /* The loader has read the whole file into memory, so the fixture can go
     * now — this is the one exit point every branch below passes through. */
    remove(path);
    if (st != EAI_OK) { FAIL("load failed"); eai_onnx_free(&ctx); return; }

    if (ctx.ir_version != 8) {
        char msg[64];
        snprintf(msg, sizeof(msg), "ir_version = %ld, expected 8", (long)ctx.ir_version);
        FAIL(msg);
        eai_onnx_free(&ctx);
        return;
    }

    eai_onnx_free(&ctx);
    PASS();
}

static void test_onnx_empty_file(void)
{
    TEST(onnx_empty_file);
    char path[256];
    FILE *fp = create_unique_fixture("test_onnx_empty", path, sizeof(path));
    if (!fp) { FAIL("create failed"); return; }
    fclose(fp);

    onnx_context_t ctx;
    eai_status_t st = eai_onnx_load(path, &ctx);
    /* Empty file (0 bytes) should fail — file_size <= 0 */
    if (st != EAI_ERR_FORMAT) { FAIL("expected FORMAT error for empty file"); remove(path); return; }

    remove(path);
    PASS();
}

static eai_status_t load_onnx_bytes(const char *tag, const uint8_t *bytes, size_t nbytes, onnx_context_t *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
    char path[256];
    FILE *fp = create_unique_fixture(tag, path, sizeof(path));
    if (!fp) return EAI_ERR_IO;
    if (fwrite(bytes, 1, nbytes, fp) != nbytes) {
        fclose(fp);
        remove(path);
        return EAI_ERR_IO;
    }
    fclose(fp);
    eai_status_t st = eai_onnx_load(path, ctx);
    remove(path);
    return st;
}

static void test_onnx_len_overflow(void)
{
    TEST(onnx_len_overflow);
    /* Field 7 (LEN), slen = UINT64_MAX (10-byte varint) would wrap pos + slen */
    const uint8_t data[] = {
        0x3A,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01
    };
    onnx_context_t ctx;
    eai_status_t st = load_onnx_bytes("test_onnx_overflow", data, sizeof(data), &ctx);
    if (st != EAI_ERR_FORMAT) {
        FAIL("expected FORMAT error on UINT64_MAX length");
        eai_onnx_free(&ctx);
        return;
    }
    PASS();
}

static void test_onnx_len_past_eof(void)
{
    TEST(onnx_len_past_eof);
    const uint8_t data[] = { 0x3A, 0x64, 0x01, 0x02 }; /* slen=100, only 2 bytes follow */
    onnx_context_t ctx;
    eai_status_t st = load_onnx_bytes("test_onnx_past_eof", data, sizeof(data), &ctx);
    if (st != EAI_ERR_FORMAT) {
        FAIL("expected FORMAT error when LEN exceeds EOF");
        eai_onnx_free(&ctx);
        return;
    }
    PASS();
}

static void test_onnx_truncated_varint(void)
{
    TEST(onnx_truncated_varint);
    const uint8_t data[] = { 0x08, 0x80 }; /* continuation bit set at EOF */
    onnx_context_t ctx;
    eai_status_t st = load_onnx_bytes("test_onnx_trunc_varint", data, sizeof(data), &ctx);
    if (st != EAI_ERR_FORMAT) {
        FAIL("expected FORMAT error on truncated varint");
        eai_onnx_free(&ctx);
        return;
    }
    PASS();
}

static void test_onnx_varint_64bit_overflow(void)
{
    TEST(onnx_varint_64bit_overflow);
    const uint8_t data[] = {
        0x08,
        0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x02 /* >64-bit at shift == 63 */
    };
    onnx_context_t ctx;
    eai_status_t st = load_onnx_bytes("test_onnx_varint_64bit_overflow", data, sizeof(data), &ctx);
    if (st != EAI_ERR_FORMAT) {
        FAIL("expected FORMAT error on 64-bit varint overflow");
        eai_onnx_free(&ctx);
        return;
    }
    PASS();
}

static void test_onnx_varint_zero_padded(void)
{
    TEST(onnx_varint_zero_padded);
    /* Non-minimal zero-padded varint (protobuf decoders accept this).
     * The value MUST be non-zero: onnx_context_t is memset to 0 before the
     * load, so asserting ir_version == 0 would also pass if the loader never
     * decoded the field at all.
     * 0x87 0x00 = (0x07) | (0x00 << 7) = 7, encoded in two bytes instead of one. */
    const uint8_t data[] = { 0x08, 0x87, 0x00 };
    onnx_context_t ctx;
    eai_status_t st = load_onnx_bytes("test_onnx_zero_padded_varint", data, sizeof(data), &ctx);
    if (st != EAI_OK || ctx.ir_version != 7) {
        FAIL("expected OK with ir_version=7 for zero-padded varint");
        eai_onnx_free(&ctx);
        return;
    }
    eai_onnx_free(&ctx);
    PASS();
}

static void test_onnx_unreadable_path(void)
{
    TEST(onnx_unreadable_path);
    onnx_context_t ctx;
    memset(&ctx, 0xA5, sizeof(ctx)); /* poisoned: prove the loader clears it */

    /* A directory is not a loadable ONNX file. WHICH guard refuses it is not
     * fixed: it varies by OS *and* by filesystem, so the status below is
     * deliberately accepted loosely. Measured on one Linux 7.0 host:
     *   ext4  : fopen OK, fseek(END) OK, ftell == LONG_MAX, so the 500 MB
     *           size cap refuses it                    -> EAI_ERR_FORMAT
     *   tmpfs : fseek(END) fails outright              -> EAI_ERR_IO
     *   Windows MSVC: fopen(".") fails                 -> EAI_ERR_IO
     * What IS invariant, and what this test actually pins down, is that a
     * directory never loads and never leaves parsed state behind.
     * NOTE: this test does NOT cover the `nread != len` short-read branch —
     * none of the paths above reach it. Covering that branch needs an
     * injectable IO seam and is tracked separately. */
    eai_status_t st = eai_onnx_load(".", &ctx);
    if (st == EAI_OK) {
        FAIL("a directory must never load as an ONNX model");
        eai_onnx_free(&ctx);
        return;
    }
    if (st != EAI_ERR_IO && st != EAI_ERR_FORMAT) {
        FAIL("expected IO/FORMAT error when the path cannot be read");
        eai_onnx_free(&ctx);
        return;
    }
    /* eai_onnx_load() memsets the context on entry, so a refused load must
     * leave no parsed state behind for the caller to misread. */
    if (ctx.ir_version != 0 || ctx.node_count != 0 || ctx.nodes != NULL) {
        /* Deliberately NOT calling eai_onnx_free() here: the context is not
         * known to be valid, and freeing its pointers is the very corruption
         * this check exists to catch. Returning early also keeps the FAIL
         * line on stdout instead of losing it to a crash. */
        FAIL("refused load left parsed state in the context");
        return;
    }
    eai_onnx_free(&ctx);
    PASS();
}

static void test_onnx_truncated_tag_and_len_varint(void)
{
    TEST(onnx_truncated_tag_and_len_varint);
    /* Truncated tag varint (EOF with continuation bit set) */
    const uint8_t trunc_tag[] = { 0x80 };
    onnx_context_t ctx;
    eai_status_t st = load_onnx_bytes("test_onnx_trunc_tag", trunc_tag, sizeof(trunc_tag), &ctx);
    if (st != EAI_ERR_FORMAT) {
        FAIL("expected FORMAT error on truncated tag varint");
        eai_onnx_free(&ctx);
        return;
    }

    /* Truncated LEN varint (field 7 LEN tag followed by EOF mid-length) */
    const uint8_t trunc_len[] = { 0x3A, 0x80 };
    st = load_onnx_bytes("test_onnx_trunc_len", trunc_len, sizeof(trunc_len), &ctx);
    if (st != EAI_ERR_FORMAT) {
        FAIL("expected FORMAT error on truncated LEN varint");
        eai_onnx_free(&ctx);
        return;
    }
    PASS();
}

static void test_onnx_truncated_fixed_wires(void)
{
    TEST(onnx_truncated_fixed_wires);
    /* Field 3 wire 5 (32-bit): 0x1D with only 2 trailing bytes */
    const uint8_t d32[] = { 0x08, 0x07, 0x1D, 0x01, 0x02 };
    onnx_context_t ctx;
    eai_status_t st = load_onnx_bytes("test_onnx_trunc32", d32, sizeof(d32), &ctx);
    if (st != EAI_ERR_FORMAT) {
        FAIL("expected FORMAT error on truncated 32-bit field");
        eai_onnx_free(&ctx);
        return;
    }

    /* Field 3 wire 1 (64-bit): 0x19 with only 4 trailing bytes */
    const uint8_t d64[] = { 0x08, 0x07, 0x19, 0x01, 0x02, 0x03, 0x04 };
    st = load_onnx_bytes("test_onnx_trunc64", d64, sizeof(d64), &ctx);
    if (st != EAI_ERR_FORMAT) {
        FAIL("expected FORMAT error on truncated 64-bit field");
        eai_onnx_free(&ctx);
        return;
    }
    PASS();
}

static void test_onnx_unknown_wire_type_and_zero_field(void)
{
    TEST(onnx_unknown_wire_type_and_zero_field);
    /* Invalid wire type 6 for field 2: (2<<3)|6 = 0x16 */
    const uint8_t bad_wire[] = { 0x08, 0x07, 0x16 };
    onnx_context_t ctx;
    eai_status_t st = load_onnx_bytes("test_onnx_bad_wire", bad_wire, sizeof(bad_wire), &ctx);
    if (st != EAI_ERR_FORMAT) {
        FAIL("expected FORMAT error on unknown wire type");
        eai_onnx_free(&ctx);
        return;
    }

    /* Field 0 wire 0: tag = 0x00 */
    const uint8_t zero_field[] = { 0x00, 0x01 };
    st = load_onnx_bytes("test_onnx_zero_field", zero_field, sizeof(zero_field), &ctx);
    if (st != EAI_ERR_FORMAT) {
        FAIL("expected FORMAT error on field 0");
        eai_onnx_free(&ctx);
        return;
    }
    PASS();
}

static void test_onnx_valid_fixed_wire_types(void)
{
    TEST(onnx_valid_fixed_wire_types);
    const uint8_t data[] = {
        0x08, 0x09,                                     /* field 1 (ir_version) = 9 */
        0x1D, 0x01, 0x02, 0x03, 0x04,                   /* field 3 (32-bit) */
        0x19, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08 /* field 3 (64-bit) */
    };
    onnx_context_t ctx;
    eai_status_t st = load_onnx_bytes("test_onnx_fixed_ok", data, sizeof(data), &ctx);
    if (st != EAI_OK || ctx.ir_version != 9) {
        FAIL("expected valid fixed-width fields to load with ir_version=9");
        eai_onnx_free(&ctx);
        return;
    }
    eai_onnx_free(&ctx);
    PASS();
}

static eai_status_t load_nested_attr_graph(const char *tag, uint8_t attr_tag, int hops,
                                           onnx_context_t *ctx)
{
    uint8_t buf[256];
    size_t pos = sizeof(buf);
    for (int i = 0; i < hops; i++) {
        size_t inner_len = sizeof(buf) - pos;
        if (pos < 6 || inner_len >= 128) return EAI_ERR_INVALID;
        /* AttributeProto subgraph field (6 = g [0x32] or 11 = graphs [0x5A]) */
        buf[--pos] = (uint8_t)inner_len;
        buf[--pos] = attr_tag;
        inner_len = sizeof(buf) - pos;
        /* NodeProto field 5 (attribute, tag = 0x2A) */
        buf[--pos] = (uint8_t)inner_len;
        buf[--pos] = 0x2A;
        inner_len = sizeof(buf) - pos;
        /* GraphProto field 1 (node, tag = 0x0A) */
        buf[--pos] = (uint8_t)inner_len;
        buf[--pos] = 0x0A;
    }
    size_t graph_len = sizeof(buf) - pos;
    if (pos < 2 || graph_len >= 128) return EAI_ERR_INVALID;
    buf[--pos] = (uint8_t)graph_len;
    buf[--pos] = 0x3A; /* ModelProto field 7 (graph) */
    return load_onnx_bytes(tag, buf + pos, sizeof(buf) - pos, ctx);
}

static void test_onnx_malformed_graph_rejected(void)
{
    TEST(onnx_malformed_graph_rejected);
    onnx_context_t ctx;

    /* Field 1 (ir_version=9) followed by field 7 (graph) carrying a field-0 tag. */
    const uint8_t zero_tag_in_graph[] = {
        0x08, 0x09,
        0x3A, 0x02, 0x00, 0x01
    };
    if (load_onnx_bytes("test_onnx_bad_graph_zero", zero_tag_in_graph,
                        sizeof(zero_tag_in_graph), &ctx) != EAI_ERR_FORMAT ||
        ctx.ir_version != 0) {
        FAIL("malformed graph with field-0 tag was accepted or leaked ir_version");
        eai_onnx_free(&ctx);
        return;
    }

    /* Truncated inner LEN field inside field 7 (graph). */
    const uint8_t trunc_len_in_graph[] = {
        0x3A, 0x03,
        0x12, 0x10, 0x61 /* inner string claims 16 bytes inside 3-byte graph */
    };
    if (load_onnx_bytes("test_onnx_bad_graph_len", trunc_len_in_graph,
                        sizeof(trunc_len_in_graph), &ctx) != EAI_ERR_FORMAT) {
        FAIL("malformed graph with inner LEN past graph boundary was accepted");
        eai_onnx_free(&ctx);
        return;
    }

    /* Malformed nested NodeProto inside GraphProto field 1 (node). */
    const uint8_t bad_node_in_graph[] = {
        0x3A, 0x04,             /* graph len=4 */
        0x0A, 0x02,             /* GraphProto field 1 (node) len=2 */
        0x0E, 0x01              /* NodeProto tag wire type 6 (invalid) */
    };
    if (load_onnx_bytes("test_onnx_bad_graph_node", bad_node_in_graph,
                        sizeof(bad_node_in_graph), &ctx) != EAI_ERR_FORMAT) {
        FAIL("malformed nested NodeProto inside graph was accepted");
        eai_onnx_free(&ctx);
        return;
    }

    /* Corrupt nested GraphProto inside AttributeProto.g (field 6, tag 0x32). */
    const uint8_t bad_attr_subgraph[] = {
        0x3A, 0x08,             /* graph len=8 */
        0x0A, 0x06,             /* GraphProto.node len=6 */
        0x2A, 0x04,             /* NodeProto.attribute len=4 */
        0x32, 0x02,             /* AttributeProto.g (field 6) len=2 */
        0x00, 0x01              /* corrupt field-0 tag inside AttributeProto.g */
    };
    if (load_onnx_bytes("test_onnx_bad_attr_g", bad_attr_subgraph,
                        sizeof(bad_attr_subgraph), &ctx) != EAI_ERR_FORMAT) {
        FAIL("corrupt AttributeProto.g subgraph was accepted");
        eai_onnx_free(&ctx);
        return;
    }

    /* Corrupt TensorProto.segment (field 3), ModelProto.configuration (field 26),
     * NodeProto.metadata_props (field 9), FunctionProto.node (field 7),
     * TrainingInfoProto.initialization (field 1), TypeProto.tensor_type.shape (2->1->2),
     * SparseTensorProto.values (field 1), and wrong wire type on GraphProto.node. */
    const uint8_t bad_tensor_seg[] = {
        0x3A, 0x06,             /* graph len=6 */
        0x2A, 0x04,             /* initializer (TensorProto) len=4 */
        0x1A, 0x02, 0x00, 0x01  /* TensorProto.segment (field 3) with field-0 tag */
    };
    const uint8_t bad_model_cfg[] = {
        0xD2, 0x01, 0x02, 0x00, 0x01 /* ModelProto.configuration (field 26) with field-0 tag */
    };
    const uint8_t bad_node_meta[] = {
        0x3A, 0x06,             /* graph len=6 */
        0x0A, 0x04,             /* GraphProto.node len=4 */
        0x4A, 0x02, 0x00, 0x01  /* NodeProto.metadata_props (field 9) with field-0 tag */
    };
    const uint8_t bad_fn_nested[] = {
        0xCA, 0x01, 0x04,       /* ModelProto.functions (field 25) len=4 */
        0x3A, 0x02, 0x00, 0x01  /* FunctionProto.node (field 7) with field-0 tag */
    };
    const uint8_t bad_train_nested[] = {
        0xA2, 0x01, 0x04,       /* ModelProto.training_info (field 20) len=4 */
        0x0A, 0x02, 0x00, 0x01  /* TrainingInfoProto.initialization (field 1) with field-0 tag */
    };
    const uint8_t bad_type_shape[] = {
        0x3A, 0x0A,             /* graph len=10 */
        0x5A, 0x08,             /* GraphProto.input (field 11) len=8 */
        0x12, 0x06,             /* ValueInfoProto.type (field 2) len=6 */
        0x0A, 0x04,             /* TypeProto.tensor_type (field 1) len=4 */
        0x12, 0x02, 0x00, 0x01  /* TypeProto.Tensor.shape (field 2) with field-0 tag */
    };
    const uint8_t bad_sparse_values[] = {
        0x3A, 0x06,             /* graph len=6 */
        0x7A, 0x04,             /* GraphProto.sparse_initializer (field 15) len=4 */
        0x0A, 0x02, 0x00, 0x01  /* SparseTensorProto.values (field 1) with field-0 tag */
    };
    const uint8_t bad_wire_varint[] = {
        0x3A, 0x02,             /* graph len=2 */
        0x08, 0x01              /* GraphProto.node (field 1) encoded with PB_WIRE_VARINT */
    };
    if (load_onnx_bytes("test_onnx_bad_seg", bad_tensor_seg, sizeof(bad_tensor_seg), &ctx) != EAI_ERR_FORMAT ||
        load_onnx_bytes("test_onnx_bad_cfg", bad_model_cfg, sizeof(bad_model_cfg), &ctx) != EAI_ERR_FORMAT ||
        load_onnx_bytes("test_onnx_bad_nmeta", bad_node_meta, sizeof(bad_node_meta), &ctx) != EAI_ERR_FORMAT ||
        load_onnx_bytes("test_onnx_bad_fn", bad_fn_nested, sizeof(bad_fn_nested), &ctx) != EAI_ERR_FORMAT ||
        load_onnx_bytes("test_onnx_bad_train", bad_train_nested, sizeof(bad_train_nested), &ctx) != EAI_ERR_FORMAT ||
        load_onnx_bytes("test_onnx_bad_shape", bad_type_shape, sizeof(bad_type_shape), &ctx) != EAI_ERR_FORMAT ||
        load_onnx_bytes("test_onnx_bad_sparse", bad_sparse_values, sizeof(bad_sparse_values), &ctx) != EAI_ERR_FORMAT ||
        load_onnx_bytes("test_onnx_bad_wire", bad_wire_varint, sizeof(bad_wire_varint), &ctx) != EAI_ERR_FORMAT) {
        FAIL("corrupt nested ONNX schema submessage or wrong wire type was accepted");
        eai_onnx_free(&ctx);
        return;
    }

    /* Valid nested schema messages (configuration, functions, Node.metadata_props,
     * ValueInfoProto.type.tensor_type.shape) load cleanly. */
    const uint8_t valid_deep_schema[] = {
        0x08, 0x0A,                                     /* ir_version = 10 */
        0xD2, 0x01, 0x02, 0x10, 0x02,                   /* ModelProto.configuration: num_devices=2 */
        0xCA, 0x01, 0x0A,                               /* ModelProto.functions len=10 */
            0x0A, 0x02, 'f', 'n',                       /* name = "fn" */
            0x3A, 0x04, 0x22, 0x02, 'I', 'd',           /* FunctionProto.node op_type = "Id" */
        0x3A, 0x16,                                     /* ModelProto.graph len=22 */
            0x0A, 0x08,                                 /* GraphProto.node len=8 */
                0x4A, 0x06, 0x0A, 0x01, 'k', 0x12, 0x01, 'v', /* NodeProto.metadata_props */
            0x5A, 0x0A,                                 /* GraphProto.input len=10 */
                0x12, 0x08,                             /* ValueInfoProto.type len=8 */
                    0x0A, 0x06,                         /* TypeProto.tensor_type len=6 */
                        0x08, 0x01,                     /* elem_type = FLOAT */
                        0x12, 0x02, 0x0A, 0x00          /* shape.dim = empty */
    };
    if (load_onnx_bytes("test_onnx_valid_schema", valid_deep_schema,
                        sizeof(valid_deep_schema), &ctx) != EAI_OK ||
        ctx.ir_version != 10) {
        FAIL("valid ONNX with configuration/functions/TypeProto failed");
        eai_onnx_free(&ctx);
        return;
    }
    eai_onnx_free(&ctx);

    /* Valid nested GraphProto + AttributeProto.s ("SAME_UPPER", starts with 0x53 wire 3)
     * + TensorProto.string_data (field 6) + TensorProto.raw_data (field 9) loads cleanly. */
    const uint8_t valid_nested[] = {
        0x08, 0x09,                                     /* ir_version = 9 */
        0x12, 0x02, 0x67, 0x31,                         /* producer_name = "g1" (0x67 is wire 7) */
        0x3A, 0x30,                                     /* graph len=48 */
        0x12, 0x02, 0x67, 0x31,                         /* graph.name = "g1" */
        0x0A, 0x14,                                     /* graph.node len=20 */
            0x22, 0x04, 'R', 'e', 'l', 'u',             /* NodeProto.op_type = "Relu" */
            0x2A, 0x0C,                                 /* NodeProto.attribute len=12 */
                0x22, 0x0A, 'S', 'A', 'M', 'E', '_', 'U', 'P', 'P', 'E', 'R', /* Attr.s (field 4) */
        0x2A, 0x14,                                     /* TensorProto initializer len=20 */
            0x32, 0x0A, 'S', 'A', 'M', 'E', '_', 'U', 'P', 'P', 'E', 'R',     /* string_data (field 6) */
            0x4A, 0x06, 0x00, 0xFF, 0x80, 0x67, 0x16, 0x3F /* raw_data (field 9) */
    };
    if (load_onnx_bytes("test_onnx_valid_nested", valid_nested,
                        sizeof(valid_nested), &ctx) != EAI_OK ||
        ctx.ir_version != 9) {
        FAIL("valid ONNX with AttributeProto.s / TensorProto.string_data failed");
        eai_onnx_free(&ctx);
        return;
    }
    eai_onnx_free(&ctx);

    /* Shallow valid nesting via AttributeProto.g (depth 3 <= ONNX_PB_MAX_DEPTH) loads. */
    if (load_nested_attr_graph("test_onnx_shallow_g", 0x32, 1, &ctx) != EAI_OK) {
        FAIL("valid shallow AttributeProto.g subgraph failed");
        eai_onnx_free(&ctx);
        return;
    }
    eai_onnx_free(&ctx);

    /* Pathological nesting depth (> ONNX_PB_MAX_DEPTH = 16) via AttributeProto.g (0x32)
     * and AttributeProto.graphs (0x5A) both trip EAI_ERR_FORMAT. */
    if (load_nested_attr_graph("test_onnx_depth_g", 0x32, 10, &ctx) != EAI_ERR_FORMAT ||
        load_nested_attr_graph("test_onnx_depth_graphs", 0x5A, 10, &ctx) != EAI_ERR_FORMAT) {
        FAIL("over-nested AttributeProto.g or graphs exceeded depth cap without EAI_ERR_FORMAT");
        eai_onnx_free(&ctx);
        return;
    }
    PASS();
}

/* ========== ONNX: schema dispatch for every nested message edge ========== */

/* Build a ModelProto that nests `payload` under the LEN fields in `path`
 * (outermost first). Lengths are single-byte varints, so content < 128. */
static size_t onnx_build_path(const uint32_t *path, int hops,
                              const uint8_t *payload, size_t plen,
                              uint8_t *buf, size_t bufsz)
{
    size_t pos = bufsz;
    if (plen > bufsz) return 0;
    pos -= plen;
    memcpy(buf + pos, payload, plen);
    for (int i = hops - 1; i >= 0; i--) {
        size_t inner = bufsz - pos;
        if (inner >= 128 || pos < 6) return 0;
        buf[--pos] = (uint8_t)inner;
        uint8_t tag[5];
        int tl = 0;
        uint32_t t = (path[i] << 3) | 2u;
        do {
            tag[tl++] = (uint8_t)((t & 0x7Fu) | (t > 0x7Fu ? 0x80u : 0u));
            t >>= 7;
        } while (t);
        while (tl > 0) buf[--pos] = tag[--tl];
    }
    memmove(buf, buf + pos, bufsz - pos);
    return bufsz - pos;
}

static void test_onnx_schema_edges(void)
{
    TEST(onnx_schema_edges);
    /* Each path ends in a nested-message field the loader must recurse into.
     * Field numbers follow onnx/onnx.proto3. */
    static const struct { const char *what; uint32_t path[8]; int hops; } edges[] = {
        { "Model.opset_import",                       { 8 }, 1 },
        { "Model.metadata_props",                     { 14 }, 1 },
        { "Graph.initializer.external_data",          { 7, 5, 13 }, 3 },
        { "Graph.initializer.metadata_props",         { 7, 5, 16 }, 3 },
        { "Graph.output.metadata_props",              { 7, 12, 4 }, 3 },
        { "Graph.value_info.sparse_tensor_type.dim",  { 7, 13, 2, 8, 2, 1 }, 6 },
        { "Graph.input.sequence_type.opaque_type",    { 7, 11, 2, 4, 1, 7 }, 6 },
        { "Graph.input.optional_type.elem_type",      { 7, 11, 2, 9, 1 }, 5 },
        { "Graph.input.map_type.value_type",          { 7, 11, 2, 5, 2 }, 5 },
        { "Graph.quantization_annotation.params",     { 7, 14, 2 }, 3 },
        { "Graph.metadata_props",                     { 7, 16 }, 2 },
        { "Graph.sparse_initializer.indices",         { 7, 15, 2 }, 3 },
        { "Node.device_configurations.sharding_spec.index_map", { 7, 1, 10, 2, 3 }, 5 },
        { "Node.device_configurations.sharded_dim.simple",      { 7, 1, 10, 2, 4, 2 }, 6 },
        { "Attribute.t",                              { 7, 1, 5, 5 }, 4 },
        { "Attribute.tensors",                        { 7, 1, 5, 10 }, 4 },
        { "Attribute.tp",                             { 7, 1, 5, 14 }, 4 },
        { "Attribute.type_protos",                    { 7, 1, 5, 15 }, 4 },
        { "Attribute.sparse_tensor",                  { 7, 1, 5, 22 }, 4 },
        { "Attribute.sparse_tensors",                 { 7, 1, 5, 23 }, 4 },
        { "Function.attribute_proto",                 { 25, 11 }, 2 },
        { "Function.value_info",                      { 25, 12 }, 2 },
        { "Function.opset_import",                    { 25, 9 }, 2 },
        { "Function.metadata_props",                  { 25, 14 }, 2 },
        { "TrainingInfo.algorithm",                   { 20, 2 }, 2 },
        { "TrainingInfo.initialization_binding",      { 20, 3 }, 2 },
        { "TrainingInfo.update_binding",              { 20, 4 }, 2 },
    };
    /* Field 30 is unknown to every message here: a valid, skippable varint. */
    static const uint8_t ok_payload[]  = { 0xF0, 0x01, 0x05 };
    /* A field-0 tag is never valid protobuf. */
    static const uint8_t bad_payload[] = { 0x00, 0x01 };

    for (size_t i = 0; i < sizeof(edges) / sizeof(edges[0]); i++) {
        uint8_t buf[256];
        onnx_context_t ctx;
        size_t n = onnx_build_path(edges[i].path, edges[i].hops,
                                   ok_payload, sizeof(ok_payload), buf, sizeof(buf));
        if (n == 0 || load_onnx_bytes("test_onnx_edge_ok", buf, n, &ctx) != EAI_OK) {
            printf("[%s] ", edges[i].what);
            FAIL("valid nested message rejected");
            return;
        }
        eai_onnx_free(&ctx);
        n = onnx_build_path(edges[i].path, edges[i].hops,
                            bad_payload, sizeof(bad_payload), buf, sizeof(buf));
        if (n == 0 || load_onnx_bytes("test_onnx_edge_bad", buf, n, &ctx) != EAI_ERR_FORMAT) {
            printf("[%s] ", edges[i].what);
            FAIL("corrupt nested message not validated");
            eai_onnx_free(&ctx);
            return;
        }
    }
    PASS();
}

static void test_onnx_field_number_bounds(void)
{
    TEST(onnx_field_number_bounds);
    onnx_context_t ctx;
    /* Largest legal field number 2^29-1 as a varint: tag 0xFFFFFFF8, value 0. */
    const uint8_t max_field[] = { 0x08, 0x03, 0xF8, 0xFF, 0xFF, 0xFF, 0x0F, 0x00 };
    if (load_onnx_bytes("test_onnx_max_field", max_field, sizeof(max_field), &ctx) != EAI_OK ||
        ctx.ir_version != 3) {
        FAIL("field number 2^29-1 rejected");
        eai_onnx_free(&ctx);
        return;
    }
    eai_onnx_free(&ctx);
    /* 2^29 is past the protobuf field-number range. */
    const uint8_t over_field[] = { 0x08, 0x03, 0x80, 0x80, 0x80, 0x80, 0x10, 0x00 };
    if (load_onnx_bytes("test_onnx_over_field", over_field, sizeof(over_field), &ctx) != EAI_ERR_FORMAT) {
        FAIL("field number 2^29 accepted");
        eai_onnx_free(&ctx);
        return;
    }
    PASS();
}

static void test_onnx_ir_version_top_level_only(void)
{
    TEST(onnx_ir_version_top_level_only);
    onnx_context_t ctx;
    /* ir_version 7, then a graph whose initializer has dims (TensorProto field 1)
     * = 99, then ir_version again = 8. Only top-level field 1 is ir_version and,
     * as in protobuf, the last occurrence wins. */
    const uint8_t data[] = {
        0x08, 0x07,                 /* ir_version = 7 */
        0x3A, 0x04,                 /* graph len=4 */
            0x2A, 0x02, 0x08, 0x63, /* initializer: dims = 99 */
        0x08, 0x08,                 /* ir_version = 8 */
    };
    if (load_onnx_bytes("test_onnx_ir_last", data, sizeof(data), &ctx) != EAI_OK ||
        ctx.ir_version != 8) {
        FAIL("ir_version taken from nested field or not last-wins");
        eai_onnx_free(&ctx);
        return;
    }
    eai_onnx_free(&ctx);
    const uint8_t nested_only[] = { 0x3A, 0x04, 0x2A, 0x02, 0x08, 0x63 };
    if (load_onnx_bytes("test_onnx_ir_nested", nested_only, sizeof(nested_only), &ctx) != EAI_OK ||
        ctx.ir_version != 0) {
        FAIL("nested TensorProto.dims leaked into ir_version");
        eai_onnx_free(&ctx);
        return;
    }
    PASS();
}

static void test_onnx_api_args_and_free(void)
{
    TEST(onnx_api_args_and_free);
    onnx_context_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    if (eai_onnx_load(NULL, &ctx) != EAI_ERR_INVALID ||
        eai_onnx_load("model.onnx", NULL) != EAI_ERR_INVALID) {
        FAIL("NULL path/ctx accepted");
        return;
    }
    eai_onnx_free(NULL); /* must not crash */

    /* to_graph refuses rather than returning an empty graph as success. */
    static eai_compute_graph_t graph;
    memset(&graph, 0xA5, sizeof(graph));
    if (eai_onnx_to_graph(NULL, &graph) != EAI_ERR_INVALID ||
        eai_onnx_to_graph(&ctx, NULL) != EAI_ERR_INVALID) {
        FAIL("to_graph accepted NULL");
        return;
    }
    if (eai_onnx_to_graph(&ctx, &graph) != EAI_ERR_NOT_IMPLEMENTED) {
        FAIL("to_graph must report EAI_ERR_NOT_IMPLEMENTED");
        return;
    }
    const uint8_t *g = (const uint8_t *)&graph;
    for (size_t i = 0; i < sizeof(graph); i++) {
        if (g[i] != 0) { FAIL("to_graph left stale bytes in the graph"); return; }
    }

    /* free() releases caller-populated nodes/initializers and zeroes the context. */
    ctx.model_name = malloc(8);
    ctx.node_count = 2;
    ctx.nodes = calloc(2, sizeof(onnx_node_t));
    for (int i = 0; i < 2 && ctx.nodes; i++) {
        ctx.nodes[i].name = malloc(4);
        ctx.nodes[i].input_count = 1;
        ctx.nodes[i].input_names = calloc(1, sizeof(char *));
        if (ctx.nodes[i].input_names) ctx.nodes[i].input_names[0] = malloc(4);
        ctx.nodes[i].output_count = 1;
        ctx.nodes[i].output_names = calloc(1, sizeof(char *));
        if (ctx.nodes[i].output_names) ctx.nodes[i].output_names[0] = malloc(4);
    }
    ctx.initializer_count = 1;
    ctx.initializers = calloc(1, sizeof(onnx_tensor_t));
    if (ctx.initializers) {
        ctx.initializers[0].name = malloc(4);
        ctx.initializers[0].data = malloc(16);
    }
    ctx.ir_version = 9;
    eai_onnx_free(&ctx);
    const uint8_t *c = (const uint8_t *)&ctx;
    for (size_t i = 0; i < sizeof(ctx); i++) {
        if (c[i] != 0) { FAIL("free did not zero the context"); return; }
    }
    eai_onnx_free(&ctx); /* second free of a zeroed context is harmless */
    PASS();
}

/* ========== format_load() end-to-end ========== */

static void test_format_load_gguf(void)
{
    TEST(format_load_gguf);
    const char *path = create_gguf_with_int_kv();
    if (!path) { FAIL("create failed"); return; }

    gguf_context_t ctx;
    eai_format_t fmt = EAI_FORMAT_UNKNOWN;
    eai_status_t st = eai_format_load(path, &ctx, &fmt);
    if (st != EAI_OK) { FAIL("format_load failed"); return; }
    if (fmt != EAI_FORMAT_GGUF) { FAIL("format not detected as GGUF"); eai_gguf_free(&ctx); return; }
    if (ctx.magic != 0x46554747) { FAIL("magic wrong after format_load"); eai_gguf_free(&ctx); return; }

    eai_gguf_free(&ctx);
    PASS();
}

static void test_format_load_onnx(void)
{
    TEST(format_load_onnx);
    const char *path = create_onnx_multi_field();
    if (!path) { FAIL("create failed"); return; }

    onnx_context_t ctx;
    eai_format_t fmt = EAI_FORMAT_UNKNOWN;
    eai_status_t st = eai_format_load(path, &ctx, &fmt);
    remove(path); /* single exit point for every branch below */
    if (st != EAI_OK) { FAIL("format_load failed"); eai_onnx_free(&ctx); return; }
    if (fmt != EAI_FORMAT_ONNX) { FAIL("format not detected as ONNX"); eai_onnx_free(&ctx); return; }
    if (ctx.ir_version != 8) { FAIL("ir_version wrong"); eai_onnx_free(&ctx); return; }

    eai_onnx_free(&ctx);
    PASS();
}

static void test_format_load_unknown(void)
{
    TEST(format_load_unknown);
    const char *path = "test_unknown_fmt.bin";
    FILE *fp = fopen(path, "wb");
    if (!fp) { FAIL("create failed"); return; }
    uint8_t data[] = {0xFF, 0xFE, 0xFD, 0xFC, 0xFB};
    fwrite(data, 1, sizeof(data), fp);
    fclose(fp);

    gguf_context_t ctx;
    eai_format_t fmt = EAI_FORMAT_UNKNOWN;
    eai_status_t st = eai_format_load(path, &ctx, &fmt);
    if (st != EAI_ERR_FORMAT) { FAIL("expected FORMAT error"); remove(path); return; }
    if (fmt != EAI_FORMAT_UNKNOWN) { FAIL("format should be UNKNOWN"); remove(path); return; }

    remove(path);
    PASS();
}

static void test_format_load_null_format_ptr(void)
{
    TEST(format_load_null_format_ptr);
    const char *path = create_gguf_with_int_kv();
    if (!path) { FAIL("create failed"); return; }

    gguf_context_t ctx;
    /* Pass NULL for out_format — should still work */
    eai_status_t st = eai_format_load(path, &ctx, NULL);
    if (st != EAI_OK) { FAIL("format_load with NULL format ptr failed"); return; }

    eai_gguf_free(&ctx);
    PASS();
}

/* ========== Cleanup ========== */

static void cleanup(void)
{
    remove("test_gguf_int_kv.gguf");
    remove("test_gguf_tensor.gguf");
    remove("test_gguf_multi_kv.gguf");
    remove("test_gguf_str_tmp.gguf");
    remove("test_gguf_16bit_kv.gguf");
    /* The ONNX fixtures use unique per-run paths and each test removes the
     * file it created, so there is nothing fixed left to clean up here. */
    remove("test_unknown_fmt.bin");
}

int main(void)
{
    printf("=== EAI Extended Format Tests ===\n\n");

    printf("--- GGUF numeric KV ---\n");
    test_gguf_get_int_i32();
    test_gguf_get_int_u32();
    test_gguf_get_int_wrong_type();
    test_gguf_get_int_u16_i16();

    printf("\n--- GGUF tensors ---\n");
    test_gguf_load_with_tensor();
    test_gguf_get_tensor_by_name();
    test_gguf_get_tensor_data_values();
    test_gguf_reject_tensor_ndim_overflow();

    printf("\n--- GGUF multi KV types ---\n");
    test_gguf_multi_kv_types();

    printf("\n--- ONNX extended ---\n");
    test_onnx_multi_field();
    test_onnx_empty_file();
    test_onnx_len_overflow();
    test_onnx_len_past_eof();
    test_onnx_truncated_varint();
    test_onnx_varint_64bit_overflow();
    test_onnx_varint_zero_padded();
    test_onnx_unreadable_path();
    test_onnx_truncated_tag_and_len_varint();
    test_onnx_truncated_fixed_wires();
    test_onnx_unknown_wire_type_and_zero_field();
    test_onnx_valid_fixed_wire_types();
    test_onnx_malformed_graph_rejected();
    test_onnx_schema_edges();
    test_onnx_field_number_bounds();
    test_onnx_ir_version_top_level_only();
    test_onnx_api_args_and_free();

    printf("\n--- format_load() ---\n");
    test_format_load_gguf();
    test_format_load_onnx();
    test_format_load_unknown();
    test_format_load_null_format_ptr();

    cleanup();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
