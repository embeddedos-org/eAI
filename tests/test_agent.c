// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_agent.c
 * @brief Unit tests for EAI-Min agent (min/src/agent.c)
 *
 * The agent runs against a scripted runtime backend: each model call
 * records the prompt it was given and returns the next canned reply, so
 * the tests can check both what the agent sends to the model and how it
 * reacts to what comes back.
 */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eai/common.h"
#include "eai_min/agent.h"

static int passed = 0;
#define PASS(name) do { printf("[PASS] %s\n", name); passed++; } while(0)

/* ---- Scripted model ---- */
#define MAX_REPLIES 8
#define MAX_PROMPTS 8

static const char  *g_replies[MAX_REPLIES];
static int          g_reply_count;
static int          g_calls;
static eai_status_t g_infer_status;
static char         g_prompts[MAX_PROMPTS][EAI_AGENT_PROMPT_MAX];

/* Replies are used in order; the last one repeats once the script runs out. */
static void script(eai_status_t status, int n, const char **replies)
{
    g_infer_status = status;
    g_reply_count = n;
    for (int i = 0; i < n && i < MAX_REPLIES; i++) g_replies[i] = replies[i];
    g_calls = 0;
    memset(g_prompts, 0, sizeof(g_prompts));
}

static eai_status_t scripted_infer(eai_runtime_t *rt, const eai_inference_input_t *in,
                                   eai_inference_output_t *out)
{
    (void)rt;
    if (g_calls < MAX_PROMPTS) {
        snprintf(g_prompts[g_calls], sizeof(g_prompts[0]), "%.*s", (int)in->text_len, in->text);
    }
    int idx = g_calls < g_reply_count ? g_calls : g_reply_count - 1;
    g_calls++;
    if (g_infer_status != EAI_OK) return g_infer_status;
    snprintf(out->text, sizeof(out->text), "%s", g_replies[idx]);
    out->text_len = strlen(out->text);
    return EAI_OK;
}

static const eai_runtime_ops_t scripted_ops = { .name = "scripted", .infer = scripted_infer };

static void make_runtime(eai_min_runtime_t *rt)
{
    memset(rt, 0, sizeof(*rt));
    rt->base.ops = &scripted_ops;
    rt->base.loaded = true;
    rt->initialized = true;
}

/* ---- Tools ---- */
static int  g_echo_argc;
static char g_echo_seen[256];

/* Echoes its arguments back as "k=v;k=v". */
static eai_status_t echo_exec(const eai_kv_t *args, int arg_count, eai_tool_result_t *result)
{
    g_echo_argc = arg_count;
    g_echo_seen[0] = '\0';
    for (int i = 0; i < arg_count; i++) {
        size_t l = strlen(g_echo_seen);
        snprintf(g_echo_seen + l, sizeof(g_echo_seen) - l, "%s%s=%s",
                 i ? ";" : "", args[i].key, args[i].value);
    }
    snprintf(result->data, sizeof(result->data), "%s", g_echo_seen);
    result->len = strlen(result->data);
    return EAI_OK;
}

static eai_tool_registry_t g_tools;

static void make_tools(void)
{
    eai_tool_registry_init(&g_tools);
    eai_tool_t t;
    memset(&t, 0, sizeof(t));
    snprintf(t.name, sizeof(t.name), "clock.now");
    t.exec = echo_exec;
    assert(eai_tool_register(&g_tools, &t) == EAI_OK);
    snprintf(t.name, sizeof(t.name), "echo");
    assert(eai_tool_register(&g_tools, &t) == EAI_OK);
}

static void expect_in(const char *haystack, const char *needle)
{
    if (!strstr(haystack, needle)) {
        printf("missing \"%s\" in:\n---\n%s\n---\n", needle, haystack);
        assert(!"expected text missing");
    }
}

