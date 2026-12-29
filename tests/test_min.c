// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "eai/common.h"
#include "eai_min/eai_min.h"

#if defined(__unix__) || defined(__APPLE__) || defined(__linux__) || defined(__ANDROID__)
#include <sys/stat.h>
#include <unistd.h>
#define EAI_TEST_MIN_POSIX 1
#endif

#ifdef __linux__
#include <signal.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

static int tests_run = 0, tests_passed = 0, tests_failed = 0, tests_skipped = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)
#define SKIP(msg) do { tests_skipped++; printf("[SKIP] %s\n", msg); } while(0)

static void test_memory_lite(void)
{
    TEST(memory_lite);
    eai_mem_lite_t mem;
    eai_status_t st = eai_mem_lite_init(&mem, NULL);
    if (st != EAI_OK) { FAIL("init failed"); return; }

    eai_mem_lite_set(&mem, "x", "hello", false);

    const char *val = eai_mem_lite_get(&mem, "x");
    if (!val || strcmp(val, "hello") != 0) {
        FAIL("expected 'hello' for key 'x'");
        return;
    }

    const char *unknown = eai_mem_lite_get(&mem, "nonexistent");
    if (unknown != NULL) {
        FAIL("expected NULL for unknown key");
        return;
    }
    PASS();
}

/* A memory key longer than the stored 63 characters must not be stored as
 * an entry that get() can never find and every set() duplicates. */
#define MEM_KEY_63 "sensor.calibration.thermistor_ntc_10k_beta_3950.channel_0_offse"
#define MEM_KEY_70 "sensor.calibration.thermistor_ntc_10k_beta_3950.channel_0_offset_deg_c"

static void test_memory_lite_long_key(void)
{
    TEST(memory_lite_long_key);
    static eai_mem_lite_t mem;
    eai_mem_lite_init(&mem, NULL);

    if (strlen(MEM_KEY_63) != EAI_MEM_KEY_MAX - 1 || strlen(MEM_KEY_70) != 70) {
        FAIL("test key lengths are wrong"); return;
    }

    /* The longest key that fits still round-trips and updates in place. */
    if (eai_mem_lite_set(&mem, MEM_KEY_63, "0.25", true) != EAI_OK ||
        eai_mem_lite_set(&mem, MEM_KEY_63, "0.50", true) != EAI_OK) {
        FAIL("set of a 63-character key failed"); return;
    }
    const char *v = eai_mem_lite_get(&mem, MEM_KEY_63);
    if (!v || strcmp(v, "0.50") != 0 || eai_mem_lite_count(&mem) != 1) {
        FAIL("63-character key did not round-trip"); return;
    }

    /* A 70-character key: set() must report the failure, not return OK
     * and leave an unreachable (and, on every call, duplicated) entry. */
    for (int i = 0; i < 3; i++) {
        if (eai_mem_lite_set(&mem, MEM_KEY_70, "1.5", true) != EAI_ERR_INVALID) {
            FAIL("set of a 70-character key returned OK but get() cannot find it");
            return;
        }
    }
    if (eai_mem_lite_count(&mem) != 1) {
        FAIL("set of a 70-character key added entries"); return;
    }
    if (eai_mem_lite_get(&mem, MEM_KEY_70) != NULL) {
        FAIL("get of a 70-character key found something"); return;
    }
    v = eai_mem_lite_get(&mem, MEM_KEY_63);
    if (!v || strcmp(v, "0.50") != 0) {
        FAIL("70-character key changed the 63-character entry"); return;
    }
    PASS();
}

/* A counter name longer than the stored 63 characters must keep finding the
 * counter it created. */
#define LONG_COUNTER_NAME "inference.errors.model_tinyllama_1_1b_chat_q4_0.backend_cpu.thread_0"

static void test_obs_lite_long_counter_name(void)
{
    TEST(obs_lite_long_counter_name);
    eai_min_obs_lite_t obs;
    eai_min_obs_init(&obs);

    for (int i = 0; i < 3; i++) {
        if (eai_min_obs_counter_inc(&obs, LONG_COUNTER_NAME, 1) != EAI_OK) {
            FAIL("counter_inc failed"); return;
        }
    }
    if (obs.counter_count != 1) { FAIL("each counter_inc created a new counter"); return; }
    if (eai_min_obs_counter_get(&obs, LONG_COUNTER_NAME) != 3) {
        FAIL("counter_get did not return 3"); return;
    }

    eai_min_obs_counter_inc(&obs, "err", 1);
    eai_min_obs_counter_inc(&obs, "errors", 5);
    if (eai_min_obs_counter_get(&obs, "err") != 1 ||
        eai_min_obs_counter_get(&obs, "errors") != 5) {
        FAIL("prefix names were merged"); return;
    }
    PASS();
}

/* A sensor name longer than the stored 63 characters must not be registered
 * as a sensor that eai_sensor_read() can never find. */
#define SENSOR_NAME_63 "board0.i2c1.bme280_0x76.ambient_temperature_degrees_celsius_raw"
#define SENSOR_NAME_70 "board0.i2c1.bme280_0x76.ambient_temperature_degrees_celsius_raw_avg_1s"

static eai_status_t fixed_sensor_read(int sensor_id, float *value, void *user_data)
{
    (void)sensor_id;
    *value = *(const float *)user_data;
    return EAI_OK;
}

static void test_sensor_long_name(void)
{
    TEST(sensor_long_name);
    static eai_sensor_registry_t reg;
    static float reading = 21.5f;
    float v = 0.0f;
    eai_sensor_registry_init(&reg);

    if (strlen(SENSOR_NAME_63) != EAI_SENSOR_NAME_MAX - 1 || strlen(SENSOR_NAME_70) != 70) {
        FAIL("test name lengths are wrong"); return;
    }

    /* The longest name that fits registers once and can be read back. */
    if (eai_sensor_register(&reg, SENSOR_NAME_63, EAI_SENSOR_TEMPERATURE,
                            fixed_sensor_read, &reading) != EAI_OK) {
        FAIL("register of a 63-character name failed"); return;
    }
    if (eai_sensor_register(&reg, SENSOR_NAME_63, EAI_SENSOR_TEMPERATURE,
                            fixed_sensor_read, &reading) == EAI_OK) {
        FAIL("63-character name registered twice"); return;
    }
    if (eai_sensor_read(&reg, SENSOR_NAME_63, &v) != EAI_OK || v != 21.5f) {
        FAIL("63-character name could not be read"); return;
    }

    /* A 70-character name: register must report the failure, not return OK
     * and leave a sensor that read() cannot find (and, on every call, add
     * another one). */
    for (int i = 0; i < 3; i++) {
        if (eai_sensor_register(&reg, SENSOR_NAME_70, EAI_SENSOR_TEMPERATURE,
                                fixed_sensor_read, &reading) != EAI_ERR_INVALID) {
            FAIL("register of a 70-character name returned OK but read() cannot find it");
            return;
        }
    }
    if (reg.count != 1 || eai_sensor_count_active(&reg) != 1) {
        FAIL("register of a 70-character name added sensors"); return;
    }
    if (eai_sensor_find(&reg, SENSOR_NAME_70) != NULL) {
        FAIL("find of a 70-character name found something"); return;
    }
    PASS();
}

static void test_router_mode(void)
{
    TEST(router_mode);
    eai_min_router_t router;
    eai_min_router_init(&router, EAI_ROUTE_LOCAL);

    eai_inference_input_t input = {0};
    input.text = "test input";
    input.text_len = 10;

    eai_route_target_t decision = eai_min_router_decide(&router, &input);
    if (decision != EAI_ROUTE_LOCAL) {
        FAIL("expected EAI_ROUTE_LOCAL for local mode");
        return;
    }
    PASS();
}

/* The minimal build has no TLS. An https:// cloud endpoint used to be
 * downgraded to plain HTTP on port 80 while the "Authorization: Bearer"
 * header was still sent, leaking the API key in cleartext. The router must
 * refuse the request instead. 127.0.0.1 keeps the old behaviour local: it
 * tried 127.0.0.1:80 and returned a connect error, never UNSUPPORTED. */
