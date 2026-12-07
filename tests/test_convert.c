// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Tests for the `eai convert` argument handling (tools/convert/eai_convert.c)

#include <stdio.h>
#include <stdint.h>
#include <string.h>

extern int eai_convert_main(int argc, const char **argv);

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static const char *GGUF_PATH = "test_convert_model.gguf";

/* Header-only GGUF v3: magic, version, n_tensors = 0, n_kv = 0. */
static int write_empty_gguf(const char *path)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) return -1;
    uint32_t magic = 0x46554747, version = 3;
    uint64_t n_tensors = 0, n_kv = 0;
    fwrite(&magic, 4, 1, fp);
    fwrite(&version, 4, 1, fp);
    fwrite(&n_tensors, 8, 1, fp);
    fwrite(&n_kv, 8, 1, fp);
    fclose(fp);
    return 0;
}

static void test_no_args_prints_usage(void)
{
    TEST(no_args_prints_usage);
    const char *argv[] = { NULL };
    if (eai_convert_main(0, argv) == 1) PASS();
    else FAIL("expected exit 1 with no input model");
}

static void test_input_only(void)
{
    TEST(input_only);
    /* `eai convert model.gguf` -- the usage line marks every flag optional. */
    const char *argv[] = { GGUF_PATH, NULL };
    if (eai_convert_main(1, argv) == 0) PASS();
    else FAIL("input model alone was rejected");
}

static void test_input_with_output(void)
{
    TEST(input_with_output);
    const char *argv[] = { GGUF_PATH, "--output", "out.gguf", NULL };
    if (eai_convert_main(3, argv) == 0) PASS();
    else FAIL("input model with --output was rejected");
}

static void test_flag_missing_value(void)
{
    TEST(flag_missing_value);
    /* A trailing flag without a value is ignored, not read past argv. */
    const char *argv[] = { GGUF_PATH, "--quantize", NULL };
    if (eai_convert_main(2, argv) == 0) PASS();
    else FAIL("trailing --quantize without a value was rejected");
}

static void test_unknown_extension(void)
{
    TEST(unknown_extension);
    const char *argv[] = { "model.bin", NULL };
    if (eai_convert_main(1, argv) == 1) PASS();
    else FAIL("expected exit 1 for an unknown model format");
}

int main(void)
{
    printf("=== eai convert argument tests ===\n");
    if (write_empty_gguf(GGUF_PATH) != 0) {
        printf("cannot create %s\n", GGUF_PATH);
        return 1;
    }

    test_no_args_prints_usage();
    test_input_only();
    test_input_with_output();
    test_flag_missing_value();
    test_unknown_extension();

    remove(GGUF_PATH);
    printf("\n%d tests: %d passed, %d failed\n", tests_run, tests_passed, tests_failed);
    return tests_failed ? 1 : 0;
}