/* ---- Tests ---- */
static void test_agent_init(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    eai_mem_lite_t mem;
    make_runtime(&rt);
    make_tools();
    eai_mem_lite_init(&mem, NULL);
    memset(&agent, 0xA5, sizeof(agent));
    eai_status_t rc = eai_min_agent_init(&agent, &rt, &g_tools, &mem);
    assert(rc == EAI_OK);
    assert(agent.runtime == &rt && agent.tools == &g_tools && agent.memory == &mem);
    assert(agent.preferences == NULL && agent.feedback == NULL);
    assert(agent.state == EAI_AGENT_IDLE);
    assert(agent.iteration == 0);
    assert(agent.last_output[0] == '\0');
    PASS("agent_init");
}

static void test_agent_init_null(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    assert(eai_min_agent_init(NULL, &rt, NULL, NULL) == EAI_ERR_INVALID);
    assert(eai_min_agent_init(&agent, NULL, NULL, NULL) == EAI_ERR_INVALID);
    /* tools and memory are optional */
    assert(eai_min_agent_init(&agent, &rt, NULL, NULL) == EAI_OK);
    PASS("agent_init_null");
}

static void test_agent_run(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    make_tools();
    eai_min_agent_init(&agent, &rt, &g_tools, NULL);
    const char *r[] = { "All done." };
    script(EAI_OK, 1, r);
    eai_agent_task_t task = { .goal = "test task", .offline_only = true, .max_iterations = 5 };
    eai_status_t rc = eai_min_agent_run(&agent, &task);
    assert(rc == EAI_OK);
    assert(agent.state == EAI_AGENT_DONE);
    assert(agent.iteration == 1);
    assert(g_calls == 1);
    assert(strcmp(g_prompts[0],
                  "You are an embedded AI agent. Goal: test task\n"
                  "Available tools: clock.now, echo") == 0);
    PASS("agent_run");
}

static void test_agent_run_null_task(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    eai_min_agent_init(&agent, &rt, NULL, NULL);
    const char *r[] = { "x" };
    script(EAI_OK, 1, r);
    eai_agent_task_t no_goal = { .goal = NULL, .max_iterations = 3 };
    eai_agent_task_t task = { .goal = "g", .max_iterations = 3 };
    assert(eai_min_agent_run(&agent, NULL) == EAI_ERR_INVALID);
    assert(eai_min_agent_run(&agent, &no_goal) == EAI_ERR_INVALID);
    assert(eai_min_agent_run(NULL, &task) == EAI_ERR_INVALID);
    assert(g_calls == 0);
    assert(agent.state == EAI_AGENT_IDLE);
    PASS("agent_run_null_task");
}

static void test_agent_output(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    eai_min_agent_init(&agent, &rt, NULL, NULL);
    const char *r[] = { "hello back" };
    script(EAI_OK, 1, r);
    eai_agent_task_t task = { .goal = "hello", .offline_only = false, .max_iterations = 3 };
    eai_min_agent_run(&agent, &task);
    const char *out = eai_min_agent_output(&agent);
    assert(out != NULL);
    assert(strcmp(out, "hello back") == 0);
    assert(eai_min_agent_output(NULL) == NULL);
    PASS("agent_output");
}

static void test_agent_output_before_run(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    eai_min_agent_init(&agent, &rt, NULL, NULL);
    const char *out = eai_min_agent_output(&agent);
    assert(out != NULL && out[0] == '\0');
    PASS("agent_output_before_run");
}

static void test_agent_reset(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    eai_min_agent_init(&agent, &rt, NULL, NULL);
    const char *r[] = { "worked" };
    script(EAI_OK, 1, r);
    eai_agent_task_t task = { .goal = "work", .offline_only = true, .max_iterations = 3 };
    eai_min_agent_run(&agent, &task);
    assert(agent.state == EAI_AGENT_DONE);
    eai_min_agent_reset(&agent);
    assert(agent.state == EAI_AGENT_IDLE);
    assert(agent.iteration == 0);
    assert(eai_min_agent_output(&agent)[0] == '\0');
    assert(agent.runtime == &rt);  /* reset keeps the wiring */
    eai_min_agent_reset(NULL);     /* must not crash */
    PASS("agent_reset");
}