static void test_cloud_https_not_downgraded(void)
{
    TEST(cloud_https_not_downgraded);
#ifdef EAI_HAS_HOST_SOCKETS
    eai_min_router_t router;
    eai_min_router_init(&router, EAI_ROUTE_CLOUD);
    eai_min_router_set_cloud(&router, "https://127.0.0.1/v1/chat/completions",
                             "sk-test-not-a-real-key");

    eai_inference_input_t in = {0};
    in.text = "hello";
    in.text_len = 5;
    eai_inference_output_t out;
    memset(&out, 0, sizeof(out));

    eai_status_t st = eai_min_router_infer_cloud(&router, &in, &out);
    if (st != EAI_ERR_UNSUPPORTED) {
        char msg[96];
        snprintf(msg, sizeof(msg),
                 "https endpoint must be refused (got status %d, want %d)",
                 (int)st, (int)EAI_ERR_UNSUPPORTED);
        FAIL(msg);
        return;
    }
    if (out.text_len != 0) {
        FAIL("refused request must not produce output");
        return;
    }
#endif
    PASS();
}

/* Issue #43: stub_load_model closed the model FILE twice on the short-read
 * path (fclose after fread, then fclose again in the else branch) -- undefined
 * behavior. The fix removes the second close. A short read is not
 * deterministically triggerable with a regular file, so these pin the
 * observable contract instead: any unreadable/unparseable model falls back
 * to stub mode cleanly (EAI_OK, runtime usable), with no crash or UB.
 * Under ASan the old double-close is caught if the path executes. */
static void write_garbage_file(const char *path, size_t nbytes)
{
    FILE *f = fopen(path, "wb");
    if (!f) { FAIL("could not create garbage model file"); return; }
    for (size_t i = 0; i < nbytes; i++) fputc((int)(i & 0xFF), f);
    fclose(f);
}

static void test_load_model_fallback(const char *label, const char *model_path)
{
    TEST(load_fallback);
    eai_min_runtime_t rt;
    eai_status_t st = eai_min_runtime_create(&rt, EAI_RUNTIME_ONNX);
    if (st != EAI_OK) { FAIL("runtime create failed"); return; }

    eai_model_manifest_t manifest;
    memset(&manifest, 0, sizeof(manifest));
    strncpy(manifest.name, "fallback-test", sizeof(manifest.name) - 1);

    st = eai_min_runtime_load(&rt, model_path, &manifest);
    if (st != EAI_OK) { FAIL("load did not fall back to stub cleanly"); return; }
    if (!rt.base.loaded) { FAIL("runtime not marked loaded after fallback"); return; }

    /* The runtime must still be usable after the fallback. */
    char out[64];
    st = eai_min_runtime_infer(&rt, "hello", out, sizeof(out));
    if (st != EAI_OK) { FAIL("infer failed after fallback load"); return; }

    eai_min_runtime_destroy(&rt);
    printf("(%s) ", label);
    PASS();
}

static void test_load_unparseable_model_falls_back(void)
{
    const char *path = "test_min_garbage.eaim";
    write_garbage_file(path, 1024);
    test_load_model_fallback("unparseable", path);
    remove(path);
}

static void test_load_missing_model_falls_back(void)
{
    test_load_model_fallback("missing", "test_min_does_not_exist.eaim");
}

static void test_load_empty_model_falls_back(void)
{
    const char *path = "test_min_empty.eaim";
    write_garbage_file(path, 0);
    test_load_model_fallback("empty", path);
    remove(path);
}

static void test_load_mismatched_bias_model_falls_back(void)
{
    const char *path = "test_min_bad_bias.eaim";
    FILE *f = fopen(path, "wb");
    if (!f) { FAIL("could not create bad bias model file"); return; }

    uint32_t hdr[8] = {0x4D494145u, 1u, 1u, 2u, 4u, 0u, 0u, 0u};
    /* bias_count = 1 != rows = 4 */
    uint32_t desc[4] = {4u, 2u, 1u, 0u};
    float weights[9] = {0};
    fwrite(hdr, sizeof(uint32_t), 8, f);
    fwrite(desc, sizeof(uint32_t), 4, f);
    fwrite(weights, sizeof(float), 9, f);
    fclose(f);

    test_load_model_fallback("bad-bias", path);
    remove(path);
}

/* After a "CALL:<tool>(...)" reply the agent runs the tool and thinks again.
 * The next prompt has to carry the tool's result: the agent used to rebuild
 * it from the goal alone, so the model never saw the result, asked for the
 * same call again, and the run ended at max_iterations with the model's
 * question unanswered. This scripted model answers only once the prompt
 * contains the result. */
static char agent_prompts[4][EAI_AGENT_PROMPT_MAX];
static int  agent_infer_calls;

static eai_status_t scripted_infer(eai_runtime_t *rt, const eai_inference_input_t *in,
                                   eai_inference_output_t *out)
{
    (void)rt;
    if (agent_infer_calls < 4) {
        snprintf(agent_prompts[agent_infer_calls], sizeof(agent_prompts[0]),
                 "%.*s", (int)in->text_len, in->text);
    }
    agent_infer_calls++;
    const char *reply = strstr(in->text, "Tool clock.now returned: 12:34")
                            ? "It is 12:34."
                            : "CALL:clock.now()";
    snprintf(out->text, sizeof(out->text), "%s", reply);
    out->text_len = strlen(out->text);
    return EAI_OK;
}

static const eai_runtime_ops_t scripted_ops = { .name = "scripted", .infer = scripted_infer };

static eai_status_t clock_now_exec(const eai_kv_t *args, int arg_count,
                                   eai_tool_result_t *result)
{
    (void)args; (void)arg_count;
    snprintf(result->data, sizeof(result->data), "12:34");
    result->len = strlen(result->data);
    return EAI_OK;
}

static void test_agent_tool_result_reaches_model(void)
{
    TEST(agent_tool_result_reaches_model);
    eai_min_runtime_t rt;
    memset(&rt, 0, sizeof(rt));
    rt.base.ops = &scripted_ops;
    rt.base.loaded = true;
    rt.initialized = true;

    eai_tool_registry_t tools;
    eai_tool_registry_init(&tools);
    eai_tool_t clock_tool = {0};
    snprintf(clock_tool.name, sizeof(clock_tool.name), "clock.now");
    clock_tool.exec = clock_now_exec;
    if (eai_tool_register(&tools, &clock_tool) != EAI_OK) { FAIL("tool register failed"); return; }

    eai_min_agent_t agent;
    eai_min_agent_init(&agent, &rt, &tools, NULL);
    agent_infer_calls = 0;
    eai_agent_task_t task = { .goal = "What time is it?", .max_iterations = 6 };

    eai_status_t st = eai_min_agent_run(&agent, &task);
    if (st != EAI_OK) { FAIL("agent run failed"); return; }
    if (agent_infer_calls < 2) { FAIL("agent did not think again after the tool call"); return; }
    if (!strstr(agent_prompts[1], "Tool clock.now returned: 12:34")) {
        FAIL("prompt after the tool call does not contain the tool's result"); return;
    }
    if (strcmp(eai_min_agent_output(&agent), "It is 12:34.") != 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "final output is \"%.100s\" after %d model calls",
                 eai_min_agent_output(&agent), agent_infer_calls);
        FAIL(msg); return;
    }
    if (agent_infer_calls != 2) { FAIL("expected exactly two model calls"); return; }
    if (strstr(agent_prompts[0], "Tool clock.now returned")) {
        FAIL("first prompt must not carry a tool result"); return;
    }
    PASS();
}

/* #101: a failed tool call must reach the model like a successful one.
 * Before the fix the run loop set have_tool_result only on the success
 * branch, so after a tool error the prompt was rebuilt byte-identical and
 * a deterministic model repeated the same CALL: until max_iterations,
 * ending with the raw CALL: line as the output. This scripted model
 * repeats the failing CALL: unless the prompt carries the failure, in
 * which case it stops with a plain answer. */
static char fail_prompts[4][EAI_AGENT_PROMPT_MAX];
static int  fail_infer_calls;
static char fail_tool_call[64];

static eai_status_t fail_scripted_infer(eai_runtime_t *rt, const eai_inference_input_t *in,
                                        eai_inference_output_t *out)
{
    (void)rt;
    if (fail_infer_calls < 4) {
        snprintf(fail_prompts[fail_infer_calls], sizeof(fail_prompts[0]),
                 "%.*s", (int)in->text_len, in->text);
    }
    fail_infer_calls++;
    const char *reply = strstr(in->text, " failed: ")
                            ? "The tool failed, stopping."
                            : fail_tool_call;
    snprintf(out->text, sizeof(out->text), "%s", reply);
    out->text_len = strlen(out->text);
    return EAI_OK;
}

static const eai_runtime_ops_t fail_scripted_ops = { .name = "scripted-fail", .infer = fail_scripted_infer };

