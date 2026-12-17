// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Tests for the `eai convert` argument handling (tools/convert/eai_convert.c)

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

extern int eai_convert_main(int argc, const char **argv);

static int tests_run = 0, tests_passed = 0, tests_failed = 0;

/* stdout is redirected into a capture file, so the harness reports on stderr. */
#define TEST(name) do { tests_run++; fprintf(stderr, "  TEST %-44s ", #name); } while(0)
#define PASS() do { tests_passed++; fprintf(stderr, "[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; fprintf(stderr, "[FAIL] %s\n", msg); } while(0)

static char gguf_path[80];
static char capture_path[80];
static char out[4096];

/*
 * Reserve a uniquely named file with the C11 exclusive-create mode ("x").
 * fopen fails instead of truncating when the name is already taken, so a
 * pre-existing file is never destroyed and two concurrent test processes
 * always end up with different fixtures.
 */
static FILE *reserve_unique(const char *prefix, const char *suffix,
                            char *name_out, size_t name_len)
{
    for (unsigned attempt = 0; attempt < 1000u; attempt++) {
        snprintf(name_out, name_len, "%s_%lu_%u%s", prefix,
                 (unsigned long)time(NULL), attempt, suffix);
        FILE *fp = fopen(name_out, "wbx");
        if (fp) return fp;
    }
    name_out[0] = '\0';
    return NULL;
}

/* Header-only GGUF v3: magic, version, n_tensors = 0, n_kv = 0. */
static int write_empty_gguf(FILE *fp)
{
    uint32_t magic = 0x46554747, version = 3;
    uint64_t n_tensors = 0, n_kv = 0;
    size_t n = 0;
    n += fwrite(&magic, 4, 1, fp);
    n += fwrite(&version, 4, 1, fp);
    n += fwrite(&n_tensors, 8, 1, fp);
    n += fwrite(&n_kv, 8, 1, fp);
    return n == 4 ? 0 : -1;
}

/*
 * Run eai_convert_main with stdout pointed at the capture file and read the
 * text back, so a test can assert on what the tool actually reported and not
 * only on its exit status. Returns 0 when the capture itself succeeded.
 */
static int run_capture(int argc, const char **argv, int *rc_out)
{
    out[0] = '\0';
    if (!freopen(capture_path, "w", stdout)) return -1;
    *rc_out = eai_convert_main(argc, argv);
    fflush(stdout);

    FILE *fp = fopen(capture_path, "rb");
    if (!fp) return -1;
    size_t n = fread(out, 1, sizeof out - 1, fp);
    out[n] = '\0';
    fclose(fp);
    return 0;
}

static void test_no_args_prints_usage(void)
{
    TEST(no_args_prints_usage);
    const char *argv[] = { NULL };
    int rc = 0;
    if (run_capture(0, argv, &rc) != 0)        FAIL("stdout capture failed");
    else if (rc != 1)                          FAIL("expected exit 1 with no input model");
    else if (!strstr(out, "Usage: eai convert")) FAIL("no usage text on the no-arguments path");
    else PASS();
}

static void test_input_only(void)
{
    TEST(input_only);
    /* `eai convert model.gguf` -- the usage line marks every flag optional. */
    const char *argv[] = { gguf_path, NULL };
    int rc = 0;
    if (run_capture(1, argv, &rc) != 0)      FAIL("stdout capture failed");
    else if (rc != 0)                        FAIL("input model alone was rejected");
    else if (!strstr(out, "Format: GGUF"))   FAIL("the GGUF input was not detected");
    else PASS();
}

static void test_input_with_output(void)
{
    TEST(input_with_output);
    /* Conversion is not implemented: --output must fail, not claim success. */
    const char *argv[] = { gguf_path, "--output", "out.gguf", NULL };
    int rc = 0;
    if (run_capture(3, argv, &rc) != 0)   FAIL("stdout capture failed");
    else if (rc != 1)                     FAIL("--output reported success but writes nothing");
    else if (!strstr(out, "out.gguf"))    FAIL("--output path was not the one requested");
    else if (!strstr(out, "not implemented")) FAIL("the missing conversion was not reported");
    else if (strstr(out, "Conversion complete")) FAIL("claimed a conversion that never ran");
    else PASS();
}

static void test_input_with_quantize(void)
{
    TEST(input_with_quantize);
    const char *argv[] = { gguf_path, "--quantize", "q4_0", NULL };
    int rc = 0;
    if (run_capture(3, argv, &rc) != 0)   FAIL("stdout capture failed");
    else if (rc != 1)                     FAIL("--quantize reported success but writes nothing");
    else if (!strstr(out, "not implemented")) FAIL("the missing conversion was not reported");
    else if (strstr(out, "Conversion complete")) FAIL("claimed a conversion that never ran");
    else PASS();
}

static void test_bad_quantize_value(void)
{
    TEST(bad_quantize_value);
    const char *argv[] = { gguf_path, "--quantize", "q3_x", NULL };
    int rc = 0;
    if (run_capture(3, argv, &rc) != 0)   FAIL("stdout capture failed");
    else if (rc != 1)                     FAIL("expected exit 1 for an unknown quantization");
    else if (!strstr(out, "unsupported quantization 'q3_x'")) FAIL("the bad value was not reported");
    else PASS();
}

static void test_flag_missing_value(void)
{
    TEST(flag_missing_value);
    /* A trailing flag without a value is ignored, not read past argv. */
    const char *argv[] = { gguf_path, "--quantize", NULL };
    int rc = 0;
    if (run_capture(2, argv, &rc) != 0)    FAIL("stdout capture failed");
    else if (rc != 0)                      FAIL("trailing --quantize without a value was rejected");
    else if (strstr(out, "Quantize:"))     FAIL("a value-less --quantize was recorded anyway");
    else PASS();
}

static void test_unknown_extension(void)
{
    TEST(unknown_extension);
    const char *argv[] = { "model.bin", NULL };
    int rc = 0;
    if (run_capture(1, argv, &rc) != 0)        FAIL("stdout capture failed");
    else if (rc != 1)                          FAIL("expected exit 1 for an unknown model format");
    else if (!strstr(out, "Unknown format"))   FAIL("the unknown extension was not reported");
    else PASS();
}

int main(void)
{
    fprintf(stderr, "=== eai convert argument tests ===\n");

    FILE *fixture = reserve_unique("test_convert_model", ".gguf",
                                   gguf_path, sizeof gguf_path);
    if (!fixture) {
        fprintf(stderr, "cannot create a GGUF fixture\n");
        return 1;
    }
    if (write_empty_gguf(fixture) != 0) {
        fclose(fixture);
        remove(gguf_path);
        fprintf(stderr, "cannot write %s\n", gguf_path);
        return 1;
    }
    fclose(fixture);

    FILE *capture = reserve_unique("test_convert_stdout", ".txt",
                                   capture_path, sizeof capture_path);
    if (!capture) {
        remove(gguf_path);
        fprintf(stderr, "cannot create a stdout capture file\n");
        return 1;
    }
    fclose(capture);

    test_no_args_prints_usage();
    test_input_only();
    test_input_with_output();
    test_input_with_quantize();
    test_bad_quantize_value();
    test_flag_missing_value();
    test_unknown_extension();

    /* stdout still holds the capture file open; close it so remove() also
       works on platforms that refuse to unlink an open file. */
    fclose(stdout);
    remove(capture_path);
    remove(gguf_path);

    fprintf(stderr, "\n%d tests: %d passed, %d failed\n",
            tests_run, tests_passed, tests_failed);
    return tests_failed ? 1 : 0;
}