static void test_agent_state_enum(void) {
    assert(EAI_AGENT_IDLE == 0);
    assert(EAI_AGENT_THINKING == 1);
    assert(EAI_AGENT_TOOL_CALL == 2);
    assert(EAI_AGENT_DONE == 3);
    assert(EAI_AGENT_ERROR == 4);
    assert(EAI_AGENT_LEARNING == 5);
    PASS("agent_state_enum");
}

/* "CALL:tool(k = v, k2=v2, junk)": keys and values are trimmed, tokens
 * without '=' are dropped, and the tool result reaches the next prompt. */
static void test_agent_tool_args_parsed(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    make_tools();
    eai_min_agent_init(&agent, &rt, &g_tools, NULL);
    const char *r[] = { "CALL:echo( city = Paris ,unit=C, junk)", "Sunny." };
    script(EAI_OK, 2, r);
    g_echo_argc = -1;
    eai_agent_task_t task = { .goal = "weather", .max_iterations = 4 };
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    assert(g_echo_argc == 2);
    assert(strcmp(g_echo_seen, "city=Paris;unit=C") == 0);
    assert(g_calls == 2);
    expect_in(g_prompts[1], "\nTool echo returned: city=Paris;unit=C");
    assert(strcmp(eai_min_agent_output(&agent), "Sunny.") == 0);
    assert(agent.state == EAI_AGENT_DONE && agent.iteration == 2);

    /* No closing parenthesis and empty parentheses both mean no arguments. */
    const char *r2[] = { "CALL:echo(a=1", "ok" };
    script(EAI_OK, 2, r2);
    g_echo_argc = -1;
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    assert(g_echo_argc == 0);
    const char *r3[] = { "CALL:echo()", "ok" };
    script(EAI_OK, 2, r3);
    g_echo_argc = -1;
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    assert(g_echo_argc == 0);
    PASS("agent_tool_args_parsed");
}

/* A CALL: with no "(" names no tool; the failure goes back to the model. */
static void test_agent_malformed_call(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    make_tools();
    eai_min_agent_init(&agent, &rt, &g_tools, NULL);
    const char *r[] = { "CALL:echo", "gave up" };
    script(EAI_OK, 2, r);
    eai_agent_task_t task = { .goal = "g", .max_iterations = 4 };
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    assert(g_calls == 2);
    char want[64];
    snprintf(want, sizeof(want), "\nTool call failed: %d", (int)EAI_ERR_INVALID);
    expect_in(g_prompts[1], want);
    assert(strcmp(eai_min_agent_output(&agent), "gave up") == 0);
    PASS("agent_malformed_call");
}

/* Without a tool registry the prompt lists no tools and any CALL: fails
 * with NOT_FOUND, which the model then sees. */
static void test_agent_call_without_registry(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    eai_min_agent_init(&agent, &rt, NULL, NULL);
    const char *r[] = { "CALL:clock.now()", "no clock" };
    script(EAI_OK, 2, r);
    eai_agent_task_t task = { .goal = "time", .max_iterations = 4 };
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    assert(strcmp(g_prompts[0], "You are an embedded AI agent. Goal: time\nAvailable tools: ") == 0);
    char want[64];
    snprintf(want, sizeof(want), "\nTool clock.now failed: %d", (int)EAI_ERR_NOT_FOUND);
    expect_in(g_prompts[1], want);
    assert(strcmp(eai_min_agent_output(&agent), "no clock") == 0);
    PASS("agent_call_without_registry");
}

/* A model that never stops calling tools is cut off at max_iterations;
 * max_iterations <= 0 means EAI_AGENT_MAX_ITERATIONS. */
static void test_agent_max_iterations(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    make_tools();
    eai_min_agent_init(&agent, &rt, &g_tools, NULL);
    const char *r[] = { "CALL:echo()" };

    script(EAI_OK, 1, r);
    eai_agent_task_t task = { .goal = "loop", .max_iterations = 3 };
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    assert(g_calls == 3);
    assert(agent.iteration == 3);
    assert(agent.state == EAI_AGENT_DONE);

    script(EAI_OK, 1, r);
    task.max_iterations = 0;
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    assert(g_calls == EAI_AGENT_MAX_ITERATIONS);
    assert(agent.iteration == EAI_AGENT_MAX_ITERATIONS);

    script(EAI_OK, 1, r);
    task.max_iterations = -5;
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    assert(g_calls == EAI_AGENT_MAX_ITERATIONS);
    PASS("agent_max_iterations");
}