static eai_status_t broken_tool_exec(const eai_kv_t *args, int arg_count,
                                     eai_tool_result_t *result)
{
    (void)args; (void)arg_count; (void)result;
    return EAI_ERR_RUNTIME;
}

static void test_agent_tool_failure_reaches_model(void)
{
    TEST(agent_tool_failure_reaches_model);
    eai_min_runtime_t rt;
    memset(&rt, 0, sizeof(rt));
    rt.base.ops = &fail_scripted_ops;
    rt.base.loaded = true;
    rt.initialized = true;

    eai_tool_registry_t tools;
    eai_tool_registry_init(&tools);
    eai_tool_t broken_tool = {0};
    snprintf(broken_tool.name, sizeof(broken_tool.name), "broken.tool");
    broken_tool.exec = broken_tool_exec;
    if (eai_tool_register(&tools, &broken_tool) != EAI_OK) { FAIL("tool register failed"); return; }

    eai_min_agent_t agent;
    eai_min_agent_init(&agent, &rt, &tools, NULL);
    fail_infer_calls = 0;
    snprintf(fail_tool_call, sizeof(fail_tool_call), "CALL:broken.tool()");
    eai_agent_task_t task = { .goal = "Run the broken tool", .max_iterations = 6 };

    eai_status_t st = eai_min_agent_run(&agent, &task);
    if (st != EAI_OK) { FAIL("agent run failed"); return; }
    if (fail_infer_calls != 2) {
        char msg[128];
        snprintf(msg, sizeof(msg), "expected exactly two model calls, got %d", fail_infer_calls);
        FAIL(msg); return;
    }
    if (!strstr(fail_prompts[1], "Tool broken.tool failed: 7")) {
        FAIL("prompt after the failed tool call does not contain the failure"); return;
    }
    if (strcmp(eai_min_agent_output(&agent), "The tool failed, stopping.") != 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "final output is \"%.100s\"", eai_min_agent_output(&agent));
        FAIL(msg); return;
    }
    PASS();
}

static void test_agent_unknown_tool_failure_reaches_model(void)
{
    TEST(agent_unknown_tool_failure_reaches_model);
    eai_min_runtime_t rt;
    memset(&rt, 0, sizeof(rt));
    rt.base.ops = &fail_scripted_ops;
    rt.base.loaded = true;
    rt.initialized = true;

    /* Empty registry: the model asks for a tool that does not exist. */
    eai_tool_registry_t tools;
    eai_tool_registry_init(&tools);

    eai_min_agent_t agent;
    eai_min_agent_init(&agent, &rt, &tools, NULL);
    fail_infer_calls = 0;
    snprintf(fail_tool_call, sizeof(fail_tool_call), "CALL:nosuch.tool()");
    eai_agent_task_t task = { .goal = "Run the unknown tool", .max_iterations = 6 };

    eai_status_t st = eai_min_agent_run(&agent, &task);
    if (st != EAI_OK) { FAIL("agent run failed"); return; }
    if (fail_infer_calls != 2) {
        char msg[128];
        snprintf(msg, sizeof(msg), "expected exactly two model calls, got %d", fail_infer_calls);
        FAIL(msg); return;
    }
    if (!strstr(fail_prompts[1], "Tool nosuch.tool failed: 3")) {
        FAIL("prompt after the unknown tool call does not contain the failure"); return;
    }
    if (strcmp(eai_min_agent_output(&agent), "The tool failed, stopping.") != 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "final output is \"%.100s\"", eai_min_agent_output(&agent));
        FAIL(msg); return;
    }
    PASS();
}

/* Issue #123: security_lite must fail closed. A security check that cannot
 * be performed must refuse, never permit. */

static void test_sec_verify_model_no_hash_fails_closed(void)
{
    TEST(sec_verify_model_no_hash_fails_closed);
    eai_min_security_lite_t sec;
    eai_min_sec_init(&sec, NULL);

    /* No expected hash: the model cannot be verified, so loading it must
     * be refused -- not allowed with a warning. */
    if (eai_min_sec_verify_model(&sec, "model.gguf", NULL) != EAI_ERR_PERMISSION) {
        FAIL("verify_model with NULL hash returned OK (fail-open)");
        return;
    }
    if (sec.model_verified) {
        FAIL("model marked verified without a hash");
        return;
    }
    if (sec.violations == 0) {
        FAIL("unverified model load was not recorded as a violation");
        return;
    }
    PASS();
}

static void test_sec_verify_model_empty_hash_fails_closed(void)
{
    TEST(sec_verify_model_empty_hash_fails_closed);
    eai_min_security_lite_t sec;
    eai_min_sec_init(&sec, NULL);

    if (eai_min_sec_verify_model(&sec, "model.gguf", "") != EAI_ERR_PERMISSION) {
        FAIL("verify_model with empty hash returned OK (fail-open)");
        return;
    }
    if (sec.model_verified) {
        FAIL("model marked verified with an empty hash");
        return;
    }
    PASS();
}

static void test_sec_verify_boot_passes_when_untraced(void)
{
    TEST(sec_verify_boot_passes_when_untraced);
    eai_min_security_lite_t sec;
    eai_min_sec_init(&sec, NULL);

#if defined(__linux__) || defined(_WIN32)
    /* Platforms with a verification backend: an untraced process passes. */
    if (eai_min_sec_verify_boot(&sec) != EAI_OK) {
        FAIL("verify_boot failed on an untraced process");
        return;
    }
    if (!sec.boot_verified) {
        FAIL("boot not marked verified after a passing check");
        return;
    }
#else
    /* No verification backend on this platform: the fail-closed contract
     * (#123) refuses with EAI_ERR_NOT_IMPLEMENTED instead of reporting
     * success for a check that never ran. */
    if (eai_min_sec_verify_boot(&sec) != EAI_ERR_NOT_IMPLEMENTED) {
        FAIL("verify_boot did not refuse on a platform with no backend");
        return;
    }
    if (sec.boot_verified) {
        FAIL("boot marked verified on a platform with no backend");
        return;
    }
#endif
    PASS();
}

#ifdef __linux__
/* A process running under a debugger must fail boot verification (#123):
 * TracerPid != 0 is tamper evidence, not a warning to log and ignore.
 * The child ptraces itself so its TracerPid is non-zero while it runs the
 * check; exit 2 means the sandbox refused the trace, so the parent treats
 * the case as skipped rather than failed. */
static void test_sec_verify_boot_traced_fails_closed(void)
{
    TEST(sec_verify_boot_traced_fails_closed);
    pid_t pid = fork();
    if (pid < 0) { FAIL("fork failed"); return; }
    if (pid == 0) {
        /* Child: become traced, stop so the parent attaches, then run the
         * check while TracerPid is non-zero. */
        if (ptrace(PTRACE_TRACEME, 0, NULL, NULL) != 0) _exit(2);
        raise(SIGSTOP);
        /* Confirm the tracer is attached before running the check. */
        FILE *f = fopen("/proc/self/status", "r");
        int traced = 0;
        if (f) {
            char line[256];
            while (fgets(line, sizeof(line), f)) {
                if (strncmp(line, "TracerPid:", 10) == 0) {
                    traced = atoi(line + 10) != 0;
                    break;
                }
            }
            fclose(f);
        }
        if (!traced) _exit(2);
        eai_min_security_lite_t sec;
        eai_min_sec_init(&sec, NULL);
        _exit(eai_min_sec_verify_boot(&sec) == EAI_OK ? 1 : 0);
    }
    int status = 0;
    /* First waitpid returns when the child stops on SIGSTOP; resume it,
     * then wait for its exit. */
    if (waitpid(pid, &status, 0) < 0) { FAIL("waitpid failed"); return; }
    if (WIFSTOPPED(status)) {
        ptrace(PTRACE_CONT, pid, NULL, NULL);
        if (waitpid(pid, &status, 0) < 0) { FAIL("waitpid failed"); return; }
    }
    if (!WIFEXITED(status)) { FAIL("traced child did not exit normally"); return; }
    if (WEXITSTATUS(status) == 2) {
        printf("(skipped: tracer refused) ");
        PASS();
        return;
    }
    if (WEXITSTATUS(status) != 0) {
        FAIL("verify_boot returned OK while the process was traced (fail-open)");
        return;
    }
    PASS();
}

/* A boot check that cannot read /proc/self/status must refuse (#123):
 * with no file descriptors available fopen fails, so the TracerPid check
 * cannot run -- fail closed, never permit. The child drops its fd limit
 * to zero (RLIMIT_NOFILE) so fopen fails with EMFILE; exit 2 means the
 * limit could not be set, so the parent treats the case as skipped
 * rather than failed. */
static void test_sec_verify_boot_status_unreadable_fails_closed(void)
{
    TEST(sec_verify_boot_status_unreadable_fails_closed);
    pid_t pid = fork();
    if (pid < 0) { FAIL("fork failed"); return; }
    if (pid == 0) {
        /* Child: exhaust the fd limit so fopen("/proc/self/status")
         * fails, then run the check. */
        struct rlimit rl = { 0, 0 };
        if (setrlimit(RLIMIT_NOFILE, &rl) != 0) _exit(2);
        eai_min_security_lite_t sec;
        eai_min_sec_init(&sec, NULL);
        _exit(eai_min_sec_verify_boot(&sec) == EAI_OK ? 1 : 0);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) { FAIL("waitpid failed"); return; }
    if (!WIFEXITED(status)) { FAIL("unreadable-status child did not exit normally"); return; }
    if (WEXITSTATUS(status) == 2) {
        printf("(skipped: rlimit refused) ");
        PASS();
        return;
    }
    if (WEXITSTATUS(status) != 0) {
        FAIL("verify_boot returned OK with /proc/self/status unreadable (fail-open)");
        return;
    }
    PASS();
}
#endif

static int g_spy_unload_calls = 0;
static eai_status_t g_spy_load_status = EAI_OK;
static eai_status_t g_spy_unload_status = EAI_OK;

static eai_status_t spy_load_model(eai_runtime_t *rt, const eai_model_manifest_t *m, const char *p)
{
    (void)m; (void)p;
    if (g_spy_load_status == EAI_OK) {
        rt->ctx = (void *)(uintptr_t)0x1;
    }
    return g_spy_load_status;
}

static eai_status_t spy_unload_model(eai_runtime_t *rt)
{
    g_spy_unload_calls++;
    if (g_spy_unload_status != EAI_OK) {
        return g_spy_unload_status;
    }
    rt->ctx = NULL;
    return EAI_OK;
}

static const eai_runtime_ops_t spy_ops = {
    .name         = "spy",
    .load_model   = spy_load_model,
    .unload_model = spy_unload_model,
};

static bool write_valid_eaim_file(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    uint32_t hdr[8] = {0x4D494145u, 1u, 1u, 2u, 2u, 6u, 0u, 0u};
    uint32_t desc[4] = {2u, 2u, 2u, 0u};
    float weights[6] = {0.5f, 0.5f, 0.1f, 0.1f, 0.2f, 0.0f};
    bool ok = (fwrite(hdr, sizeof(uint32_t), 8, f) == 8 &&
               fwrite(desc, sizeof(uint32_t), 4, f) == 4 &&
               fwrite(weights, sizeof(float), 6, f) == 6);
    fclose(f);
    return ok;
}

static void test_min_runtime_infer_bounds_and_null_guards(void)
{
    TEST(min_runtime_infer_bounds_and_null_guards);
    char buf[64];
    eai_min_runtime_t rt;
    memset(&rt, 0, sizeof(rt));

    if (eai_min_runtime_infer(NULL, "hi", buf, sizeof(buf)) != EAI_ERR_INVALID ||
        eai_min_runtime_infer(&rt, "hi", buf, sizeof(buf)) != EAI_ERR_RUNTIME) {
        FAIL("did not reject NULL or uninitialized runtime");
        return;
    }

    if (eai_min_runtime_create(&rt, EAI_RUNTIME_CUSTOM) != EAI_OK) {
        FAIL("runtime create failed");
        return;
    }
    if (eai_min_runtime_infer(&rt, "hi", buf, sizeof(buf)) != EAI_ERR_RUNTIME) {
        eai_min_runtime_destroy(&rt);
        FAIL("unloaded runtime did not return EAI_ERR_RUNTIME");
        return;
    }

    eai_model_manifest_t manifest;
    memset(&manifest, 0, sizeof(manifest));
    strncpy(manifest.name, "bounds-test", sizeof(manifest.name) - 1);
    if (eai_min_runtime_load(&rt, "bounds_missing.eaim", &manifest) != EAI_OK) {
        eai_min_runtime_destroy(&rt);
        FAIL("fallback load failed");
        return;
    }

    uint8_t canary[64];
    memset(canary, 0xAA, sizeof(canary));
    if (eai_min_runtime_infer(&rt, NULL, buf, sizeof(buf)) != EAI_ERR_INVALID ||
        eai_min_runtime_infer(&rt, "hi", NULL, sizeof(buf)) != EAI_ERR_INVALID ||
        eai_min_runtime_infer(&rt, "hi", (char *)canary, 0) != EAI_ERR_INVALID) {
        eai_min_runtime_destroy(&rt);
        FAIL("NULL prompt/output or output_size==0 was not rejected");
        return;
    }
    for (size_t i = 0; i < sizeof(canary); i++) {
        if (canary[i] != 0xAA) {
            eai_min_runtime_destroy(&rt);
            FAIL("output_size==0 wrote past zero-capacity buffer");
            return;
        }
    }

    /* output_size == 1 writes only the NUL terminator without overflowing canary[1..63]. */
    if (eai_min_runtime_infer(&rt, "hi", (char *)canary, 1) != EAI_OK || canary[0] != '\0') {
        eai_min_runtime_destroy(&rt);
        FAIL("output_size==1 did not terminate cleanly");
        return;
    }
    for (size_t i = 1; i < sizeof(canary); i++) {
        if (canary[i] != 0xAA) {
            eai_min_runtime_destroy(&rt);
            FAIL("output_size==1 overwrote past index 0");
            return;
        }
    }

    char tiny[8];
    if (eai_min_runtime_infer(&rt, "hi", tiny, sizeof(tiny)) != EAI_OK || strlen(tiny) != 7) {
        eai_min_runtime_destroy(&rt);
        FAIL("small buffer truncation failed");
        return;
    }

    eai_min_runtime_destroy(&rt);
    PASS();
}