/* A model failure stops the run with the runtime's status and ERROR state. */
static void test_agent_infer_failure(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    eai_min_agent_init(&agent, &rt, NULL, NULL);
    const char *r[] = { "unused" };
    script(EAI_ERR_TIMEOUT, 1, r);
    eai_agent_task_t task = { .goal = "g", .max_iterations = 5 };
    assert(eai_min_agent_run(&agent, &task) == EAI_ERR_TIMEOUT);
    assert(agent.state == EAI_AGENT_ERROR);
    assert(g_calls == 1);

    /* Runtime with no model loaded: the runtime refuses, the agent errors. */
    rt.base.loaded = false;
    script(EAI_OK, 1, r);
    eai_min_agent_init(&agent, &rt, NULL, NULL);
    assert(eai_min_agent_run(&agent, &task) == EAI_ERR_RUNTIME);
    assert(agent.state == EAI_AGENT_ERROR);
    assert(g_calls == 0);
    PASS("agent_infer_failure");
}

/* The previous answer is read from memory into the prompt and the new
 * answer is stored back. */
static void test_agent_memory_context(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    static eai_mem_lite_t mem;
    make_runtime(&rt);
    eai_mem_lite_init(&mem, NULL);
    assert(eai_mem_lite_set(&mem, "last_context", "It was 12:00.", false) == EAI_OK);
    eai_min_agent_init(&agent, &rt, NULL, &mem);
    const char *r[] = { "It is 12:05." };
    script(EAI_OK, 1, r);
    eai_agent_task_t task = { .goal = "time", .max_iterations = 2 };
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    expect_in(g_prompts[0], "\nPrevious context: It was 12:00.");
    const char *stored = eai_mem_lite_get(&mem, "last_context");
    assert(stored && strcmp(stored, "It is 12:05.") == 0);
    PASS("agent_memory_context");
}

/* At most ten preferences go into the prompt, highest weight first. */
static void test_agent_preferences_in_prompt(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    static eai_preference_store_t prefs;
    make_runtime(&rt);
    eai_min_agent_init(&agent, &rt, NULL, NULL);
    assert(eai_min_agent_set_adaptive(NULL, &prefs, NULL) == EAI_ERR_INVALID);

    /* Empty store: no preference section. */
    eai_pref_init(&prefs, NULL);
    assert(eai_min_agent_set_adaptive(&agent, &prefs, NULL) == EAI_OK);
    assert(agent.preferences == &prefs);
    const char *r[] = { "ok" };
    script(EAI_OK, 1, r);
    eai_agent_task_t task = { .goal = "g", .max_iterations = 2 };
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    assert(strstr(g_prompts[0], "[User Preferences]") == NULL);

    /* 12 entries inserted in a scrambled weight order; p00 is lightest. */
    static const int order[12] = { 5, 0, 11, 3, 8, 1, 10, 6, 2, 9, 4, 7 };
    for (int i = 0; i < 12; i++) {
        char key[8], val[8];
        snprintf(key, sizeof(key), "p%02d", order[i]);
        snprintf(val, sizeof(val), "v%02d", order[i]);
        assert(eai_pref_set(&prefs, key, val, EAI_PREF_STRING, 0.05f + 0.05f * (float)order[i]) == EAI_OK);
    }
    script(EAI_OK, 1, r);
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    const char *sec = strstr(g_prompts[0], "\n[User Preferences]\n");
    assert(sec != NULL);
    expect_in(sec, "- p11: v11 (w=0.60)\n");
    expect_in(sec, "- p02: v02 (w=0.15)\n");
    assert(strstr(sec, "p01") == NULL && strstr(sec, "p00") == NULL);
    const char *prev = sec;
    for (int k = 11; k >= 2; k--) {
        char key[8];
        snprintf(key, sizeof(key), "- p%02d:", k);
        const char *at = strstr(sec, key);
        assert(at != NULL && at > prev);
        prev = at;
    }
    PASS("agent_preferences_in_prompt");
}