static void test_min_runtime_reload_and_stub_ops_guards(void)
{
    TEST(min_runtime_reload_and_stub_ops_guards);
    const char *path1 = "test_min_reload_1.eaim";
    const char *path2 = "test_min_reload_2.eaim";
    const char *missing = "test_min_reload_missing.eaim";
    const char *fail_msg = NULL;
    eai_min_runtime_t rt;
    eai_runtime_t crt;
    bool rt_created = false;
    bool crt_inited = false;

    memset(&rt, 0, sizeof(rt));
    memset(&crt, 0, sizeof(crt));

    if (!write_valid_eaim_file(path1) || !write_valid_eaim_file(path2)) {
        fail_msg = "could not create temporary .eaim fixture files";
        goto cleanup;
    }

    eai_model_manifest_t manifest;
    memset(&manifest, 0, sizeof(manifest));
    strncpy(manifest.name, "reload-test", sizeof(manifest.name) - 1);

    if (eai_min_runtime_create(&rt, EAI_RUNTIME_CUSTOM) != EAI_OK) {
        fail_msg = "runtime create failed";
        goto cleanup;
    }
    rt_created = true;

    if (eai_min_runtime_load(&rt, path1, &manifest) != EAI_OK ||
        rt.base.ctx == NULL ||
        rt.model_path != path1) {
        fail_msg = "initial binary model load failed";
        goto cleanup;
    }

    char out[64];
    if (eai_min_runtime_infer(&rt, "hi", out, sizeof(out)) != EAI_OK ||
        strncmp(out, "class=", 6) != 0) {
        fail_msg = "binary model inference failed";
        goto cleanup;
    }

    /* Reload with another binary model, then with stub fallback: no leaked ctx across reloads. */
    if (eai_min_runtime_load(&rt, path2, &manifest) != EAI_OK || rt.base.ctx == NULL ||
        eai_min_runtime_load(&rt, missing, &manifest) != EAI_OK || rt.base.ctx != NULL ||
        rt.model_path != missing) {
        fail_msg = "reload or stub fallback failed";
        goto cleanup;
    }

    /* Failed load before unload preserves existing rt.model_path. */
    if (eai_min_runtime_load(&rt, "bad.eaim", NULL) != EAI_ERR_INVALID ||
        rt.model_path != missing || !rt.base.loaded) {
        fail_msg = "invalid load mutated model_path or unloaded runtime";
        goto cleanup;
    }

    /* If unload succeeds and the replacement load fails (leaving !base.loaded), model_path clears to NULL. */
    rt.base.ops = &spy_ops;
    g_spy_unload_calls = 0;
    g_spy_unload_status = EAI_OK;
    g_spy_load_status = EAI_ERR_IO;
    if (eai_min_runtime_load(&rt, "next.eaim", &manifest) != EAI_ERR_IO ||
        rt.base.loaded || rt.model_path != NULL) {
        rt.base.ops = &eai_runtime_stub_ops;
        fail_msg = "failed replacement load left stale model_path";
        goto cleanup;
    }
    rt.base.ops = &eai_runtime_stub_ops;

    /* Direct eai_runtime_load/unload contract: failing unload keeps loaded & manifest intact. */
    g_spy_unload_calls = 0;
    g_spy_load_status = EAI_OK;
    g_spy_unload_status = EAI_OK;
    if (eai_runtime_init(&crt, &spy_ops) != EAI_OK) {
        fail_msg = "spy eai_runtime_init failed";
        goto cleanup;
    }
    crt_inited = true;

    if (eai_runtime_load(&crt, &manifest, "m1") != EAI_OK ||
        g_spy_unload_calls != 0 ||
        eai_runtime_load(&crt, &manifest, "m2") != EAI_OK ||
        g_spy_unload_calls != 1) {
        fail_msg = "eai_runtime_load did not unload prior model on reload";
        goto cleanup;
    }

    g_spy_unload_status = EAI_ERR_IO;
    if (eai_runtime_load(&crt, &manifest, "m3") != EAI_ERR_IO ||
        g_spy_unload_calls != 2 ||
        !crt.loaded ||
        strcmp(crt.manifest.name, "reload-test") != 0) {
        fail_msg = "failed unload cleared loaded or manifest state";
        goto cleanup;
    }

    /* Recovery: retry once unload succeeds, then verify failed load_model clears state cleanly. */
    g_spy_unload_status = EAI_OK;
    g_spy_load_status = EAI_ERR_IO;
    if (eai_runtime_load(&crt, &manifest, "m3") != EAI_ERR_IO ||
        g_spy_unload_calls != 3 || crt.loaded || crt.ctx != NULL) {
        fail_msg = "failed reload left stale loaded state";
        goto cleanup;
    }

    /* Direct stub_ops NULL guards. */
    eai_inference_input_t in = {0};
    eai_inference_output_t iout;
    if (eai_runtime_stub_ops.init(NULL) != EAI_ERR_INVALID ||
        eai_runtime_stub_ops.load_model(NULL, &manifest, "x") != EAI_ERR_INVALID ||
        eai_runtime_stub_ops.infer(NULL, &in, &iout) != EAI_ERR_INVALID ||
        eai_runtime_stub_ops.unload_model(NULL) != EAI_ERR_INVALID) {
        fail_msg = "stub ops did not reject NULL arguments";
        goto cleanup;
    }
    eai_runtime_stub_ops.shutdown(NULL);

cleanup:
    if (crt_inited) {
        g_spy_unload_status = EAI_OK;
        eai_runtime_shutdown(&crt);
    }
    if (rt_created) eai_min_runtime_destroy(&rt);
    remove(path1);
    remove(path2);
    if (fail_msg) {
        FAIL(fail_msg);
        return;
    }
    PASS();
}

/* Issue #150: lock down eai_min_update_verify() return-code contract.
 * NIST FIPS 180-4 SHA-256("abc"). */
#define UPDATE_TEST_ABC_SHA256 \
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
#define UPDATE_TEST_ABC_SHA256_UPPER \
    "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"

static bool file_equals_bytes(const char *path, const char *expected, size_t len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char buf[64];
    bool ok = (len <= sizeof(buf) && fread(buf, 1, len, f) == len &&
               memcmp(buf, expected, len) == 0 && fgetc(f) == EOF && !ferror(f));
    fclose(f);
    return ok;
}

/* Create a uniquely named test fixture using C11 exclusive-create ("wbx")
 * so concurrent runs cannot collide and pre-existing files are never
 * truncated. Matches the convention in test_formats_extended.c and
 * test_convert.c. On success, out holds the created path that the caller owns
 * and must remove(); on failure, out[0] is set to '\0'. */
static bool write_unique_update_fixture(const char *tag, char *out, size_t outsz,
                                        const char *data, size_t len)
{
    static unsigned counter = 0;
    for (int attempt = 0; attempt < 1000; attempt++) {
        int n = snprintf(out, outsz, "%s.%llu.%u.tmp", tag,
                         (unsigned long long)time(NULL), counter++);
        if (n < 0 || (size_t)n >= outsz) {
            out[0] = '\0';
            return false;
        }
        FILE *f = fopen(out, "wbx");
        if (!f) continue;
        bool ok = (len == 0 || fwrite(data, 1, len, f) == len);
        if (fclose(f) != 0) ok = false;
        if (!ok) {
            remove(out);
            out[0] = '\0';
        }
        return ok;
    }
    out[0] = '\0';
    return false;
}

static void test_update_verify_null(void)
{
    TEST(update_verify_null);
    if (eai_min_update_verify(NULL) != EAI_ERR_INVALID) {
        FAIL("verify(NULL) did not return EAI_ERR_INVALID");
        return;
    }
    PASS();
}

static void test_update_verify_empty_hash(void)
{
    TEST(update_verify_empty_hash);
    eai_min_update_t upd;

    if (eai_min_update_init(&upd) != EAI_OK ||
        eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, "missing_unused.bin", "") != EAI_OK) {
        FAIL("init/prepare with empty hash failed");
        return;
    }
    if (eai_min_update_verify(&upd) != EAI_ERR_SIGNATURE ||
        upd.state != EAI_UPDATE_FAILED ||
        upd.signature_valid) {
        FAIL("empty hash did not return EAI_ERR_SIGNATURE with FAILED state");
        return;
    }

    if (eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, "missing_unused.bin", NULL) != EAI_OK) {
        FAIL("prepare with NULL hash failed");
        return;
    }
    if (eai_min_update_verify(&upd) != EAI_ERR_SIGNATURE ||
        upd.state != EAI_UPDATE_FAILED ||
        upd.signature_valid) {
        FAIL("NULL hash did not return EAI_ERR_SIGNATURE with FAILED state");
        return;
    }
    PASS();
}

static void test_update_verify_missing_file(void)
{
    TEST(update_verify_missing_file);
    char path[256];
    eai_min_update_t upd;

    /* Reserve a unique path via "wbx" and immediately remove it so we test a
     * guaranteed-absent path without removing any unrelated file. */
    if (!write_unique_update_fixture("test_min_update_missing", path, sizeof(path), "", 0)) {
        FAIL("could not reserve unique missing-file path");
        return;
    }
    if (remove(path) != 0) {
        FAIL("could not remove reserved temp path");
        return;
    }
    if (eai_min_update_init(&upd) != EAI_OK ||
        eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, path, UPDATE_TEST_ABC_SHA256) != EAI_OK) {
        FAIL("init/prepare for missing file failed");
        return;
    }
    if (eai_min_update_verify(&upd) != EAI_ERR_NOT_FOUND ||
        upd.state != EAI_UPDATE_FAILED ||
        upd.signature_valid) {
        FAIL("missing file did not return EAI_ERR_NOT_FOUND with FAILED state");
        return;
    }
    PASS();
}

static void test_update_verify_hash_mismatch(void)
{
    TEST(update_verify_hash_mismatch);
    char path[256] = {0};
    const char *wrong_hash =
        "0000000000000000000000000000000000000000000000000000000000000000";
    const char *fail_msg = NULL;
    eai_min_update_t upd;

    if (!write_unique_update_fixture("test_min_update_mismatch", path, sizeof(path), "abc", 3)) {
        fail_msg = "could not create temp update fixture";
        goto cleanup;
    }
    if (eai_min_update_init(&upd) != EAI_OK ||
        eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, path, wrong_hash) != EAI_OK) {
        fail_msg = "init/prepare failed";
        goto cleanup;
    }
    /* Prove verify() actively clears signature_valid rather than relying on prepare(). */
    upd.signature_valid = true;
    if (eai_min_update_verify(&upd) != EAI_ERR_PERMISSION ||
        upd.state != EAI_UPDATE_FAILED ||
        upd.signature_valid) {
        fail_msg = "hash mismatch did not return EAI_ERR_PERMISSION and clear signature_valid";
        goto cleanup;
    }
    if (strcmp(upd.computed_hash, UPDATE_TEST_ABC_SHA256) != 0) {
        fail_msg = "computed SHA-256 did not match expected digest for 'abc'";
        goto cleanup;
    }

cleanup:
    if (path[0] != '\0') remove(path);
    if (fail_msg) { FAIL(fail_msg); return; }
    PASS();
}

static void test_update_verify_hash_match(void)
{
    TEST(update_verify_hash_match);
    char path[256] = {0};
    const char *fail_msg = NULL;
    eai_min_update_t upd;

    if (!write_unique_update_fixture("test_min_update_match", path, sizeof(path), "abc", 3)) {
        fail_msg = "could not create temp update fixture";
        goto cleanup;
    }
    if (eai_min_update_init(&upd) != EAI_OK ||
        eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, path, UPDATE_TEST_ABC_SHA256) != EAI_OK) {
        fail_msg = "init/prepare failed";
        goto cleanup;
    }
    if (eai_min_update_verify(&upd) != EAI_OK ||
        upd.state != EAI_UPDATE_APPLYING ||
        !upd.signature_valid) {
        fail_msg = "matching hash did not return EAI_OK with APPLYING state";
        goto cleanup;
    }
    if (strcmp(upd.computed_hash, UPDATE_TEST_ABC_SHA256) != 0) {
        fail_msg = "computed SHA-256 did not match expected digest for 'abc'";
        goto cleanup;
    }

cleanup:
    if (path[0] != '\0') remove(path);
    if (fail_msg) { FAIL(fail_msg); return; }
    PASS();
}

static void test_update_verify_reverify_missing_clears_flag(void)
{
    TEST(update_verify_reverify_missing_clears_flag);
    char path[256] = {0};
    const char *fail_msg = NULL;
    eai_min_update_t upd;

    if (!write_unique_update_fixture("test_min_update_reverify_missing", path, sizeof(path),
                                     "abc", 3)) {
        fail_msg = "could not create temp update fixture";
        goto cleanup;
    }
    if (eai_min_update_init(&upd) != EAI_OK ||
        eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, path, UPDATE_TEST_ABC_SHA256) != EAI_OK) {
        fail_msg = "init/prepare failed";
        goto cleanup;
    }
    if (eai_min_update_verify(&upd) != EAI_OK ||
        upd.state != EAI_UPDATE_APPLYING ||
        !upd.signature_valid) {
        fail_msg = "initial verification did not succeed with signature_valid == true";
        goto cleanup;
    }
    if (remove(path) != 0) {
        fail_msg = "could not remove temp update fixture before re-verification";
        goto cleanup;
    }
    path[0] = '\0';
    if (eai_min_update_verify(&upd) != EAI_ERR_NOT_FOUND ||
        upd.state != EAI_UPDATE_FAILED ||
        upd.signature_valid) {
        fail_msg = "re-verify on missing file did not return EAI_ERR_NOT_FOUND and clear signature_valid";
        goto cleanup;
    }

cleanup:
    if (path[0] != '\0') remove(path);
    if (fail_msg) { FAIL(fail_msg); return; }
    PASS();
}

static void test_update_verify_reverify_empty_hash_clears_flag(void)
{
    TEST(update_verify_reverify_empty_hash_clears_flag);
    char path[256] = {0};
    const char *fail_msg = NULL;
    eai_min_update_t upd;

    if (!write_unique_update_fixture("test_min_update_reverify_empty", path, sizeof(path),
                                     "abc", 3)) {
        fail_msg = "could not create temp update fixture";
        goto cleanup;
    }
    if (eai_min_update_init(&upd) != EAI_OK ||
        eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, path, UPDATE_TEST_ABC_SHA256) != EAI_OK) {
        fail_msg = "init/prepare failed";
        goto cleanup;
    }
    if (eai_min_update_verify(&upd) != EAI_OK ||
        upd.state != EAI_UPDATE_APPLYING ||
        !upd.signature_valid) {
        fail_msg = "initial verification did not succeed with signature_valid == true";
        goto cleanup;
    }
    upd.expected_hash[0] = '\0';
    if (eai_min_update_verify(&upd) != EAI_ERR_SIGNATURE ||
        upd.state != EAI_UPDATE_FAILED ||
        upd.signature_valid) {
        fail_msg = "re-verify with empty hash did not return EAI_ERR_SIGNATURE and clear signature_valid";
        goto cleanup;
    }

cleanup:
    if (path[0] != '\0') remove(path);
    if (fail_msg) { FAIL(fail_msg); return; }
    PASS();
}

static void test_update_verify_uppercase_hash_mismatch(void)
{
    TEST(update_verify_uppercase_hash_mismatch);
    char path[256] = {0};
    const char *fail_msg = NULL;
    eai_min_update_t upd;

    if (!write_unique_update_fixture("test_min_update_upper", path, sizeof(path), "abc", 3)) {
        fail_msg = "could not create temp update fixture";
        goto cleanup;
    }
    if (eai_min_update_init(&upd) != EAI_OK ||
        eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, path, UPDATE_TEST_ABC_SHA256_UPPER) != EAI_OK) {
        fail_msg = "init/prepare failed";
        goto cleanup;
    }
    if (eai_min_update_verify(&upd) != EAI_ERR_PERMISSION ||
        upd.state != EAI_UPDATE_FAILED ||
        upd.signature_valid) {
        fail_msg = "uppercase hash did not return EAI_ERR_PERMISSION with FAILED state";
        goto cleanup;
    }
    if (strcmp(upd.computed_hash, UPDATE_TEST_ABC_SHA256) != 0) {
        fail_msg = "computed SHA-256 did not match lowercase digest for 'abc'";
        goto cleanup;
    }

cleanup:
    if (path[0] != '\0') remove(path);
    if (fail_msg) { FAIL(fail_msg); return; }
    PASS();
}

static void test_update_apply_rejected_after_failed_verify(void)
{
    TEST(update_apply_rejected_after_failed_verify);
    char pending_path[256] = {0};
    char target_path[256] = {0};
    const char *wrong_hash =
        "0000000000000000000000000000000000000000000000000000000000000000";
    const char *pending_data = "new-payload";
    const char *target_data = "existing-target";
    const char *fail_msg = NULL;
    eai_min_update_t upd;

    if (!write_unique_update_fixture("test_min_update_pending", pending_path, sizeof(pending_path),
                                     pending_data, strlen(pending_data)) ||
        !write_unique_update_fixture("test_min_update_target", target_path, sizeof(target_path),
                                     target_data, strlen(target_data))) {
        fail_msg = "could not create temp update fixtures";
        goto cleanup;
    }
    if (eai_min_update_init(&upd) != EAI_OK ||
        eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, pending_path, wrong_hash) != EAI_OK) {
        fail_msg = "init/prepare failed";
        goto cleanup;
    }
    if (eai_min_update_verify(&upd) != EAI_ERR_PERMISSION ||
        upd.state != EAI_UPDATE_FAILED ||
        upd.signature_valid) {
        fail_msg = "expected hash mismatch verification failure";
        goto cleanup;
    }
    if (eai_min_update_apply(&upd, target_path) != EAI_ERR_SIGNATURE ||
        upd.state != EAI_UPDATE_FAILED ||
        upd.signature_valid) {
        fail_msg = "apply after failed verify did not return EAI_ERR_SIGNATURE with FAILED state";
        goto cleanup;
    }
    if (!file_equals_bytes(target_path, target_data, strlen(target_data))) {
        fail_msg = "target file was modified after rejected apply";
        goto cleanup;
    }
    if (!file_equals_bytes(pending_path, pending_data, strlen(pending_data))) {
        fail_msg = "pending file was missing or modified after rejected apply";
        goto cleanup;
    }

cleanup:
    if (pending_path[0] != '\0') remove(pending_path);
    if (target_path[0] != '\0') remove(target_path);
    if (fail_msg) { FAIL(fail_msg); return; }
    PASS();
}