/* The prompt carries the mean of the last (up to) ten feedback scores. */
static void test_agent_feedback_summary(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    static eai_feedback_buffer_t fb;
    make_runtime(&rt);
    eai_min_agent_init(&agent, &rt, NULL, NULL);
    eai_feedback_init(&fb);
    assert(eai_min_agent_set_adaptive(&agent, NULL, &fb) == EAI_OK);
    const char *r[] = { "ok" };
    eai_agent_task_t task = { .goal = "g", .max_iterations = 2 };

    script(EAI_OK, 1, r);
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    assert(strstr(g_prompts[0], "[Feedback]") == NULL);  /* empty buffer */

    assert(eai_feedback_record(&fb, 0.5f, "a", 1, 1) == EAI_OK);
    assert(eai_feedback_record(&fb, 1.0f, "b", 2, 2) == EAI_OK);
    assert(eai_feedback_record(&fb, -0.75f, "c", 3, 3) == EAI_OK);
    script(EAI_OK, 1, r);
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    expect_in(g_prompts[0], "\n[Feedback] avg_score=0.25 (last 3 entries)\n");

    /* Nine more -0.25 scores: only the last ten count, so the 0.5 and 1.0
     * drop out: (-0.75 + 9 * -0.25) / 10 = -0.30 (all twelve would be -0.125). */
    for (int i = 0; i < 9; i++) assert(eai_feedback_record(&fb, -0.25f, "d", 4, 4) == EAI_OK);
    script(EAI_OK, 1, r);
    assert(eai_min_agent_run(&agent, &task) == EAI_OK);
    expect_in(g_prompts[0], "\n[Feedback] avg_score=-0.30 (last 10 entries)\n");
    PASS("agent_feedback_summary");
}

static void test_agent_step(void) {
    eai_min_agent_t agent;
    eai_min_runtime_t rt;
    make_runtime(&rt);
    eai_min_agent_init(&agent, &rt, NULL, NULL);
    assert(eai_min_agent_step(NULL) == EAI_ERR_INVALID);

    const char *r[] = { "stepped" };
    script(EAI_OK, 1, r);
    assert(eai_min_agent_step(&agent) == EAI_OK);
    assert(g_calls == 1);
    assert(agent.iteration == 1);
    assert(agent.state == EAI_AGENT_DONE);
    expect_in(g_prompts[0], "Goal: continue previous task\n");
    assert(strcmp(eai_min_agent_output(&agent), "stepped") == 0);

    /* DONE and ERROR are terminal for step: no further model call. */
    assert(eai_min_agent_step(&agent) == EAI_OK);
    agent.state = EAI_AGENT_ERROR;
    assert(eai_min_agent_step(&agent) == EAI_OK);
    assert(g_calls == 1 && agent.iteration == 1);

    /* A failing model puts the agent in ERROR and returns the status. */
    eai_min_agent_reset(&agent);
    script(EAI_ERR_IO, 1, r);
    assert(eai_min_agent_step(&agent) == EAI_ERR_IO);
    assert(agent.state == EAI_AGENT_ERROR);
    PASS("agent_step");
}

int main(void) {
    printf("=== eai Agent Tests ===\n");
    test_agent_init();
    test_agent_init_null();
    test_agent_run();
    test_agent_run_null_task();
    test_agent_output();
    test_agent_output_before_run();
    test_agent_reset();
    test_agent_state_enum();
    test_agent_tool_args_parsed();
    test_agent_malformed_call();
    test_agent_call_without_registry();
    test_agent_max_iterations();
    test_agent_infer_failure();
    test_agent_memory_context();
    test_agent_preferences_in_prompt();
    test_agent_feedback_summary();
    test_agent_step();
    printf("\n=== ALL %d TESTS PASSED ===\n", passed);
    return 0;
}