static void test_update_apply_rejects_unverified_and_bad_states(void)
{
    TEST(update_apply_rejects_unverified_and_bad_states);
    char pending_path[256] = {0};
    char target_path[256] = {0};
    const char *pending_data = "new-payload";
    const char *target_data = "existing-target";
    const char *fail_msg = NULL;
    eai_min_update_t upd;

    if (!write_unique_update_fixture("test_min_update_guard_p", pending_path, sizeof(pending_path),
                                     pending_data, strlen(pending_data)) ||
        !write_unique_update_fixture("test_min_update_guard_t", target_path, sizeof(target_path),
                                     target_data, strlen(target_data))) {
        fail_msg = "could not create temp update fixtures";
        goto cleanup;
    }

    /* IDLE and DOWNLOADING remain EAI_ERR_INVALID (unrelated lifecycle states). */
    if (eai_min_update_init(&upd) != EAI_OK ||
        eai_min_update_apply(&upd, target_path) != EAI_ERR_INVALID ||
        upd.state != EAI_UPDATE_IDLE) {
        fail_msg = "apply in IDLE did not return EAI_ERR_INVALID without changing state";
        goto cleanup;
    }
    if (eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, pending_path, UPDATE_TEST_ABC_SHA256) != EAI_OK ||
        eai_min_update_apply(&upd, target_path) != EAI_ERR_INVALID ||
        upd.state != EAI_UPDATE_DOWNLOADING) {
        fail_msg = "apply in DOWNLOADING did not return EAI_ERR_INVALID without changing state";
        goto cleanup;
    }

    /* Forged APPLYING state with signature_valid == false must return EAI_ERR_SIGNATURE. */
    upd.state = EAI_UPDATE_APPLYING;
    upd.signature_valid = false;
    if (eai_min_update_apply(&upd, target_path) != EAI_ERR_SIGNATURE ||
        upd.state != EAI_UPDATE_APPLYING ||
        upd.signature_valid) {
        fail_msg = "forged APPLYING without signature_valid did not return EAI_ERR_SIGNATURE";
        goto cleanup;
    }

    /* VERIFYING is no longer accepted even if signature_valid is forced true. */
    upd.state = EAI_UPDATE_VERIFYING;
    upd.signature_valid = true;
    if (eai_min_update_apply(&upd, target_path) != EAI_ERR_INVALID ||
        upd.state != EAI_UPDATE_VERIFYING) {
        fail_msg = "apply in VERIFYING did not return EAI_ERR_INVALID without changing state";
        goto cleanup;
    }

    if (!file_equals_bytes(target_path, target_data, strlen(target_data)) ||
        !file_equals_bytes(pending_path, pending_data, strlen(pending_data))) {
        fail_msg = "files were modified after rejected apply calls";
        goto cleanup;
    }

cleanup:
    if (pending_path[0] != '\0') remove(pending_path);
    if (target_path[0] != '\0') remove(target_path);
    if (fail_msg) { FAIL(fail_msg); return; }
    PASS();
}

static void test_update_verify_and_apply_valid(void)
{
    TEST(update_verify_and_apply_valid);
    char pending_path[256] = {0};
    char target_path[256] = {0};
    const char *fail_msg = NULL;
    eai_min_update_t upd;

    if (!write_unique_update_fixture("test_min_apply_pending", pending_path, sizeof(pending_path),
                                     "abc", 3) ||
        !write_unique_update_fixture("test_min_apply_target", target_path, sizeof(target_path),
                                     "old", 3)) {
        fail_msg = "could not create temp update fixtures";
        goto cleanup;
    }
    if (eai_min_update_init(&upd) != EAI_OK ||
        eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, pending_path, UPDATE_TEST_ABC_SHA256) != EAI_OK) {
        fail_msg = "init/prepare failed";
        goto cleanup;
    }
    if (eai_min_update_verify(&upd) != EAI_OK ||
        upd.state != EAI_UPDATE_APPLYING ||
        !upd.signature_valid) {
        fail_msg = "valid verify did not return EAI_OK with APPLYING state and signature_valid == true";
        goto cleanup;
    }
    if (eai_min_update_apply(&upd, target_path) != EAI_OK) {
        fail_msg = "apply after valid verify did not return EAI_OK";
        goto cleanup;
    }
    if (upd.state != EAI_UPDATE_DONE) {
        fail_msg = "state was not EAI_UPDATE_DONE after apply";
        goto cleanup;
    }
    if (!file_equals_bytes(target_path, "abc", 3)) {
        fail_msg = "target file contents did not match 'abc' after apply";
        goto cleanup;
    }
    /* Current implementation leaves signature_valid unchanged (true) after apply(). */
    if (!upd.signature_valid) {
        fail_msg = "signature_valid unexpectedly cleared after valid apply";
        goto cleanup;
    }

cleanup:
    if (pending_path[0] != '\0') remove(pending_path);
    if (target_path[0] != '\0') remove(target_path);
    if (fail_msg) { FAIL(fail_msg); return; }
    PASS();
}

#ifdef EAI_TEST_MIN_POSIX
/* Issue #150 / PR #416: verify the cross-filesystem copy fallback in
 * eai_min_update_apply() checks ferror(src) instead of installing an empty
 * temp file over the target. Using a directory as pending_path against an
 * existing regular target file makes rename() fail into the copy fallback;
 * on POSIX, fopen(dir, "rb") succeeds and fread() fails with EISDIR. */
static void test_update_apply_copy_read_error_preserves_target(void)
{
    TEST(update_apply_copy_read_error_preserves_target);
    char dir_path[256] = {0};
    char target_path[256] = {0};
    char tmp_path[EAI_UPDATE_PATH_MAX + 8] = {0};
    const char *target_data = "existing-target";
    const char *fail_msg = NULL;
    const char *skip_msg = NULL;
    bool dir_created = false;
    eai_min_update_t upd;

    if (!write_unique_update_fixture("test_min_apply_readerr_d", dir_path, sizeof(dir_path), "", 0)) {
        fail_msg = "could not reserve unique directory path";
        goto cleanup;
    }
    if (remove(dir_path) != 0) {
        fail_msg = "could not replace reserved file with temporary directory";
        goto cleanup;
    }
    if (mkdir(dir_path, 0700) != 0) {
        dir_path[0] = '\0';
        fail_msg = "could not create temporary directory fixture";
        goto cleanup;
    }
    dir_created = true;

    FILE *probe = fopen(dir_path, "rb");
    if (!probe) {
        skip_msg = "fopen on dir refused";
        goto cleanup;
    }
    unsigned char byte;
    size_t pn = fread(&byte, 1, 1, probe);
    int perr = ferror(probe);
    fclose(probe);
    if (pn != 0 || perr == 0) {
        skip_msg = "fread on dir did not set ferror";
        goto cleanup;
    }

    if (!write_unique_update_fixture("test_min_apply_readerr_t", target_path, sizeof(target_path),
                                     target_data, strlen(target_data))) {
        fail_msg = "could not create target fixture";
        goto cleanup;
    }
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", target_path);

    if (eai_min_update_init(&upd) != EAI_OK) {
        fail_msg = "init failed";
        goto cleanup;
    }
    strncpy(upd.pending_path, dir_path, EAI_UPDATE_PATH_MAX - 1);
    upd.pending_path[EAI_UPDATE_PATH_MAX - 1] = '\0';
    upd.state = EAI_UPDATE_APPLYING;
    upd.signature_valid = true;

    if (eai_min_update_apply(&upd, target_path) != EAI_ERR_IO ||
        upd.state != EAI_UPDATE_FAILED) {
        fail_msg = "copy read error did not return EAI_ERR_IO with FAILED state";
        goto cleanup;
    }
    if (!file_equals_bytes(target_path, target_data, strlen(target_data))) {
        fail_msg = "target file was modified after copy read error";
        goto cleanup;
    }
    FILE *leftover = fopen(tmp_path, "rb");
    if (leftover) {
        fclose(leftover);
        fail_msg = "temp file was not removed after copy read error";
        goto cleanup;
    }

cleanup:
    if (tmp_path[0] != '\0') remove(tmp_path);
    if (target_path[0] != '\0') remove(target_path);
    if (dir_created) rmdir(dir_path);
    else if (dir_path[0] != '\0') remove(dir_path);
    if (fail_msg) { FAIL(fail_msg); return; }
    if (skip_msg) { SKIP(skip_msg); return; }
    PASS();
}

/* PR #416 review fix: verify the copy fallback does not remove target_path
 * before rename() succeeds. Using an empty directory as target_path against a
 * regular pending file makes both the initial rename() and the copy-fallback
 * rename(tmp_path, target_path) fail on POSIX (EISDIR). If target_path were
 * removed first, remove(empty_dir) would succeed and rename() would replace
 * the directory with a regular file. */
static void test_update_apply_copy_replace_failure_preserves_target(void)
{
    TEST(update_apply_copy_replace_failure_preserves_target);
    char pending_path[256] = {0};
    char target_path[256] = {0};
    char tmp_path[EAI_UPDATE_PATH_MAX + 8] = {0};
    const char *pending_data = "new-payload";
    const char *fail_msg = NULL;
    bool target_dir_created = false;
    eai_min_update_t upd;
    struct stat st;

    if (!write_unique_update_fixture("test_min_apply_replerr_p", pending_path, sizeof(pending_path),
                                     pending_data, strlen(pending_data))) {
        fail_msg = "could not create pending fixture";
        goto cleanup;
    }
    if (!write_unique_update_fixture("test_min_apply_replerr_t", target_path, sizeof(target_path), "", 0)) {
        fail_msg = "could not reserve unique target directory path";
        goto cleanup;
    }
    if (remove(target_path) != 0) {
        fail_msg = "could not replace reserved file with temporary target directory";
        goto cleanup;
    }
    if (mkdir(target_path, 0700) != 0) {
        target_path[0] = '\0';
        fail_msg = "could not create temporary target directory fixture";
        goto cleanup;
    }
    target_dir_created = true;
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", target_path);

    if (eai_min_update_init(&upd) != EAI_OK) {
        fail_msg = "init failed";
        goto cleanup;
    }
    strncpy(upd.pending_path, pending_path, EAI_UPDATE_PATH_MAX - 1);
    upd.pending_path[EAI_UPDATE_PATH_MAX - 1] = '\0';
    upd.state = EAI_UPDATE_APPLYING;
    upd.signature_valid = true;

    if (eai_min_update_apply(&upd, target_path) != EAI_ERR_IO ||
        upd.state != EAI_UPDATE_FAILED) {
        fail_msg = "copy replace failure did not return EAI_ERR_IO with FAILED state";
        goto cleanup;
    }
    if (stat(target_path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        fail_msg = "target directory was removed or replaced after failed replacement";
        goto cleanup;
    }
    if (!file_equals_bytes(pending_path, pending_data, strlen(pending_data))) {
        fail_msg = "pending file was modified or removed after failed replacement";
        goto cleanup;
    }
    FILE *leftover = fopen(tmp_path, "rb");
    if (leftover) {
        fclose(leftover);
        fail_msg = "temp file was not removed after failed replacement";
        goto cleanup;
    }

cleanup:
    if (tmp_path[0] != '\0') remove(tmp_path);
    if (pending_path[0] != '\0') remove(pending_path);
    if (target_dir_created) rmdir(target_path);
    else if (target_path[0] != '\0') remove(target_path);
    if (fail_msg) { FAIL(fail_msg); return; }
    PASS();
}

/* PR #416 audit fix: verify eai_min_update_verify() returns EAI_ERR_IO on
 * read errors instead of looping forever on while (!feof(f)). Using a
 * directory as pending_path triggers ferror() with feof() == 0 on POSIX. */
static void test_update_verify_read_error_returns_io(void)
{
    TEST(update_verify_read_error_returns_io);
    char dir_path[256] = {0};
    const char *fail_msg = NULL;
    const char *skip_msg = NULL;
    bool dir_created = false;
    eai_min_update_t upd;

    if (!write_unique_update_fixture("test_min_verify_readerr_d", dir_path, sizeof(dir_path), "", 0)) {
        fail_msg = "could not reserve unique directory path";
        goto cleanup;
    }
    if (remove(dir_path) != 0) {
        fail_msg = "could not replace reserved file with temporary directory";
        goto cleanup;
    }
    if (mkdir(dir_path, 0700) != 0) {
        dir_path[0] = '\0';
        fail_msg = "could not create temporary directory fixture";
        goto cleanup;
    }
    dir_created = true;

    FILE *probe = fopen(dir_path, "rb");
    if (!probe) {
        skip_msg = "fopen on dir refused";
        goto cleanup;
    }
    unsigned char byte;
    size_t pn = fread(&byte, 1, 1, probe);
    int perr = ferror(probe);
    fclose(probe);
    if (pn != 0 || perr == 0) {
        skip_msg = "fread on dir did not set ferror";
        goto cleanup;
    }

    if (eai_min_update_init(&upd) != EAI_OK ||
        eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, dir_path, UPDATE_TEST_ABC_SHA256) != EAI_OK) {
        fail_msg = "init/prepare failed";
        goto cleanup;
    }
    upd.signature_valid = true;

    if (eai_min_update_verify(&upd) != EAI_ERR_IO ||
        upd.state != EAI_UPDATE_FAILED ||
        upd.signature_valid) {
        fail_msg = "verify read error did not return EAI_ERR_IO with FAILED state and cleared signature_valid";
        goto cleanup;
    }

cleanup:
    if (dir_created) rmdir(dir_path);
    else if (dir_path[0] != '\0') remove(dir_path);
    if (fail_msg) { FAIL(fail_msg); return; }
    if (skip_msg) { SKIP(skip_msg); return; }
    PASS();
}
#endif

/* PR #416 audit fix: verify eai_min_update_apply() rejects an overlong
 * target_path in the copy fallback instead of truncating tmp_path. */
static void test_update_apply_overlong_target_path_rejected(void)
{
    TEST(update_apply_overlong_target_path_rejected);
    char pending_path[256] = {0};
    char long_target[EAI_UPDATE_PATH_MAX + 32];
    const char *pending_data = "new-payload";
    const char *fail_msg = NULL;
    eai_min_update_t upd;

    if (!write_unique_update_fixture("test_min_apply_longt_p", pending_path, sizeof(pending_path),
                                     pending_data, strlen(pending_data))) {
        fail_msg = "could not create pending fixture";
        goto cleanup;
    }

    /* Build a target path whose ".tmp" companion exceeds EAI_UPDATE_PATH_MAX + 4
     * and whose parent directory does not exist, so rename() fails into the
     * copy fallback where tmp_path formatting is checked. */
    const char *prefix = "nonexistent_dir_for_long_path_test/";
    size_t plen = strlen(prefix);
    memcpy(long_target, prefix, plen);
    memset(long_target + plen, 'a', sizeof(long_target) - 1 - plen);
    long_target[sizeof(long_target) - 1] = '\0';

    if (eai_min_update_init(&upd) != EAI_OK) {
        fail_msg = "init failed";
        goto cleanup;
    }
    strncpy(upd.pending_path, pending_path, EAI_UPDATE_PATH_MAX - 1);
    upd.pending_path[EAI_UPDATE_PATH_MAX - 1] = '\0';
    upd.state = EAI_UPDATE_APPLYING;
    upd.signature_valid = true;

    if (eai_min_update_apply(&upd, long_target) != EAI_ERR_INVALID ||
        upd.state != EAI_UPDATE_FAILED) {
        fail_msg = "overlong target_path did not return EAI_ERR_INVALID with FAILED state";
        goto cleanup;
    }
    if (!file_equals_bytes(pending_path, pending_data, strlen(pending_data))) {
        fail_msg = "pending file was modified or removed after overlong target rejection";
        goto cleanup;
    }

cleanup:
    if (pending_path[0] != '\0') remove(pending_path);
    if (fail_msg) { FAIL(fail_msg); return; }
    PASS();
}

int main(void)
{
    printf("=== EAI Min Tests ===\n");

    test_memory_lite();
    test_memory_lite_long_key();
    test_obs_lite_long_counter_name();
    test_sensor_long_name();
    test_router_mode();
    test_cloud_https_not_downgraded();
    test_load_unparseable_model_falls_back();
    test_load_missing_model_falls_back();
    test_load_empty_model_falls_back();
    test_load_mismatched_bias_model_falls_back();
    test_agent_tool_result_reaches_model();
    test_agent_tool_failure_reaches_model();
    test_agent_unknown_tool_failure_reaches_model();
    test_sec_verify_model_no_hash_fails_closed();
    test_sec_verify_model_empty_hash_fails_closed();
    test_sec_verify_boot_passes_when_untraced();
#ifdef __linux__
    test_sec_verify_boot_traced_fails_closed();
    test_sec_verify_boot_status_unreadable_fails_closed();
#endif
    test_min_runtime_infer_bounds_and_null_guards();
    test_min_runtime_reload_and_stub_ops_guards();
    test_update_verify_null();
    test_update_verify_empty_hash();
    test_update_verify_missing_file();
    test_update_verify_hash_mismatch();
    test_update_verify_hash_match();
    test_update_verify_reverify_missing_clears_flag();
    test_update_verify_reverify_empty_hash_clears_flag();
    test_update_verify_uppercase_hash_mismatch();
    test_update_apply_rejected_after_failed_verify();
    test_update_apply_rejects_unverified_and_bad_states();
    test_update_verify_and_apply_valid();
#ifdef EAI_TEST_MIN_POSIX
    test_update_apply_copy_read_error_preserves_target();
    test_update_apply_copy_replace_failure_preserves_target();
    test_update_verify_read_error_returns_io();
#endif
    test_update_apply_overlong_target_path_rejected();

    printf("\nResults: %d/%d passed, %d failed, %d skipped\n",
           tests_passed, tests_run, tests_failed, tests_skipped);
    return tests_failed > 0 ? 1 : 0;
}
