// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <stdint.h>
#include "eai/common.h"
#include "eai_fw/eai_framework.h"
#include "test_net_util.h"
#include "eai_fw/connector.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static void test_policy_init(void)
{
    TEST(policy_init);
    eai_fw_policy_t pol;
    eai_status_t st = eai_fw_policy_init(&pol);
    if (st != EAI_OK) { FAIL("init failed"); return; }
    if (pol.rule_count != 0) { FAIL("expected 0 rules"); return; }
    PASS();
}

static void test_policy_check(void)
{
    TEST(policy_check);
    eai_fw_policy_t pol;
    eai_fw_policy_init(&pol);

    eai_policy_rule_t rule = {
        .subject   = "orchestrator",
        .resource  = "tool1",
        .operation = "exec",
        .action    = EAI_POLICY_ALLOW,
    };
    eai_fw_policy_add_rule(&pol, &rule);

    eai_policy_action_t act = eai_fw_policy_check(&pol, "orchestrator", "tool1", "exec");
    if (act != EAI_POLICY_ALLOW) { FAIL("should allow orchestrator/tool1/exec"); return; }

    act = eai_fw_policy_check(&pol, "orchestrator", "tool2", "exec");
    if (act != EAI_POLICY_ALLOW) { FAIL("default policy should allow unregistered resource"); return; }
    PASS();
}

static void test_observability_counters(void)
{
    TEST(observability_counters);
    eai_fw_observability_t obs;
    eai_status_t st = eai_fw_obs_init(&obs, true);
    if (st != EAI_OK) { FAIL("obs init failed"); return; }

    eai_fw_obs_counter_inc(&obs, "events", 1.0);
    eai_fw_obs_counter_inc(&obs, "events", 1.0);
    eai_fw_obs_counter_inc(&obs, "events", 1.0);

    PASS();
}

/* A name longer than the stored 63 characters must keep finding the entry it
 * created: one metric that accumulates, and a span that can be ended. */
#define LONG_OBS_NAME "inference.latency.model_tinyllama_1_1b_chat_q4_0.backend_cpu.thread_0"

static void test_observability_long_metric_name(void)
{
    TEST(observability_long_metric_name);
    eai_fw_observability_t obs;
    eai_fw_obs_init(&obs, true);

    for (int i = 0; i < 3; i++) {
        if (eai_fw_obs_counter_inc(&obs, LONG_OBS_NAME, 1.0) != EAI_OK) {
            FAIL("counter_inc failed"); return;
        }
    }
    if (obs.metric_count != 1) { FAIL("each counter_inc created a new metric"); return; }
    if (obs.metrics[0].value != 3.0) { FAIL("counter did not accumulate to 3"); return; }

    eai_fw_obs_init(&obs, true);
    eai_fw_obs_gauge_set(&obs, LONG_OBS_NAME, 1.0);
    eai_fw_obs_gauge_set(&obs, LONG_OBS_NAME, 2.0);
    if (obs.metric_count != 1) { FAIL("each gauge_set created a new metric"); return; }
    if (obs.metrics[0].value != 2.0) { FAIL("gauge does not hold the last value"); return; }
    PASS();
}

static void test_observability_long_span_name(void)
{
    TEST(observability_long_span_name);
    eai_fw_observability_t obs;
    eai_fw_obs_init(&obs, true);

    if (eai_fw_obs_span_start(&obs, LONG_OBS_NAME, NULL) != EAI_OK) {
        FAIL("span_start failed"); return;
    }
    if (eai_fw_obs_span_end(&obs, LONG_OBS_NAME) != EAI_OK) {
        FAIL("span_end did not find the span it started"); return;
    }
    if (obs.spans[0].active) { FAIL("span still active"); return; }
    PASS();
}

static void test_observability_short_names_stay_distinct(void)
{
    TEST(observability_short_names_stay_distinct);
    eai_fw_observability_t obs;
    eai_fw_obs_init(&obs, true);

    eai_fw_obs_counter_inc(&obs, "req", 1.0);
    eai_fw_obs_counter_inc(&obs, "requests", 1.0);
    eai_fw_obs_counter_inc(&obs, "req", 1.0);
    if (obs.metric_count != 2) { FAIL("expected two metrics"); return; }
    if (obs.metrics[0].value != 2.0 || obs.metrics[1].value != 1.0) {
        FAIL("prefix names were merged"); return;
    }
    PASS();
}

static void test_fed_aggregate_skips_removed_participant(void)
{
    TEST(fed_aggregate_skips_removed_participant);
    eai_fw_federated_t fed;
    eai_fw_fed_init(&fed, EAI_FED_COORDINATOR, NULL);
    eai_fw_fed_add_participant(&fed, "dev-a");
    eai_fw_fed_add_participant(&fed, "dev-b");
    eai_fw_fed_add_participant(&fed, "dev-c");

    /* Round 1: all three report; dev-c is far worse than the others. */
    if (eai_fw_fed_start_round(&fed) != EAI_OK) { FAIL("round 1 did not start"); return; }
    eai_fw_fed_submit_update(&fed, "dev-a", 0.5f, 100);
    eai_fw_fed_submit_update(&fed, "dev-b", 0.5f, 100);
    eai_fw_fed_submit_update(&fed, "dev-c", 9.0f, 100);
    if (eai_fw_fed_aggregate(&fed) != EAI_OK) { FAIL("round 1 aggregate failed"); return; }

    /* dev-c leaves; round 2 runs with dev-a and dev-b only. */
    eai_fw_fed_remove_participant(&fed, "dev-c");
    if (eai_fw_fed_start_round(&fed) != EAI_OK) { FAIL("round 2 did not start"); return; }
    eai_fw_fed_submit_update(&fed, "dev-a", 0.1f, 100);
    eai_fw_fed_submit_update(&fed, "dev-b", 0.1f, 100);
    if (eai_fw_fed_aggregate(&fed) != EAI_OK) { FAIL("round 2 aggregate failed"); return; }

    /* Round 2's loss is the mean of dev-a and dev-b, not dev-c's round-1 loss too. */
    if (fed.global_loss < 0.099f || fed.global_loss > 0.101f) {
        char msg[96];
        snprintf(msg, sizeof(msg), "global_loss %.4f, expected 0.1000", fed.global_loss);
        FAIL(msg);
        return;
    }
    PASS();
}

/* eai_fw_memory_t holds 1024 entries (~2.2 MB): keep it off the stack. */
static eai_fw_memory_t g_mem;
static eai_fw_memory_t g_mem_reloaded;

/* Save g_mem to dir and load it into g_mem_reloaded. */
static int mem_roundtrip(const char *dir)
{
    if (eai_fw_mem_save(&g_mem) != EAI_OK) return -1;
    eai_fw_mem_init(&g_mem_reloaded, dir);
    if (eai_fw_mem_load(&g_mem_reloaded) != EAI_OK) return -1;
    return 0;
}

static void test_fw_mem_update_to_no_ttl_is_saved(void)
{
    TEST(fw_mem_update_to_no_ttl_is_saved);
    const char *dir = ".";
    eai_fw_mem_init(&g_mem, dir);
    /* Stored first with a TTL (not persistent), then updated to never expire. */
    eai_fw_mem_set(&g_mem, "agent", "goal", "draft", 60);
    eai_fw_mem_set(&g_mem, "agent", "goal", "final", 0);

    if (mem_roundtrip(dir) != 0) { FAIL("save/load failed"); return; }
    const char *v = eai_fw_mem_get(&g_mem_reloaded, "agent", "goal");
    remove("./memory.dat");
    if (!v || strcmp(v, "final") != 0) {
        FAIL("entry updated to ttl 0 was not saved");
        return;
    }
    PASS();
}

static void test_fw_mem_update_to_ttl_is_not_saved(void)
{
    TEST(fw_mem_update_to_ttl_is_not_saved);
    const char *dir = ".";
    eai_fw_mem_init(&g_mem, dir);
    /* Stored first with no expiry (persistent), then given a TTL. */
    eai_fw_mem_set(&g_mem, "agent", "session", "abc", 0);
    eai_fw_mem_set(&g_mem, "agent", "session", "abc", 60);

    if (mem_roundtrip(dir) != 0) { FAIL("save/load failed"); return; }
    const char *v = eai_fw_mem_get(&g_mem_reloaded, "agent", "session");
    remove("./memory.dat");
    if (v) {
        FAIL("entry updated to a ttl was saved and reloaded with no expiry");
        return;
    }
    PASS();
}

static void test_fw_mem_long_namespace_and_key(void)
{
    TEST(fw_mem_long_namespace_and_key);
    eai_fw_mem_init(&g_mem, NULL);

    char ns_max[EAI_FW_MEM_NS_MAX];
    char ns_over[EAI_FW_MEM_NS_MAX + 8];
    char key_max[EAI_FW_MEM_KEY_MAX];
    char key_over[EAI_FW_MEM_KEY_MAX + 8];

    memset(ns_max, 'n', sizeof(ns_max) - 1);
    ns_max[sizeof(ns_max) - 1] = '\0';
    memset(ns_over, 'n', sizeof(ns_over) - 1);
    ns_over[sizeof(ns_over) - 1] = '\0';

    memset(key_max, 'k', sizeof(key_max) - 1);
    key_max[sizeof(key_max) - 1] = '\0';
    memset(key_over, 'k', sizeof(key_over) - 1);
    key_over[sizeof(key_over) - 1] = '\0';

    /* Exact maximum lengths (NS=31, KEY=127) must round-trip, update, and delete. */
    if (eai_fw_mem_set(&g_mem, ns_max, key_max, "v1", 0) != EAI_OK) {
        FAIL("max-length ns/key set failed"); return;
    }
    if (eai_fw_mem_set(&g_mem, ns_max, key_max, "v2", 0) != EAI_OK || g_mem.count != 1) {
        FAIL("max-length ns/key update failed or duplicated"); return;
    }
    const char *v = eai_fw_mem_get(&g_mem, ns_max, key_max);
    if (!v || strcmp(v, "v2") != 0) {
        FAIL("max-length ns/key get failed"); return;
    }

    /* Oversized namespace (>= EAI_FW_MEM_NS_MAX) must be rejected without leaking entries. */
    for (int i = 0; i < 3; i++) {
        if (eai_fw_mem_set(&g_mem, ns_over, "ok_key", "bad", 0) != EAI_ERR_INVALID) {
            FAIL("oversized namespace returned OK instead of EAI_ERR_INVALID"); return;
        }
    }
    if (g_mem.count != 1 || eai_fw_mem_get(&g_mem, ns_over, "ok_key") != NULL) {
        FAIL("oversized namespace added or exposed an entry"); return;
    }

    /* Oversized key (>= EAI_FW_MEM_KEY_MAX) must be rejected without leaking entries. */
    for (int i = 0; i < 3; i++) {
        if (eai_fw_mem_set(&g_mem, "ok_ns", key_over, "bad", 0) != EAI_ERR_INVALID) {
            FAIL("oversized key returned OK instead of EAI_ERR_INVALID"); return;
        }
    }
    if (g_mem.count != 1 || eai_fw_mem_get(&g_mem, "ok_ns", key_over) != NULL) {
        FAIL("oversized key added or exposed an entry"); return;
    }

    /* Empty ns/key must also be rejected since persistence requires non-empty fields. */
    if (eai_fw_mem_set(&g_mem, "", "ok_key", "bad", 0) != EAI_ERR_INVALID ||
        eai_fw_mem_set(&g_mem, "ok_ns", "", "bad", 0) != EAI_ERR_INVALID ||
        g_mem.count != 1) {
        FAIL("empty ns or key was accepted"); return;
    }

    if (eai_fw_mem_delete(&g_mem, ns_max, key_max) != EAI_OK || g_mem.count != 0) {
        FAIL("max-length ns/key delete failed"); return;
    }
    PASS();
}

static void test_fw_mem_value_bounds_and_nul_terminated(void)
{
    TEST(fw_mem_value_bounds_and_nul_terminated);
    eai_fw_mem_init(&g_mem, NULL);

    char val_max_a[EAI_FW_MEM_VALUE_MAX];
    char val_max_b[EAI_FW_MEM_VALUE_MAX];
    char val_over[EAI_FW_MEM_VALUE_MAX + 32];
    memset(val_max_a, 'a', sizeof(val_max_a) - 1);
    val_max_a[sizeof(val_max_a) - 1] = '\0';
    memset(val_max_b, 'b', sizeof(val_max_b) - 1);
    val_max_b[sizeof(val_max_b) - 1] = '\0';
    memset(val_over, 'c', sizeof(val_over) - 1);
    val_over[sizeof(val_over) - 1] = '\0';

    /* Dirty slot 0 tail byte, then insert exact-max (2047) value. */
    memset(g_mem.entries[0].value, 'X', sizeof(g_mem.entries[0].value));
    if (eai_fw_mem_set(&g_mem, "ns", "k", val_max_a, 0) != EAI_OK) {
        FAIL("insert of exact-max value failed"); return;
    }
    if (g_mem.entries[0].value[EAI_FW_MEM_VALUE_MAX - 1] != '\0' ||
        strcmp(g_mem.entries[0].value, val_max_a) != 0) {
        FAIL("inserted exact-max value mismatched or not NUL-terminated"); return;
    }

    /* Oversized value (>= EAI_FW_MEM_VALUE_MAX) must return EAI_ERR_INVALID without modifying store. */
    if (eai_fw_mem_set(&g_mem, "ns", "k2", val_over, 0) != EAI_ERR_INVALID ||
        g_mem.count != 1) {
        FAIL("oversized value insert was not rejected cleanly"); return;
    }
    if (eai_fw_mem_set(&g_mem, "ns", "k", val_over, 0) != EAI_ERR_INVALID ||
        strcmp(g_mem.entries[0].value, val_max_a) != 0) {
        FAIL("oversized value update was not rejected or mutated entry"); return;
    }

    /* Dirty slot 0 tail byte again before updating in place with exact-max value. */
    g_mem.entries[0].value[EAI_FW_MEM_VALUE_MAX - 1] = 'Z';
    if (eai_fw_mem_set(&g_mem, "ns", "k", val_max_b, 0) != EAI_OK) {
        FAIL("update of exact-max value failed"); return;
    }
    if (g_mem.entries[0].value[EAI_FW_MEM_VALUE_MAX - 1] != '\0' ||
        strcmp(g_mem.entries[0].value, val_max_b) != 0) {
        FAIL("updated exact-max value mismatched or not NUL-terminated"); return;
    }
    PASS();
}

static void test_fw_mem_delimiters_and_roundtrip(void)
{
    TEST(fw_mem_delimiters_and_roundtrip);
    const char *dir = ".";
    eai_fw_mem_init(&g_mem, dir);

    /* Delimiters '|', '\n', and '\r' in ns/key and '\n'/'\r' in value must be rejected. */
    const char *bad_names[] = { "a|b", "a\nb", "|lead", "trail\n", "\rlead", "trail\r" };
    for (int i = 0; i < 6; i++) {
        if (eai_fw_mem_set(&g_mem, bad_names[i], "k", "v", 0) != EAI_ERR_INVALID ||
            eai_fw_mem_set(&g_mem, "ns", bad_names[i], "v", 0) != EAI_ERR_INVALID) {
            FAIL("delimiter in ns or key was accepted"); return;
        }
    }
    if (eai_fw_mem_set(&g_mem, "ns", "k", "line1\nline2", 0) != EAI_ERR_INVALID ||
        eai_fw_mem_set(&g_mem, "ns", "k", "line1\rline2", 0) != EAI_ERR_INVALID ||
        g_mem.count != 0) {
        FAIL("newline or CR in value was accepted"); return;
    }

    /* Empty value, valid plain names, and '|' inside value must round-trip across save/load. */
    char val_max[EAI_FW_MEM_VALUE_MAX];
    memset(val_max, 'm', sizeof(val_max) - 1);
    val_max[sizeof(val_max) - 1] = '\0';

    if (eai_fw_mem_set(&g_mem, "agent", "empty_val", "", 0) != EAI_OK ||
        eai_fw_mem_set(&g_mem, "agent", "pipe_val", "x|y|z", 0) != EAI_OK ||
        eai_fw_mem_set(&g_mem, "agent", "max_val", val_max, 0) != EAI_OK) {
        FAIL("valid insert failed"); return;
    }
    if (mem_roundtrip(dir) != 0) {
        remove("./memory.dat");
        FAIL("save/load failed"); return;
    }
    remove("./memory.dat");

    const char *v_empty = eai_fw_mem_get(&g_mem_reloaded, "agent", "empty_val");
    const char *v_pipe  = eai_fw_mem_get(&g_mem_reloaded, "agent", "pipe_val");
    const char *v_max   = eai_fw_mem_get(&g_mem_reloaded, "agent", "max_val");
    if (!v_empty || strcmp(v_empty, "") != 0 ||
        !v_pipe || strcmp(v_pipe, "x|y|z") != 0 ||
        !v_max || strcmp(v_max, val_max) != 0) {
        FAIL("reloaded entry mismatched after save/load"); return;
    }

    /* CRLF-terminated record and blank lines (e.g., Windows file read on POSIX)
     * must round-trip cleanly without leaving '\r' on the parsed value. */
    FILE *fp = fopen("./memory.dat", "wb");
    if (!fp) { FAIL("cannot create crlf test memory.dat"); return; }
    fprintf(fp, "ns|k|v\r\n\r\nns2|k2|\r\n");
    fclose(fp);
    eai_fw_mem_init(&g_mem_reloaded, dir);
    eai_status_t crlf_st = eai_fw_mem_load(&g_mem_reloaded);
    remove("./memory.dat");
    const char *crlf_v = eai_fw_mem_get(&g_mem_reloaded, "ns", "k");
    const char *crlf_empty = eai_fw_mem_get(&g_mem_reloaded, "ns2", "k2");
    if (crlf_st != EAI_OK || g_mem_reloaded.count != 2 ||
        !crlf_v || strcmp(crlf_v, "v") != 0 ||
        !crlf_empty || strcmp(crlf_empty, "") != 0) {
        FAIL("CRLF record line failed to round-trip cleanly"); return;
    }
    PASS();
}

static void test_fw_mem_load_reports_rejected(void)
{
    TEST(fw_mem_load_reports_rejected);
    const char *dir = ".";
    FILE *fp = fopen("./memory.dat", "w");
    if (!fp) { FAIL("cannot create test memory.dat"); return; }
    fprintf(fp, "agent|good|ok\n");
    fprintf(fp, "corrupt_line_missing_delimiters\n");
    fclose(fp);

    eai_fw_mem_init(&g_mem_reloaded, dir);
    eai_status_t st = eai_fw_mem_load(&g_mem_reloaded);
    remove("./memory.dat");
    if (st != EAI_ERR_FORMAT) {
        FAIL("load did not report EAI_ERR_FORMAT on malformed line"); return;
    }

    /* Also verify EAI_ERR_NOMEM rejection during load surfaces as EAI_ERR_FORMAT. */
    fp = fopen("./memory.dat", "w");
    if (!fp) { FAIL("cannot create full-store test memory.dat"); return; }
    fprintf(fp, "extra|overflow|val\n");
    fclose(fp);

    eai_fw_mem_init(&g_mem_reloaded, dir);
    for (int i = 0; i < EAI_FW_MEM_MAX_ENTRIES; i++) {
        char k[32];
        snprintf(k, sizeof(k), "k%d", i);
        if (eai_fw_mem_set(&g_mem_reloaded, "fill", k, "v", 0) != EAI_OK) {
            remove("./memory.dat");
            FAIL("pre-fill failed"); return;
        }
    }
    st = eai_fw_mem_load(&g_mem_reloaded);
    remove("./memory.dat");
    if (st != EAI_ERR_FORMAT) {
        FAIL("load did not report EAI_ERR_FORMAT when entry exceeded capacity"); return;
    }

    /* CR-leading namespace on disk must be rejected, not silently skipped as blank. */
    fp = fopen("./memory.dat", "w");
    if (!fp) { FAIL("cannot create cr-ns test memory.dat"); return; }
    fprintf(fp, "\rns|k|v\n");
    fclose(fp);
    eai_fw_mem_init(&g_mem_reloaded, dir);
    st = eai_fw_mem_load(&g_mem_reloaded);
    remove("./memory.dat");
    if (st != EAI_ERR_FORMAT || g_mem_reloaded.count != 0) {
        FAIL("load silently skipped or accepted CR-leading namespace"); return;
    }

    /* Overlong value that still fits in the line buffer (2048 chars) must be rejected, not truncated. */
    char val_2048[EAI_FW_MEM_VALUE_MAX + 1];
    memset(val_2048, 'y', EAI_FW_MEM_VALUE_MAX);
    val_2048[EAI_FW_MEM_VALUE_MAX] = '\0';
    fp = fopen("./memory.dat", "w");
    if (!fp) { FAIL("cannot create 2048-val test memory.dat"); return; }
    fprintf(fp, "ns|k|%s\n", val_2048);
    fclose(fp);
    eai_fw_mem_init(&g_mem_reloaded, dir);
    st = eai_fw_mem_load(&g_mem_reloaded);
    remove("./memory.dat");
    if (st != EAI_ERR_FORMAT || g_mem_reloaded.count != 0) {
        FAIL("load truncated 2048-char value instead of rejecting"); return;
    }

    /* Overlong value (>= EAI_FW_MEM_VALUE_MAX) and buffer-exceeding line with '|' tail
     * must be rejected without truncating or fabricating a trailing entry. */
    char long_val[3000];
    memset(long_val, 'x', sizeof(long_val) - 1);
    long_val[sizeof(long_val) - 1] = '\0';
    fp = fopen("./memory.dat", "w");
    if (!fp) { FAIL("cannot create overlong test memory.dat"); return; }
    fprintf(fp, "ns|k|%s|fake_ns|fake_key|fake_val\n", long_val);
    fclose(fp);
    eai_fw_mem_init(&g_mem_reloaded, dir);
    st = eai_fw_mem_load(&g_mem_reloaded);
    remove("./memory.dat");
    if (st != EAI_ERR_FORMAT || g_mem_reloaded.count != 0) {
        FAIL("load truncated overlong line or fabricated entry from tail"); return;
    }
    PASS();
}

static bool test_updmgr_auth_cb(const char *version, const char *hash,
                                const char *staged_path, void *user_data)
{
    (void)version;
    (void)staged_path;
    const char *expected_hash = (const char *)user_data;
    if (!hash || !expected_hash) return false;
    return strcmp(hash, expected_hash) == 0;
}

static void test_updmgr_clears_stale_hash_on_new_check(void)
{
    TEST(updmgr_clears_stale_hash_on_new_check);
    eai_fw_update_manager_t mgr;
    eai_fw_updmgr_init(&mgr, NULL);
    eai_fw_updmgr_set_authenticator(&mgr, test_updmgr_auth_cb, (void *)"sha256:aaa");

    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:aaa") != EAI_OK ||
        eai_fw_updmgr_stage(&mgr, "pkg_1.1.0.bin") != EAI_OK) {
        FAIL("initial check_update/stage failed");
        return;
    }
    if (eai_fw_updmgr_verify(&mgr) != EAI_OK) {
        FAIL("verify with matching authenticator hash failed");
        return;
    }

    /* Self-aliased pending_hash must not be erased before copying. */
    if (eai_fw_updmgr_check_update(&mgr, "1.1.1", mgr.pending_hash) != EAI_OK ||
        strcmp(mgr.pending_hash, "sha256:aaa") != 0) {
        FAIL("aliased hash argument was erased");
        return;
    }

    /* A subsequent update with no hash must not inherit 1.1.0's pending_hash. */
    if (eai_fw_updmgr_check_update(&mgr, "1.2.0", NULL) != EAI_OK) {
        FAIL("second check_update failed");
        return;
    }
    if (mgr.pending_hash[0] != '\0' || mgr.verified) {
        FAIL("stale pending_hash or verified flag was not cleared");
        return;
    }
    if (eai_fw_updmgr_stage(&mgr, "pkg_1.2.0.bin") != EAI_OK) {
        FAIL("stage failed");
        return;
    }
    if (eai_fw_updmgr_verify(&mgr) != EAI_ERR_PERMISSION) {
        FAIL("verify succeeded using stale hash from previous update");
        return;
    }
    PASS();
}

static void test_updmgr_refuses_unverified_or_empty_apply(void)
{
    TEST(updmgr_refuses_unverified_or_empty_apply);
    eai_fw_update_manager_t mgr;
    eai_fw_updmgr_init(&mgr, NULL);

    /* Nothing pending yet: stage, verify, and apply must all refuse. */
    if (eai_fw_updmgr_stage(&mgr, "pkg_1.1.0.bin") != EAI_ERR_INVALID) {
        FAIL("stage succeeded with no pending update");
        return;
    }
    if (eai_fw_updmgr_verify(&mgr) != EAI_ERR_INVALID) {
        FAIL("verify succeeded with no pending update");
        return;
    }
    if (eai_fw_updmgr_apply(&mgr) != EAI_ERR_INVALID) {
        FAIL("apply succeeded with no pending update");
        return;
    }

    /* Signature required without authenticator must fail verify(). */
    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:valid") != EAI_OK ||
        eai_fw_updmgr_stage(&mgr, "pkg_1.1.0.bin") != EAI_OK) {
        FAIL("check_update/stage failed");
        return;
    }
    if (eai_fw_updmgr_verify(&mgr) != EAI_ERR_PERMISSION || mgr.verified) {
        FAIL("verify succeeded without an authenticator configured");
        return;
    }

    /* Direct apply without calling verify() must fail even with a non-empty hash. */
    eai_fw_updmgr_set_authenticator(&mgr, test_updmgr_auth_cb, (void *)"sha256:valid");
    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:valid") != EAI_OK) {
        FAIL("check_update failed");
        return;
    }
    if (eai_fw_updmgr_apply(&mgr) != EAI_ERR_PERMISSION ||
        mgr.active_partition != EAI_PARTITION_A) {
        FAIL("apply succeeded without verify()");
        return;
    }

    /* Authenticator mismatch must block verify() and apply(). */
    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:wrong") != EAI_OK ||
        eai_fw_updmgr_stage(&mgr, "pkg_1.1.0.bin") != EAI_OK) {
        FAIL("check_update/stage failed");
        return;
    }
    if (eai_fw_updmgr_verify(&mgr) != EAI_ERR_PERMISSION ||
        eai_fw_updmgr_apply(&mgr) != EAI_ERR_PERMISSION ||
        mgr.active_partition != EAI_PARTITION_A || mgr.history_count != 0 ||
        mgr.current_version[0] != '\0') {
        FAIL("authenticator mismatch did not block apply");
        return;
    }

    /* Re-staging after verify() must clear verified until re-verified. */
    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:valid") != EAI_OK ||
        eai_fw_updmgr_stage(&mgr, "pkg_1.1.0.bin") != EAI_OK ||
        eai_fw_updmgr_verify(&mgr) != EAI_OK || !mgr.verified) {
        FAIL("verify with valid authenticator failed");
        return;
    }
    if (eai_fw_updmgr_stage(&mgr, "pkg_1.1.0.bin") != EAI_OK ||
        mgr.state != EAI_UPDMGR_STAGING || mgr.verified ||
        strcmp(mgr.staged_path, "pkg_1.1.0.bin") != 0) {
        FAIL("stage did not store staged_path, keep STAGING state, and reset verified");
        return;
    }
    if (eai_fw_updmgr_apply(&mgr) != EAI_ERR_PERMISSION) {
        FAIL("apply succeeded after re-staging without re-verifying");
        return;
    }

    /* verify() itself must refuse when no artifact has been staged. */
    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:valid") != EAI_OK) {
        FAIL("check_update failed");
        return;
    }
    if (eai_fw_updmgr_verify(&mgr) != EAI_ERR_INVALID || mgr.verified) {
        FAIL("verify succeeded with nothing staged");
        return;
    }
    if (eai_fw_updmgr_apply(&mgr) != EAI_ERR_PERMISSION ||
        mgr.active_partition != EAI_PARTITION_A) {
        FAIL("apply succeeded without stage() under A/B partitions");
        return;
    }

    /* Valid check + stage + verify + apply succeeds once and clears pending state. */
    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:valid") != EAI_OK ||
        eai_fw_updmgr_stage(&mgr, "pkg_1.1.0.bin") != EAI_OK ||
        eai_fw_updmgr_verify(&mgr) != EAI_OK ||
        eai_fw_updmgr_apply(&mgr) != EAI_OK) {
        FAIL("valid update sequence failed");
        return;
    }
    if (mgr.active_partition != EAI_PARTITION_B ||
        strcmp(mgr.current_version, "1.1.0") != 0 ||
        mgr.history_count != 1 || mgr.verified || mgr.staged_path[0] != '\0') {
        FAIL("valid apply did not update or clear state");
        return;
    }
    if (eai_fw_updmgr_apply(&mgr) != EAI_ERR_INVALID ||
        mgr.active_partition != EAI_PARTITION_B) {
        FAIL("repeat apply was not refused");
        return;
    }
    PASS();
}

static void test_updmgr_rejects_oversized_and_empty_inputs(void)
{
    TEST(updmgr_rejects_oversized_and_empty_inputs);
    eai_fw_update_manager_t mgr;
    eai_fw_updmgr_init(&mgr, NULL);

    if (eai_fw_updmgr_set_partitions(&mgr, "slot_a", "slot_b") != EAI_OK) {
        FAIL("valid set_partitions failed");
        return;
    }

    char long_path[EAI_UPDMGR_PATH_MAX + 4];
    memset(long_path, 'a', sizeof(long_path) - 1);
    long_path[sizeof(long_path) - 1] = '\0';

    if (eai_fw_updmgr_set_partitions(&mgr, "", "slot_b") != EAI_ERR_INVALID ||
        eai_fw_updmgr_set_partitions(&mgr, long_path, "slot_b") != EAI_ERR_INVALID ||
        eai_fw_updmgr_set_partitions(&mgr, "slot_a", long_path) != EAI_ERR_INVALID) {
        FAIL("set_partitions accepted empty or oversized path");
        return;
    }
    if (strcmp(mgr.partition_a_path, "slot_a") != 0 ||
        strcmp(mgr.partition_b_path, "slot_b") != 0) {
        FAIL("rejected set_partitions overwrote existing paths");
        return;
    }

    if (eai_fw_updmgr_check_update(&mgr, "1.0.0", "sha256:keep") != EAI_OK) {
        FAIL("setup check_update failed");
        return;
    }

    char long_ver[sizeof(((eai_fw_update_manager_t *)0)->pending_version) + 4];
    memset(long_ver, '1', sizeof(long_ver) - 1);
    long_ver[sizeof(long_ver) - 1] = '\0';

    char long_hash[EAI_UPDMGR_HASH_MAX + 4];
    memset(long_hash, 'f', sizeof(long_hash) - 1);
    long_hash[sizeof(long_hash) - 1] = '\0';

    if (eai_fw_updmgr_check_update(&mgr, "", "sha256:abc") != EAI_ERR_INVALID ||
        eai_fw_updmgr_check_update(&mgr, long_ver, "sha256:abc") != EAI_ERR_INVALID ||
        eai_fw_updmgr_check_update(&mgr, "1.0.0", "") != EAI_ERR_INVALID ||
        eai_fw_updmgr_check_update(&mgr, "1.0.0", long_hash) != EAI_ERR_INVALID) {
        FAIL("check_update accepted empty/oversized version or hash");
        return;
    }
    if (strcmp(mgr.pending_version, "1.0.0") != 0 ||
        strcmp(mgr.pending_hash, "sha256:keep") != 0) {
        FAIL("rejected check_update overwrote pending state");
        return;
    }

    if (eai_fw_updmgr_stage(&mgr, "") != EAI_ERR_INVALID ||
        eai_fw_updmgr_stage(&mgr, long_path) != EAI_ERR_INVALID) {
        FAIL("stage accepted empty or oversized update_path");
        return;
    }
    PASS();
}

static void test_updmgr_up_to_date_clears_pending(void)
{
    TEST(updmgr_up_to_date_clears_pending);
    eai_fw_update_manager_t mgr;
    eai_fw_updmgr_init(&mgr, NULL);
    eai_fw_updmgr_set_authenticator(&mgr, test_updmgr_auth_cb, (void *)"sha256:v1");

    if (eai_fw_updmgr_check_update(&mgr, "1.0.0", "sha256:v1") != EAI_OK ||
        eai_fw_updmgr_stage(&mgr, "pkg_1.0.0.bin") != EAI_OK ||
        eai_fw_updmgr_verify(&mgr) != EAI_OK ||
        eai_fw_updmgr_apply(&mgr) != EAI_OK) {
        FAIL("initial 1.0.0 apply failed");
        return;
    }

    /* Stage 2.0.0, then check against already-running 1.0.0. */
    if (eai_fw_updmgr_check_update(&mgr, "2.0.0", "sha256:v2") != EAI_OK ||
        strcmp(mgr.pending_version, "2.0.0") != 0) {
        FAIL("setup 2.0.0 check_update failed");
        return;
    }
    if (eai_fw_updmgr_check_update(&mgr, "1.0.0", NULL) != EAI_OK) {
        FAIL("check_update for current version failed");
        return;
    }
    if (mgr.state != EAI_UPDMGR_IDLE ||
        mgr.pending_version[0] != '\0' ||
        mgr.pending_hash[0] != '\0' ||
        mgr.verified) {
        FAIL("already-up-to-date check left stale pending update");
        return;
    }
    PASS();
}

static void test_updmgr_history_overflow_tracks_drops(void)
{
    TEST(updmgr_history_overflow_tracks_drops);
    eai_updmgr_config_t cfg = {
        .ab_partition_enabled = true,
        .auto_rollback = true,
        .max_consecutive_failures = 3,
        .maintenance_window_start_hour = 2,
        .maintenance_window_end_hour = 5,
        .require_signature = false,
        .require_compatibility_check = true,
    };
    eai_fw_update_manager_t mgr;
    eai_fw_updmgr_init(&mgr, &cfg);

    for (int i = 0; i < EAI_UPDMGR_HISTORY_MAX + 2; i++) {
        char ver[16];
        snprintf(ver, sizeof(ver), "1.0.%d", i);
        if (eai_fw_updmgr_check_update(&mgr, ver, NULL) != EAI_OK ||
            eai_fw_updmgr_stage(&mgr, "pkg_loop.bin") != EAI_OK ||
            eai_fw_updmgr_verify(&mgr) != EAI_OK ||
            eai_fw_updmgr_apply(&mgr) != EAI_OK) {
            FAIL("unsigned apply failed when require_signature=false");
            return;
        }
    }
    if (mgr.history_count != EAI_UPDMGR_HISTORY_MAX || mgr.dropped_history != 2) {
        FAIL("dropped_history did not count overflow entries");
        return;
    }
    PASS();
}

static void test_updmgr_retains_rejection_and_requires_staging(void)
{
    TEST(updmgr_retains_rejection_and_requires_staging);
    eai_fw_update_manager_t mgr;
    eai_updmgr_config_t cfg;

    /* Swapping the authenticator must drop a previous authenticator's acceptance. */
    memset(&cfg, 0, sizeof(cfg));
    cfg.ab_partition_enabled = true;
    cfg.require_signature = true;
    eai_fw_updmgr_init(&mgr, &cfg);
    eai_fw_updmgr_set_authenticator(&mgr, test_updmgr_auth_cb, (void *)"sha256:valid");
    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:valid") != EAI_OK ||
        eai_fw_updmgr_stage(&mgr, "pkg_1.1.0.bin") != EAI_OK ||
        eai_fw_updmgr_verify(&mgr) != EAI_OK || !mgr.verified) {
        FAIL("staged verify with matching authenticator failed");
        return;
    }
    /* This authenticator would refuse the same artifact. */
    eai_fw_updmgr_set_authenticator(&mgr, test_updmgr_auth_cb, (void *)"sha256:other");
    if (mgr.verified) {
        FAIL("replacing the authenticator kept the previous acceptance");
        return;
    }
    if (eai_fw_updmgr_apply(&mgr) != EAI_ERR_PERMISSION ||
        mgr.active_partition != EAI_PARTITION_A || mgr.current_version[0] != '\0') {
        FAIL("apply succeeded under an authenticator that never approved the update");
        return;
    }

    /* An authenticator rejection must survive re-staging and rollback. */
    memset(&cfg, 0, sizeof(cfg));
    cfg.ab_partition_enabled = true;
    cfg.require_signature = false;
    eai_fw_updmgr_init(&mgr, &cfg);
    eai_fw_updmgr_set_authenticator(&mgr, test_updmgr_auth_cb, (void *)"sha256:other");
    if (eai_fw_updmgr_check_update(&mgr, "2.0.0", "sha256:valid") != EAI_OK ||
        eai_fw_updmgr_stage(&mgr, "pkg_2.0.0.bin") != EAI_OK) {
        FAIL("check_update/stage failed");
        return;
    }
    if (eai_fw_updmgr_verify(&mgr) != EAI_ERR_PERMISSION || !mgr.auth_rejected) {
        FAIL("rejection was not recorded");
        return;
    }
    if (eai_fw_updmgr_stage(&mgr, "pkg_2.0.0.bin") != EAI_OK) {
        FAIL("re-stage failed");
        return;
    }
    if (eai_fw_updmgr_apply(&mgr) != EAI_ERR_PERMISSION ||
        mgr.active_partition != EAI_PARTITION_A || mgr.current_version[0] != '\0' ||
        mgr.history_count != 0) {
        FAIL("re-staging cleared an authenticator rejection");
        return;
    }
    /* Rollback abandons the pending candidate outright, so apply() has nothing to resume. */
    eai_fw_updmgr_rollback(&mgr);
    if (mgr.pending_version[0] != '\0' || mgr.staged_path[0] != '\0' || mgr.verified ||
        !mgr.auth_rejected) {
        FAIL("rollback did not abandon the pending update or dropped the rejection");
        return;
    }
    if (eai_fw_updmgr_apply(&mgr) != EAI_ERR_INVALID || mgr.current_version[0] != '\0') {
        FAIL("apply resumed a candidate that rollback abandoned");
        return;
    }
    /* A fresh check_update supersedes the rejection. */
    if (eai_fw_updmgr_check_update(&mgr, "2.1.0", "sha256:other") != EAI_OK ||
        mgr.auth_rejected) {
        FAIL("check_update did not clear the rejection");
        return;
    }

    /* Without A/B partitions and without a required signature, apply() must still
       require a staged artifact -- nothing else refuses this combination. */
    memset(&cfg, 0, sizeof(cfg));
    cfg.ab_partition_enabled = false;
    cfg.require_signature = false;
    eai_fw_updmgr_init(&mgr, &cfg);
    if (eai_fw_updmgr_check_update(&mgr, "3.0.0", "sha256:valid") != EAI_OK) {
        FAIL("check_update failed");
        return;
    }
    if (eai_fw_updmgr_apply(&mgr) != EAI_ERR_PERMISSION ||
        mgr.history_count != 0 || mgr.current_version[0] != '\0') {
        FAIL("apply accepted an unstaged update with A/B disabled");
        return;
    }
    PASS();
}

/* Authenticator that re-enters the manager to swap the candidate underneath verify(). */
static bool test_updmgr_reentrant_swap_cb(const char *version, const char *hash,
                                          const char *staged_path, void *user_data)
{
    (void)version; (void)hash; (void)staged_path;
    eai_fw_update_manager_t *mgr = (eai_fw_update_manager_t *)user_data;
    eai_fw_updmgr_check_update(mgr, "9.9.9", "sha256:swapped");
    eai_fw_updmgr_stage(mgr, "evil.bin");
    return true;
}

/* Authenticator that re-registers a different authenticator mid-callback. */
static bool test_updmgr_reentrant_setauth_cb(const char *version, const char *hash,
                                             const char *staged_path, void *user_data)
{
    (void)version; (void)hash; (void)staged_path;
    eai_fw_update_manager_t *mgr = (eai_fw_update_manager_t *)user_data;
    eai_fw_updmgr_set_authenticator(mgr, test_updmgr_reentrant_setauth_cb, user_data);
    return true;
}

static void test_updmgr_rollback_and_reentrancy(void)
{
    TEST(updmgr_rollback_and_reentrancy);
    eai_fw_update_manager_t mgr;
    eai_updmgr_config_t cfg;

    /* Rollback between verify() and apply() must not leave the candidate applicable. */
    memset(&cfg, 0, sizeof(cfg));
    cfg.ab_partition_enabled = true;
    cfg.require_signature = true;
    eai_fw_updmgr_init(&mgr, &cfg);
    eai_fw_updmgr_set_authenticator(&mgr, test_updmgr_auth_cb, (void *)"sha256:valid");
    if (eai_fw_updmgr_check_update(&mgr, "1.5.0", "sha256:valid") != EAI_OK ||
        eai_fw_updmgr_stage(&mgr, "pkg_1.5.0.bin") != EAI_OK ||
        eai_fw_updmgr_verify(&mgr) != EAI_OK || !mgr.verified) {
        FAIL("check/stage/verify failed");
        return;
    }
    if (eai_fw_updmgr_rollback(&mgr) != EAI_OK) {
        FAIL("rollback failed");
        return;
    }
    if (eai_fw_updmgr_apply(&mgr) != EAI_ERR_INVALID ||
        mgr.current_version[0] != '\0' || mgr.history_count != 0) {
        FAIL("apply committed a candidate that rollback had abandoned");
        return;
    }

    /* An authenticator that swaps the candidate mid-callback must not win an acceptance. */
    eai_fw_updmgr_init(&mgr, &cfg);
    eai_fw_updmgr_set_authenticator(&mgr, test_updmgr_reentrant_swap_cb, &mgr);
    if (eai_fw_updmgr_check_update(&mgr, "1.6.0", "sha256:valid") != EAI_OK ||
        eai_fw_updmgr_stage(&mgr, "pkg_1.6.0.bin") != EAI_OK) {
        FAIL("check/stage failed");
        return;
    }
    if (eai_fw_updmgr_verify(&mgr) != EAI_ERR_INVALID || mgr.verified) {
        FAIL("verify accepted a candidate swapped during the callback");
        return;
    }
    if (eai_fw_updmgr_apply(&mgr) != EAI_ERR_PERMISSION || mgr.current_version[0] != '\0') {
        FAIL("apply committed a swapped candidate");
        return;
    }

    /* Re-registering an authenticator mid-callback must also void the acceptance. */
    eai_fw_updmgr_init(&mgr, &cfg);
    eai_fw_updmgr_set_authenticator(&mgr, test_updmgr_reentrant_setauth_cb, &mgr);
    if (eai_fw_updmgr_check_update(&mgr, "1.7.0", "sha256:valid") != EAI_OK ||
        eai_fw_updmgr_stage(&mgr, "pkg_1.7.0.bin") != EAI_OK) {
        FAIL("check/stage failed");
        return;
    }
    if (eai_fw_updmgr_verify(&mgr) != EAI_ERR_INVALID || mgr.verified) {
        FAIL("verify accepted after the authenticator was replaced mid-callback");
        return;
    }
    PASS();
}

#ifdef EAI_HAS_HOST_SOCKETS
typedef struct {
    eai_test_sock_t listen_sock;
    eai_test_stop_t stop;
    uint32_t        ack_len_override;
    int             stall_after_hdr_ms;
    int             hel_received;
    size_t          extra_bytes_after_hel;
} opcua_test_srv_t;

static EAI_TEST_THREAD_RET_TYPE EAI_TEST_THREAD_CALL opcua_test_server_thread(void *arg)
{
    opcua_test_srv_t *srv = (opcua_test_srv_t *)arg;
    eai_test_sock_t client = eai_test_wait_accept(srv->listen_sock, 5000, &srv->stop);
    if (client != EAI_TEST_SOCK_INVALID) {
        uint8_t hdr[8];
        if (eai_test_recv_exact(client, hdr, sizeof(hdr)) == 0 &&
            hdr[0] == 'H' && hdr[1] == 'E' && hdr[2] == 'L') {
            uint32_t hel_len = eai_test_read_le32(&hdr[4]);
            if (hel_len >= 8 && hel_len <= 512) {
                uint8_t body[512];
                if (eai_test_recv_exact(client, body, (size_t)(hel_len - 8)) == 0) {
                    srv->hel_received = 1;
                }
            }
        }
        if (srv->hel_received) {
            uint32_t adv_len = srv->ack_len_override ? srv->ack_len_override : 28u;
            uint8_t ack[28];
            ack[0] = 'A'; ack[1] = 'C'; ack[2] = 'K'; ack[3] = 'F';
            eai_test_write_le32(&ack[4], adv_len);
            eai_test_write_le32(&ack[8], 0);
            eai_test_write_le32(&ack[12], 65536);
            eai_test_write_le32(&ack[16], 65536);
            eai_test_write_le32(&ack[20], 0);
            eai_test_write_le32(&ack[24], 0);
            if (srv->stall_after_hdr_ms > 0) {
                send(client, (const char *)ack, 8, 0);
                for (int w = 0; w < srv->stall_after_hdr_ms && !eai_test_stop_load(&srv->stop); w += 20) {
                    eai_test_sleep_ms(20);
                }
            } else {
                send(client, (const char *)ack, sizeof(ack), 0);
                uint8_t drain[128];
                int n;
                while ((n = recv(client, (char *)drain, sizeof(drain), 0)) > 0) {
                    srv->extra_bytes_after_hel += (size_t)n;
                }
            }
        }
        eai_test_sock_close(client);
    }
    eai_test_sock_close(srv->listen_sock);
    return EAI_TEST_THREAD_RET;
}

static void test_opcua_refuses_unimplemented_read_and_write(void)
{
    TEST(opcua_refuses_unimplemented_read_and_write);

    opcua_test_srv_t srv;
    memset(&srv, 0, sizeof(srv));
    int port = 0;
    srv.listen_sock = eai_test_start_loopback_listener(&port, 0);
    if (srv.listen_sock == EAI_TEST_SOCK_INVALID) { FAIL("start listener"); return; }

    eai_test_thread_t th;
    if (eai_test_thread_start(&th, opcua_test_server_thread, &srv) != 0) {
        eai_test_sock_close(srv.listen_sock);
        FAIL("thread start");
        return;
    }

    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    int ok = 0;
    uint8_t buf[64];
    memset(buf, 0x5A, sizeof(buf));
    size_t nread = 999;

    /* Before connect: must fail with EAI_ERR_CONNECT and leave canary buffer intact. */
    if (eai_connector_opcua_ops.read(&conn, "ns=2;s=Line1.Temperature", buf, sizeof(buf), &nread) != EAI_ERR_CONNECT ||
        nread != 0 ||
        eai_connector_opcua_ops.write(&conn, "ns=2;s=Line1.Setpoint", "99", 2) != EAI_ERR_CONNECT) {
        eai_connector_opcua_ops.disconnect(&conn);
        FAIL("disconnected read/write did not return EAI_ERR_CONNECT");
        goto join_srv;
    }

    char ep_url[64];
    snprintf(ep_url, sizeof(ep_url), "opc.tcp://127.0.0.1:%d", port);
    eai_kv_t bad_param = { .key = "endpoint", .value = NULL };
    eai_kv_t bad_timeout = { .key = "timeout_ms", .value = "0" };
#ifndef _WIN32
    /* Verify first failed connect() does not close fd 0 (guards .sock = SOCK_INVALID). */
    int pre_fd0 = dup(0);
    bool had_fd0 = (pre_fd0 >= 0);
    if (had_fd0) close(pre_fd0);
#endif
    if (eai_connector_opcua_ops.connect(&conn, &bad_param, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_opcua_ops.connect(&conn, NULL, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_opcua_ops.connect(&conn, &bad_timeout, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR) {
        FAIL("connect accepted malformed parameters or failed to set EAI_CONN_ERROR");
        goto join_srv;
    }
#ifndef _WIN32
    if (had_fd0) {
        int post_fd0 = dup(0);
        if (post_fd0 < 0) {
            FAIL("first invalid opcua connect() closed fd 0");
            goto join_srv;
        }
        close(post_fd0);
    }
#endif

    eai_kv_t param = { .key = "endpoint", .value = ep_url };
    if (eai_connector_opcua_ops.connect(&conn, &param, 1) != EAI_OK ||
        conn.state != EAI_CONN_CONNECTED) {
        FAIL("OPC-UA loopback connect failed");
        goto join_srv;
    }

    /* While connected: invalid args must return EAI_ERR_INVALID, and all valid
     * Read/Write calls must return EAI_ERR_UNSUPPORTED without writing `buf` or wire bytes. */
    if (eai_connector_opcua_ops.read(&conn, "", buf, sizeof(buf), &nread) != EAI_ERR_INVALID ||
        eai_connector_opcua_ops.write(&conn, "ns=2;s=Line1.Setpoint", NULL, 4) != EAI_ERR_INVALID) {
        eai_connector_opcua_ops.disconnect(&conn);
        FAIL("expected INVALID for empty node_id or NULL write payload");
        goto join_srv;
    }

    const char *nodes[] = {
        "ns=2;s=Line1.Temperature",
        "ns=2;s=Pressure",
        "ns=2;s=Status",
        "ns=2;s=UnknownNode",
    };
    for (size_t i = 0; i < sizeof(nodes) / sizeof(nodes[0]); i++) {
        nread = 123;
        if (eai_connector_opcua_ops.read(&conn, nodes[i], buf, sizeof(buf), &nread) != EAI_ERR_UNSUPPORTED ||
            nread != 0) {
            eai_connector_opcua_ops.disconnect(&conn);
            FAIL("connected opcua_read must return EAI_ERR_UNSUPPORTED");
            goto join_srv;
        }
        for (size_t b = 0; b < sizeof(buf); b++) {
            if (buf[b] != 0x5A) {
                eai_connector_opcua_ops.disconnect(&conn);
                FAIL("opcua_read wrote fabricated bytes into caller buffer");
                goto join_srv;
            }
        }
    }

    if (eai_connector_opcua_ops.write(&conn, "ns=2;s=Line1.Setpoint", "99", 2) != EAI_ERR_UNSUPPORTED) {
        eai_connector_opcua_ops.disconnect(&conn);
        FAIL("connected opcua_write must return EAI_ERR_UNSUPPORTED");
        goto join_srv;
    }

    /* Invalid reconnect while connected must tear down session and leave EAI_CONN_ERROR. */
    if (eai_connector_opcua_ops.connect(&conn, &bad_param, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_opcua_ops.read(&conn, "ns=2;s=Line1.Temperature", buf, sizeof(buf), &nread) != EAI_ERR_CONNECT) {
        eai_connector_opcua_ops.disconnect(&conn);
        FAIL("invalid reconnect did not tear down session cleanly");
        goto join_srv;
    }
    if (eai_connector_opcua_ops.disconnect(&conn) != EAI_OK ||
        conn.state != EAI_CONN_DISCONNECTED) {
        FAIL("disconnect failed");
        goto join_srv;
    }
    ok = 1;

join_srv:
    eai_test_stop_set(&srv.stop);
    eai_test_thread_join(th);
    if (ok) {
        if (srv.hel_received == 1 && srv.extra_bytes_after_hel == 0) {
            PASS();
        } else {
            FAIL("listener did not observe clean HEL-only wire exchange");
        }
    }
}

static void test_opcua_rejects_bad_ack_length(void)
{
    TEST(opcua_rejects_bad_ack_length);

    opcua_test_srv_t srv;
    memset(&srv, 0, sizeof(srv));
    srv.ack_len_override = 65536u;
    int port = 0;
    srv.listen_sock = eai_test_start_loopback_listener(&port, 0);
    if (srv.listen_sock == EAI_TEST_SOCK_INVALID) { FAIL("start listener"); return; }

    eai_test_thread_t th;
    if (eai_test_thread_start(&th, opcua_test_server_thread, &srv) != 0) {
        eai_test_sock_close(srv.listen_sock);
        FAIL("thread start");
        return;
    }

    char ep_url[64];
    snprintf(ep_url, sizeof(ep_url), "opc.tcp://127.0.0.1:%d", port);
    eai_kv_t params[2] = {
        { .key = "endpoint", .value = ep_url },
        { .key = "timeout_ms", .value = "500" },
    };
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    uint64_t t0 = eai_test_now_ms();
    eai_status_t st = eai_connector_opcua_ops.connect(&conn, params, 2);
    uint64_t elapsed = eai_test_now_ms() - t0;

    eai_test_stop_set(&srv.stop);
    eai_test_thread_join(th);

    if (st != EAI_ERR_CONNECT || conn.state != EAI_CONN_ERROR) {
        FAIL("expected EAI_ERR_CONNECT and EAI_CONN_ERROR for ack_len != 28");
        return;
    }
    if (elapsed > 2000u) {
        FAIL("bad ack_len took too long to reject");
        return;
    }
    PASS();
}

static void test_opcua_times_out_on_stalling_peer(void)
{
    TEST(opcua_times_out_on_stalling_peer);

    opcua_test_srv_t srv;
    memset(&srv, 0, sizeof(srv));
    srv.stall_after_hdr_ms = 2000;
    int port = 0;
    srv.listen_sock = eai_test_start_loopback_listener(&port, 0);
    if (srv.listen_sock == EAI_TEST_SOCK_INVALID) { FAIL("start listener"); return; }

    eai_test_thread_t th;
    if (eai_test_thread_start(&th, opcua_test_server_thread, &srv) != 0) {
        eai_test_sock_close(srv.listen_sock);
        FAIL("thread start");
        return;
    }

    char ep_url[64];
    snprintf(ep_url, sizeof(ep_url), "opc.tcp://127.0.0.1:%d", port);
    eai_kv_t params[2] = {
        { .key = "endpoint", .value = ep_url },
        { .key = "timeout_ms", .value = "150" },
    };
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    uint64_t t0 = eai_test_now_ms();
    eai_status_t st = eai_connector_opcua_ops.connect(&conn, params, 2);
    uint64_t elapsed = eai_test_now_ms() - t0;

    eai_test_stop_set(&srv.stop);
    eai_test_thread_join(th);

    if (st != EAI_ERR_CONNECT || conn.state != EAI_CONN_ERROR) {
        FAIL("expected EAI_ERR_CONNECT and EAI_CONN_ERROR on stalling ACK");
        return;
    }
    if (elapsed > 1500u) {
        FAIL("stalling ACK exceeded socket timeout");
        return;
    }
    PASS();
}
#else
static void test_opcua_refuses_unimplemented_read_and_write(void)
{
    TEST(opcua_refuses_unimplemented_read_and_write);
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    uint8_t buf[16];
    memset(buf, 0x5A, sizeof(buf));
    size_t nread = 99;
    if (eai_connector_opcua_ops.read(&conn, "ns=2;s=Line1.Temperature", buf, sizeof(buf), &nread) != EAI_ERR_UNSUPPORTED ||
        nread != 0 ||
        eai_connector_opcua_ops.write(&conn, "ns=2;s=Line1.Setpoint", "99", 2) != EAI_ERR_UNSUPPORTED) {
        FAIL("expected UNSUPPORTED on bare-metal opcua stub"); return;
    }
    for (size_t i = 0; i < sizeof(buf); i++) {
        if (buf[i] != 0x5A) { FAIL("bare-metal stub mutated buffer"); return; }
    }
    PASS();
}
static void test_opcua_rejects_bad_ack_length(void) {}
static void test_opcua_times_out_on_stalling_peer(void) {}
#endif

#include <time.h>

static void test_netsec_dtls_does_not_bypass_tls13_min(void)
{
    TEST(netsec_dtls_does_not_bypass_tls13_min);
    eai_netsec_config_t cfg = {
        .min_tls_version = EAI_TLS_1_3,
        .require_mtls = false,
        .enable_cert_pinning = false,
        .key_rotation_interval_hours = 720,
        .session_timeout_ms = 30000,
    };
    eai_fw_network_security_t ns;
    ns.initialized = true;
    eai_netsec_config_t bad_cfg = cfg;
    bad_cfg.min_tls_version = (eai_tls_version_t)99;
    if (eai_fw_netsec_init(&ns, &bad_cfg) != EAI_ERR_INVALID || ns.initialized) {
        FAIL("init did not reject invalid min_tls_version or left ns dirty");
        return;
    }
    if (eai_fw_netsec_init(&ns, &cfg) != EAI_OK) {
        FAIL("netsec init failed");
        return;
    }

    if (eai_fw_netsec_open_session(&ns, "edge.local", EAI_DTLS_1_2, false) != EAI_ERR_PERMISSION) {
        FAIL("DTLS 1.2 bypassed TLS 1.3 minimum");
        return;
    }
    if (eai_fw_netsec_open_session(&ns, "edge.local", (eai_tls_version_t)99, false) != EAI_ERR_INVALID) {
        FAIL("invalid TLS version enum was accepted");
        return;
    }
    if (eai_fw_netsec_open_session(&ns, "edge.local", EAI_TLS_1_3, false) != EAI_OK) {
        FAIL("TLS 1.3 session failed");
        return;
    }
    PASS();
}

static void test_netsec_enforces_pinning_revocation_and_expiry(void)
{
    TEST(netsec_enforces_pinning_revocation_and_expiry);
    uint64_t now = (uint64_t)time(NULL);
    eai_fw_network_security_t ns;
    if (eai_fw_netsec_init(&ns, NULL) != EAI_OK) {
        FAIL("netsec init failed");
        return;
    }

    /* Default enable_cert_pinning=true must refuse unknown and unpinned endpoints. */
    if (eai_fw_netsec_open_session(&ns, "unknown.local", EAI_TLS_1_3, false) != EAI_ERR_PERMISSION) {
        FAIL("pinning allowed unregistered endpoint");
        return;
    }
    if (eai_fw_netsec_add_cert(&ns, "svc.local", "sha256:1111", now - 60, now + 3600, false) != EAI_OK) {
        FAIL("add_cert failed");
        return;
    }
    if (eai_fw_netsec_open_session(&ns, "svc.local", EAI_TLS_1_3, false) != EAI_ERR_PERMISSION) {
        FAIL("pinning allowed unpinned cert");
        return;
    }
    if (eai_fw_netsec_pin_cert(&ns, "svc.local") != EAI_OK ||
        eai_fw_netsec_open_session(&ns, "svc.local", EAI_TLS_1_3, false) != EAI_OK) {
        FAIL("pinned valid cert failed to open session");
        return;
    }

    /* Revoked cert must fail open_session even when pinned. */
    if (eai_fw_netsec_revoke_cert(&ns, "svc.local") != EAI_OK ||
        eai_fw_netsec_open_session(&ns, "svc.local", EAI_TLS_1_3, false) != EAI_ERR_PERMISSION) {
        FAIL("revoked cert was allowed to open session");
        return;
    }

    /* Expired and not-yet-valid pinned certs must also fail open_session with EAI_ERR_PERMISSION,
     * while check_cert() preserves its finer EAI_ERR_TIMEOUT / EAI_ERR_INVALID codes. */
    if (eai_fw_netsec_add_cert(&ns, "expired.local", "sha256:2222", now - 7200, now - 60, false) != EAI_OK ||
        eai_fw_netsec_pin_cert(&ns, "expired.local") != EAI_OK ||
        eai_fw_netsec_check_cert(&ns, "expired.local") != EAI_ERR_TIMEOUT ||
        eai_fw_netsec_open_session(&ns, "expired.local", EAI_TLS_1_3, false) != EAI_ERR_PERMISSION) {
        FAIL("expired cert was not rejected cleanly");
        return;
    }
    if (eai_fw_netsec_add_cert(&ns, "future.local", "sha256:3333", now + 3600, now + 7200, false) != EAI_OK ||
        eai_fw_netsec_pin_cert(&ns, "future.local") != EAI_OK ||
        eai_fw_netsec_check_cert(&ns, "future.local") != EAI_ERR_INVALID ||
        eai_fw_netsec_open_session(&ns, "future.local", EAI_TLS_1_3, false) != EAI_ERR_PERMISSION) {
        FAIL("not-yet-valid cert was not rejected cleanly");
        return;
    }

    /* Even with pinning disabled, an explicitly registered revoked cert must fail. */
    ns.config.enable_cert_pinning = false;
    if (eai_fw_netsec_open_session(&ns, "unregistered.local", EAI_TLS_1_3, false) != EAI_OK ||
        eai_fw_netsec_open_session(&ns, "svc.local", EAI_TLS_1_3, false) != EAI_ERR_PERMISSION) {
        FAIL("revoked cert allowed when pinning disabled");
        return;
    }
    PASS();
}

static void test_netsec_add_cert_validation_and_duplicates(void)
{
    TEST(netsec_add_cert_validation_and_duplicates);
    uint64_t now = (uint64_t)time(NULL);
    eai_fw_network_security_t ns;
    if (eai_fw_netsec_init(&ns, NULL) != EAI_OK) {
        FAIL("netsec init failed");
        return;
    }

    char long_cn[sizeof(((eai_certificate_t *)0)->common_name) + 4];
    memset(long_cn, 'c', sizeof(long_cn) - 1);
    long_cn[sizeof(long_cn) - 1] = '\0';

    char long_fp[sizeof(((eai_certificate_t *)0)->fingerprint) + 4];
    memset(long_fp, 'f', sizeof(long_fp) - 1);
    long_fp[sizeof(long_fp) - 1] = '\0';

    if (eai_fw_netsec_add_cert(&ns, "", "sha256:a", now, now + 100, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_add_cert(&ns, "ok.local", "", now, now + 100, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_add_cert(&ns, long_cn, "sha256:a", now, now + 100, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_add_cert(&ns, "ok.local", long_fp, now, now + 100, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_add_cert(&ns, "ok.local", "sha256:a", now + 200, now + 100, false) != EAI_ERR_INVALID) {
        FAIL("add_cert accepted invalid/oversized/inverted arguments");
        return;
    }

    if (eai_fw_netsec_add_cert(&ns, "dup.local", "sha256:1", now, now + 100, false) != EAI_OK ||
        eai_fw_netsec_add_cert(&ns, "dup.local", "sha256:2", now, now + 100, false) != EAI_ERR_INVALID ||
        ns.cert_count != 1) {
        FAIL("add_cert allowed duplicate CN");
        return;
    }

    if (eai_fw_netsec_open_session(&ns, "", EAI_TLS_1_3, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_open_session(&ns, long_cn, EAI_TLS_1_3, false) != EAI_ERR_INVALID) {
        FAIL("open_session accepted empty or oversized endpoint");
        return;
    }
    PASS();
}

static void test_netsec_session_slots_reused_after_close(void)
{
    TEST(netsec_session_slots_reused_after_close);
    eai_netsec_config_t cfg = {
        .min_tls_version = EAI_TLS_1_2,
        .require_mtls = false,
        .enable_cert_pinning = false,
        .key_rotation_interval_hours = 720,
        .session_timeout_ms = 30000,
    };
    eai_fw_network_security_t ns;
    if (eai_fw_netsec_init(&ns, &cfg) != EAI_OK) {
        FAIL("netsec init failed");
        return;
    }

    /* Opening and closing more than EAI_NETSEC_MAX_SESSIONS sequentially must succeed. */
    for (int i = 0; i < EAI_NETSEC_MAX_SESSIONS + 5; i++) {
        if (eai_fw_netsec_open_session(&ns, "seq.local", EAI_TLS_1_3, false) != EAI_OK ||
            eai_fw_netsec_close_session(&ns, "seq.local") != EAI_OK) {
            FAIL("sequential open/close exhausted session table");
            return;
        }
    }

    /* Filling all EAI_NETSEC_MAX_SESSIONS concurrent slots must hit EAI_ERR_NOMEM on the next. */
    char ep[32];
    for (int i = 0; i < EAI_NETSEC_MAX_SESSIONS; i++) {
        snprintf(ep, sizeof(ep), "peer-%d.local", i);
        if (eai_fw_netsec_open_session(&ns, ep, EAI_TLS_1_3, false) != EAI_OK) {
            FAIL("concurrent open_session failed before limit");
            return;
        }
    }
    if (eai_fw_netsec_open_session(&ns, "overflow.local", EAI_TLS_1_3, false) != EAI_ERR_NOMEM) {
        FAIL("expected NOMEM when all session slots are active");
        return;
    }
    if (eai_fw_netsec_close_session(&ns, "peer-0.local") != EAI_OK ||
        eai_fw_netsec_open_session(&ns, "reclaimed.local", EAI_TLS_1_3, false) != EAI_OK) {
        FAIL("closed slot was not reclaimed");
        return;
    }
    PASS();
}
static void test_netsec_expiring_certs_accuracy(void)
{
    TEST(netsec_expiring_certs_accuracy);
    uint64_t now = (uint64_t)time(NULL);
    eai_fw_network_security_t ns;
    if (eai_fw_netsec_init(&ns, NULL) != EAI_OK) {
        FAIL("netsec init failed");
        return;
    }

    /* 1 expiring in 10 days, 1 expiring in 60 days, 1 expired, 1 revoked. */
    if (eai_fw_netsec_add_cert(&ns, "soon.local", "sha256:1", now - 60, now + 10ULL * 86400ULL, false) != EAI_OK ||
        eai_fw_netsec_add_cert(&ns, "later.local", "sha256:2", now - 60, now + 60ULL * 86400ULL, false) != EAI_OK ||
        eai_fw_netsec_add_cert(&ns, "old.local", "sha256:3", now - 1000, now - 10, false) != EAI_OK ||
        eai_fw_netsec_add_cert(&ns, "rev.local", "sha256:4", now - 60, now + 5ULL * 86400ULL, false) != EAI_OK ||
        eai_fw_netsec_revoke_cert(&ns, "rev.local") != EAI_OK) {
        FAIL("setup certs failed");
        return;
    }

    if (eai_fw_netsec_expiring_certs(&ns, 30) != 1) {
        FAIL("expected exactly 1 cert expiring within 30 days");
        return;
    }
    if (eai_fw_netsec_expiring_certs(&ns, UINT32_MAX) != 2) {
        FAIL("expected 2 valid non-revoked certs for UINT32_MAX days");
        return;
    }
    if (eai_fw_netsec_expired_certs(&ns) != 1 || eai_fw_netsec_expired_certs(NULL) != 0) {
        FAIL("expected exactly 1 already-expired non-revoked cert");
        return;
    }
    PASS();
}

static void test_netsec_duplicate_and_aliased_sessions(void)
{
    TEST(netsec_duplicate_and_aliased_sessions);
    eai_netsec_config_t cfg = {
        .min_tls_version = EAI_TLS_1_2,
        .require_mtls = false,
        .enable_cert_pinning = false,
        .key_rotation_interval_hours = 720,
        .session_timeout_ms = 30000,
    };
    eai_fw_network_security_t ns;
    if (eai_fw_netsec_init(&ns, &cfg) != EAI_OK) {
        FAIL("netsec init failed");
        return;
    }

    /* Repeated open_session to the same live endpoint must refresh rather than consume slots. */
    for (int i = 0; i < 5; i++) {
        if (eai_fw_netsec_open_session(&ns, "dup.local", EAI_TLS_1_3, i > 0) != EAI_OK) {
            FAIL("duplicate open_session failed");
            return;
        }
    }
    if (ns.session_count != 1 || !ns.sessions[0].active || !ns.sessions[0].mutual_tls) {
        FAIL("duplicate open_session allocated extra slots or failed to refresh");
        return;
    }
    if (eai_fw_netsec_close_session(&ns, "dup.local") != EAI_OK ||
        eai_fw_netsec_close_session(&ns, "dup.local") != EAI_ERR_NOT_FOUND) {
        FAIL("close_session left duplicate active session behind");
        return;
    }

    /* Reopening using the closed slot's own endpoint pointer must preserve the endpoint string. */
    if (eai_fw_netsec_open_session(&ns, ns.sessions[0].endpoint, EAI_TLS_1_3, false) != EAI_OK ||
        !ns.sessions[0].active ||
        strcmp(ns.sessions[0].endpoint, "dup.local") != 0) {
        FAIL("aliasing closed session endpoint corrupted reopened slot");
        return;
    }
    PASS();
}

static void test_netsec_rejects_out_of_range_counts(void)
{
    TEST(netsec_rejects_out_of_range_counts);
    eai_netsec_config_t cfg = {
        .min_tls_version = EAI_TLS_1_2,
        .require_mtls = false,
        .enable_cert_pinning = false,
        .key_rotation_interval_hours = 720,
        .session_timeout_ms = 30000,
    };
    eai_fw_network_security_t ns;
    if (eai_fw_netsec_init(&ns, &cfg) != EAI_OK) {
        FAIL("netsec init failed");
        return;
    }
    if (eai_fw_netsec_add_cert(&ns, "counts.local", "AA:BB", 0, UINT64_MAX, false) != EAI_OK) {
        FAIL("baseline add_cert failed");
        return;
    }

    /* A cert_count beyond the array capacity would make every CN lookup read past
     * certs[] before any capacity check runs. Each entry point must refuse it. */
    int saved_certs = ns.cert_count;
    ns.cert_count = EAI_NETSEC_MAX_CERTS + 7;
    if (eai_fw_netsec_add_cert(&ns, "other.local", "CC:DD", 0, UINT64_MAX, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_replace_cert(&ns, "counts.local", "EE:FF", 0, UINT64_MAX, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_pin_cert(&ns, "counts.local") != EAI_ERR_INVALID ||
        eai_fw_netsec_revoke_cert(&ns, "counts.local") != EAI_ERR_INVALID ||
        eai_fw_netsec_check_cert(&ns, "counts.local") != EAI_ERR_INVALID ||
        eai_fw_netsec_open_session(&ns, "counts.local", EAI_TLS_1_3, false) != EAI_ERR_INVALID) {
        FAIL("oversized cert_count was not refused at the boundary");
        return;
    }
    /* Read-only accessors keep their documented count contract rather than inventing
     * a negative sentinel, but must not walk the array either. */
    if (eai_fw_netsec_expiring_certs(&ns, 30) != 0 || eai_fw_netsec_expired_certs(&ns) != 0) {
        FAIL("count accessors walked an out-of-range cert_count");
        return;
    }
    ns.cert_count = -1;
    if (eai_fw_netsec_check_cert(&ns, "counts.local") != EAI_ERR_INVALID) {
        FAIL("negative cert_count was not refused");
        return;
    }
    ns.cert_count = saved_certs;

    /* Same for session_count, which open_session/close_session iterate. */
    ns.session_count = EAI_NETSEC_MAX_SESSIONS + 3;
    if (eai_fw_netsec_open_session(&ns, "counts.local", EAI_TLS_1_3, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_close_session(&ns, "counts.local") != EAI_ERR_INVALID) {
        FAIL("oversized session_count was not refused at the boundary");
        return;
    }
    ns.session_count = 0;

    /* A valid context still works afterwards: the guard rejects, it does not latch. */
    if (eai_fw_netsec_open_session(&ns, "counts.local", EAI_TLS_1_3, false) != EAI_OK ||
        ns.session_count != 1) {
        FAIL("guard refused a well-formed context");
        return;
    }
    PASS();
}

static void test_sc_duplicate_name_blocked_vendor_not_shadowed(void)
{
    TEST(sc_duplicate_name_blocked_vendor_not_shadowed);
    eai_fw_supply_chain_t sc;
    if (eai_fw_sc_init(&sc, "app", "1.0.0") != EAI_OK ||
        eai_fw_sc_verify_all(&sc) != EAI_ERR_NOT_FOUND ||
        sc.all_verified) {
        FAIL("sc init failed or empty SBOM verify_all passed vacuously");
        return;
    }

    if (eai_fw_sc_add_component(&sc, "libcrypto", "1.0", "trusted-vendor",
                                "sha256:aaa", EAI_LICENSE_MIT) != EAI_OK ||
        eai_fw_sc_add_component(&sc, "libcrypto", "2.0", "blocked-vendor",
                                "sha256:bbb", EAI_LICENSE_MIT) != EAI_OK ||
        eai_fw_sc_set_vendor_trust(&sc, "trusted-vendor", EAI_VENDOR_VERIFIED) != EAI_OK ||
        eai_fw_sc_set_vendor_trust(&sc, "blocked-vendor", EAI_VENDOR_BLOCKED) != EAI_OK) {
        FAIL("setup for duplicate-name SBOM failed");
        return;
    }

    /* Non-blocked duplicate entry must not shadow blocked-vendor entry in verify_all/verify_component. */
    if (eai_fw_sc_verify_all(&sc) != EAI_ERR_PERMISSION ||
        sc.all_verified ||
        !sc.components[0].integrity_verified ||
        sc.components[1].integrity_verified) {
        FAIL("verify_all allowed blocked-vendor component shadowed by duplicate name");
        return;
    }
    /* Pre-set stale verified flags on the blocked slot and sc->all_verified to prove
     * verify_component() itself clears them rather than relying on verify_all(). */
    sc.components[1].integrity_verified = true;
    sc.all_verified = true;
    if (eai_fw_sc_verify_component(&sc, "libcrypto") != EAI_ERR_PERMISSION ||
        sc.all_verified ||
        sc.components[1].integrity_verified) {
        FAIL("verify_component missed duplicate-name blocked entry or failed to clear stale flags");
        return;
    }

    /* Vulnerability flagging applies to all entries matching the component name. */
    if (eai_fw_sc_flag_vulnerability(&sc, "libcrypto", "CVE-2026-0001") != EAI_OK ||
        !sc.components[0].vulnerability_known ||
        !sc.components[1].vulnerability_known ||
        strcmp(sc.components[1].vulnerability_id, "CVE-2026-0001") != 0) {
        FAIL("flag_vulnerability missed duplicate-name entry");
        return;
    }
    PASS();
}

static void test_sc_trust_downgrade_and_add_invalidate_verification(void)
{
    TEST(sc_trust_downgrade_and_add_invalidate_verification);
    eai_fw_supply_chain_t sc;
    if (eai_fw_sc_init(&sc, "app2", "1.0.0") != EAI_OK ||
        eai_fw_sc_add_component(&sc, "mod1", "1.0", "vendor-x",
                                "sha256:ccc", EAI_LICENSE_MIT) != EAI_OK ||
        eai_fw_sc_set_vendor_trust(&sc, "vendor-x", EAI_VENDOR_TRUSTED) != EAI_OK ||
        eai_fw_sc_verify_all(&sc) != EAI_OK ||
        !sc.all_verified || !sc.components[0].integrity_verified) {
        FAIL("initial verification failed");
        return;
    }

    /* Adding a new unverified component must clear all_verified. */
    if (eai_fw_sc_add_component(&sc, "mod2", "1.0", "vendor-y",
                                "sha256:ddd", EAI_LICENSE_MIT) != EAI_OK ||
        sc.all_verified ||
        sc.components[1].integrity_verified) {
        FAIL("add_component left all_verified stale");
        return;
    }
    if (eai_fw_sc_verify_all(&sc) != EAI_OK || !sc.all_verified) {
        FAIL("re-verify_all failed");
        return;
    }

    /* Blocking vendor-x must clear integrity_verified and all_verified immediately. */
    if (eai_fw_sc_set_vendor_trust(&sc, "vendor-x", EAI_VENDOR_BLOCKED) != EAI_OK ||
        sc.components[0].integrity_verified ||
        sc.all_verified) {
        FAIL("blocking vendor left integrity_verified or all_verified stale");
        return;
    }
    sc.components[0].integrity_verified = true;
    sc.all_verified = true;
    if (eai_fw_sc_verify_component(&sc, "mod1") != EAI_ERR_PERMISSION ||
        sc.components[0].integrity_verified ||
        sc.all_verified) {
        FAIL("verify_component accepted or left blocked component verified");
        return;
    }

    /* Downgrading vendor-y to UNTRUSTED must clear integrity_verified and refuse verification. */
    if (eai_fw_sc_set_vendor_trust(&sc, "vendor-y", EAI_VENDOR_UNTRUSTED) != EAI_OK ||
        sc.components[1].integrity_verified ||
        eai_fw_sc_verify_component(&sc, "mod2") != EAI_ERR_PERMISSION ||
        sc.components[1].integrity_verified ||
        eai_fw_sc_verify_all(&sc) != EAI_ERR_PERMISSION ||
        sc.all_verified) {
        FAIL("downgrading to UNTRUSTED left integrity_verified stale or passed verification");
        return;
    }
    PASS();
}

static void test_sc_validation_bounds_and_license(void)
{
    TEST(sc_validation_bounds_and_license);
    eai_fw_supply_chain_t sc;
    if (eai_fw_sc_init(&sc, "app3", "1.0.0") != EAI_OK) {
        FAIL("init failed");
        return;
    }

    char long_name[EAI_SBOM_NAME_MAX + 8];
    memset(long_name, 'n', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';

    char long_vuln[40];
    memset(long_vuln, 'v', sizeof(long_vuln) - 1);
    long_vuln[sizeof(long_vuln) - 1] = '\0';

    /* Unterminated buffer of exact EAI_SBOM_HASH_MAX bytes must be rejected via bounded scan;
     * terminated string of max length (EAI_SBOM_HASH_MAX - 1) must be accepted. */
    char unterminated_hash[EAI_SBOM_HASH_MAX];
    memset(unterminated_hash, 'a', sizeof(unterminated_hash));
    char max_hash[EAI_SBOM_HASH_MAX];
    memset(max_hash, 'b', sizeof(max_hash) - 1);
    max_hash[sizeof(max_hash) - 1] = '\0';

    if (eai_fw_sc_init(&sc, "", "1.0") != EAI_ERR_INVALID ||
        eai_fw_sc_init(&sc, long_name, "1.0") != EAI_ERR_INVALID ||
        eai_fw_sc_add_component(&sc, "", "1.0", "v", "h", EAI_LICENSE_MIT) != EAI_ERR_INVALID ||
        eai_fw_sc_add_component(&sc, long_name, "1.0", "v", "h", EAI_LICENSE_MIT) != EAI_ERR_INVALID ||
        eai_fw_sc_add_component(&sc, "a", "", "v", "h", EAI_LICENSE_MIT) != EAI_ERR_INVALID ||
        eai_fw_sc_add_component(&sc, "a", "1.0", "", "h", EAI_LICENSE_MIT) != EAI_ERR_INVALID ||
        eai_fw_sc_add_component(&sc, "a", "1.0", "v", "", EAI_LICENSE_MIT) != EAI_ERR_INVALID ||
        eai_fw_sc_add_component(&sc, "a", "1.0", "v", unterminated_hash, EAI_LICENSE_MIT) != EAI_ERR_INVALID ||
        eai_fw_sc_add_component(&sc, "a", "1.0", "v", "h", (eai_license_type_t)99) != EAI_ERR_INVALID ||
        eai_fw_sc_set_vendor_trust(&sc, "missing", EAI_VENDOR_TRUSTED) != EAI_ERR_NOT_FOUND ||
        eai_fw_sc_set_vendor_trust(&sc, "v", (eai_vendor_trust_t)99) != EAI_ERR_INVALID) {
        FAIL("supply_chain validation accepted invalid inputs");
        return;
    }

    if (eai_fw_sc_add_component(&sc, "gpl-dep", "1.0", "open", max_hash,
                                EAI_LICENSE_GPL_3_0) != EAI_OK ||
        strlen(sc.components[0].hash) != EAI_SBOM_HASH_MAX - 1 ||
        eai_fw_sc_flag_vulnerability(&sc, "gpl-dep", long_vuln) != EAI_ERR_INVALID ||
        eai_fw_sc_flag_vulnerability(&sc, "gpl-dep", "") != EAI_ERR_INVALID ||
        eai_fw_sc_license_compatible(&sc, EAI_LICENSE_MIT) ||
        eai_fw_sc_license_compatible(&sc, EAI_LICENSE_PROPRIETARY) ||
        !eai_fw_sc_license_compatible(&sc, EAI_LICENSE_GPL_3_0)) {
        FAIL("license check or vulnerability validation failed");
        return;
    }

    /* Out-of-range sc->count must be refused cleanly without OOB reads. */
    int saved = sc.count;
    sc.count = EAI_SBOM_MAX_COMPONENTS + 4;
    if (eai_fw_sc_verify_all(&sc) != EAI_ERR_INVALID ||
        eai_fw_sc_add_component(&sc, "x", "1", "v", "h", EAI_LICENSE_MIT) != EAI_ERR_INVALID ||
        eai_fw_sc_count_by_trust(&sc, EAI_VENDOR_UNKNOWN) != 0) {
        sc.count = saved;
        FAIL("out-of-range sc->count was not refused");
        return;
    }
    sc.count = saved;
    if (eai_fw_sc_count_by_trust(&sc, EAI_VENDOR_UNKNOWN) != 1) {
        FAIL("valid context count failed after guard");
        return;
    }

    /* Flagging a CVE invalidates verification state and refuses subsequent verify_* calls. */
    eai_fw_supply_chain_t cve_sc;
    if (eai_fw_sc_init(&cve_sc, "cve-app", "1.0.0") != EAI_OK ||
        eai_fw_sc_add_component(&cve_sc, "libz", "1.3", "trusted-vendor",
                                "sha256:zzz", EAI_LICENSE_MIT) != EAI_OK ||
        eai_fw_sc_set_vendor_trust(&cve_sc, "trusted-vendor", EAI_VENDOR_TRUSTED) != EAI_OK ||
        eai_fw_sc_verify_all(&cve_sc) != EAI_OK ||
        !cve_sc.all_verified || !cve_sc.components[0].integrity_verified) {
        FAIL("setup for CVE invalidation check failed");
        return;
    }
    if (eai_fw_sc_flag_vulnerability(&cve_sc, "libz", "CVE-2026-9999") != EAI_OK ||
        !cve_sc.components[0].vulnerability_known ||
        cve_sc.components[0].integrity_verified ||
        cve_sc.all_verified ||
        eai_fw_sc_verify_all(&cve_sc) != EAI_ERR_PERMISSION ||
        cve_sc.all_verified ||
        cve_sc.components[0].integrity_verified) {
        FAIL("flag_vulnerability left verification intact or allowed re-verification");
        return;
    }
    cve_sc.components[0].integrity_verified = true;
    cve_sc.all_verified = true;
    if (eai_fw_sc_verify_component(&cve_sc, "libz") != EAI_ERR_PERMISSION ||
        cve_sc.components[0].integrity_verified ||
        cve_sc.all_verified) {
        FAIL("verify_component passed vulnerable component or left stale flags");
        return;
    }
    PASS();
}

static void test_netsec_replace_cert_lifecycle(void)
{
    TEST(netsec_replace_cert_lifecycle);
    uint64_t now = (uint64_t)time(NULL);
    eai_fw_network_security_t ns;
    if (eai_fw_netsec_init(&ns, NULL) != EAI_OK) {
        FAIL("netsec init failed");
        return;
    }

    /* Missing CN -> EAI_ERR_NOT_FOUND; invalid/inverted args -> EAI_ERR_INVALID. */
    if (eai_fw_netsec_replace_cert(&ns, "missing.local", "sha256:00",
                                   now - 60, now + 3600, false) != EAI_ERR_NOT_FOUND ||
        eai_fw_netsec_replace_cert(NULL, "a.local", "sha256:00",
                                   now, now + 100, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_replace_cert(&ns, NULL, "sha256:00",
                                   now, now + 100, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_replace_cert(&ns, "", "sha256:00",
                                   now, now + 100, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_replace_cert(&ns, "a.local", "",
                                   now, now + 100, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_replace_cert(&ns, "a.local", "sha256:00",
                                   now + 200, now + 100, false) != EAI_ERR_INVALID) {
        FAIL("replace_cert validation checks did not return expected error codes");
        return;
    }

    /* Register, pin, open an active session, then revoke. */
    if (eai_fw_netsec_add_cert(&ns, "api.local", "AB:CD",
                               now - 60, now + 3600, false) != EAI_OK ||
        eai_fw_netsec_pin_cert(&ns, "api.local") != EAI_OK ||
        eai_fw_netsec_open_session(&ns, "api.local", EAI_TLS_1_3, false) != EAI_OK ||
        eai_fw_netsec_revoke_cert(&ns, "api.local") != EAI_OK ||
        eai_fw_netsec_check_cert(&ns, "api.local") != EAI_ERR_PERMISSION) {
        FAIL("setup for revoked cert replacement failed");
        return;
    }

    /* Invalid replace leaves existing certificate untouched. */
    if (eai_fw_netsec_replace_cert(&ns, "api.local", "EF:01",
                                   now + 200, now + 100, true) != EAI_ERR_INVALID ||
        strcmp(ns.certs[0].fingerprint, "AB:CD") != 0 ||
        ns.certs[0].status != EAI_CERT_REVOKED ||
        !ns.certs[0].pinned) {
        FAIL("failed replace_cert modified existing slot");
        return;
    }

    /* Revocation binds to the normalized fingerprint token: identical, case-folded,
     * and separator-stripped renderings must all be refused with EAI_ERR_PERMISSION. */
    const char *equivalent_fps[] = { "AB:CD", "ab:cd", "ABCD", "ab-cd" };
    for (size_t i = 0; i < sizeof(equivalent_fps) / sizeof(equivalent_fps[0]); i++) {
        if (eai_fw_netsec_replace_cert(&ns, "api.local", equivalent_fps[i],
                                       now - 30, now + 7200, false) != EAI_ERR_PERMISSION ||
            ns.certs[0].status != EAI_CERT_REVOKED ||
            eai_fw_netsec_check_cert(&ns, "api.local") != EAI_ERR_PERMISSION) {
            FAIL("replace_cert reinstated revoked cert with equivalent fingerprint");
            return;
        }
    }
    if (eai_fw_netsec_replace_cert(&ns, "api.local", ":::",
                                   now - 30, now + 7200, false) != EAI_ERR_INVALID) {
        FAIL("replace_cert accepted separator-only fingerprint");
        return;
    }

    /* Case-variant CN re-registration with revoked key material must be refused
     * (RFC 4343 ASCII case-insensitive CN binding), and both casings must still fail. */
    if (eai_fw_netsec_add_cert(&ns, "API.local", "AB:CD",
                               now - 30, now + 7200, false) != EAI_ERR_INVALID ||
        eai_fw_netsec_replace_cert(&ns, "API.local", "ab:cd",
                                   now - 30, now + 7200, false) != EAI_ERR_PERMISSION ||
        eai_fw_netsec_check_cert(&ns, "api.local") != EAI_ERR_PERMISSION ||
        eai_fw_netsec_check_cert(&ns, "API.local") != EAI_ERR_PERMISSION ||
        eai_fw_netsec_open_session(&ns, "API.local", EAI_TLS_1_3, false) != EAI_ERR_PERMISSION ||
        ns.cert_count != 1) {
        FAIL("case-variant CN bypassed revocation binding");
        return;
    }

    /* Replace in place (passing aliased CN pointer) clears revocation and pinned. */
    if (eai_fw_netsec_replace_cert(&ns, ns.certs[0].common_name, "EF:01",
                                   now - 30, now + 7200, true) != EAI_OK ||
        ns.cert_count != 1 ||
        strcmp(ns.certs[0].common_name, "api.local") != 0 ||
        strcmp(ns.certs[0].fingerprint, "EF:01") != 0 ||
        ns.certs[0].status != EAI_CERT_VALID ||
        !ns.certs[0].is_ca ||
        ns.certs[0].pinned) {
        FAIL("replace_cert did not update slot cleanly or inherited pinned flag");
        return;
    }

    /* Existing open session is undisturbed, while new sessions require re-pinning. */
    if (ns.session_count != 1 || !ns.sessions[0].active) {
        FAIL("replace_cert closed an existing session");
        return;
    }
    if (eai_fw_netsec_open_session(&ns, "api.local", EAI_TLS_1_3, false) != EAI_ERR_PERMISSION ||
        eai_fw_netsec_pin_cert(&ns, "api.local") != EAI_OK ||
        eai_fw_netsec_open_session(&ns, "api.local", EAI_TLS_1_3, false) != EAI_OK ||
        eai_fw_netsec_open_session(&ns, "API.local", EAI_TLS_1_3, false) != EAI_OK ||
        ns.session_count != 1 ||
        eai_fw_netsec_close_session(&ns, "Api.Local") != EAI_OK ||
        ns.sessions[0].active ||
        eai_fw_netsec_close_session(&ns, "api.local") != EAI_ERR_NOT_FOUND) {
        FAIL("re-pinning or case-insensitive session lifecycle after replace_cert failed");
        return;
    }

    /* Fill remaining cert slots to capacity and replace an expired entry at full capacity. */
    if (eai_fw_netsec_add_cert(&ns, "expired.local", "11:11",
                               now - 7200, now - 60, false) != EAI_OK ||
        eai_fw_netsec_check_cert(&ns, "expired.local") != EAI_ERR_TIMEOUT) {
        FAIL("failed adding expired test certificate");
        return;
    }
    for (int i = ns.cert_count; i < EAI_NETSEC_MAX_CERTS; i++) {
        char cn[32];
        snprintf(cn, sizeof(cn), "filler-%d.local", i);
        if (eai_fw_netsec_add_cert(&ns, cn, "FF:00",
                                   now - 60, now + 3600, false) != EAI_OK) {
            FAIL("failed filling cert table to EAI_NETSEC_MAX_CERTS");
            return;
        }
    }
    if (eai_fw_netsec_replace_cert(&ns, "expired.local", "22:22",
                                   now - 60, now + 86400, false) != EAI_OK ||
        ns.cert_count != EAI_NETSEC_MAX_CERTS ||
        strcmp(ns.certs[1].fingerprint, "22:22") != 0 ||
        eai_fw_netsec_check_cert(&ns, "expired.local") != EAI_OK) {
        FAIL("replace_cert failed on an expired slot when table is full");
        return;
    }

    PASS();
}

static void test_fw_modbus_ops_linkage(void)
{
    TEST(fw_modbus_ops_linkage);
    if (!eai_connector_modbus_ops.name ||
        strcmp(eai_connector_modbus_ops.name, "modbus") != 0 ||
        eai_connector_modbus_ops.type != EAI_CONN_MODBUS ||
        !eai_connector_modbus_ops.connect ||
        !eai_connector_modbus_ops.read) {
        FAIL("eai_connector_modbus_ops descriptor incomplete");
        return;
    }
#ifdef EAI_HAS_HOST_SOCKETS
    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));
    uint8_t buf[8] = {0};
    size_t nread = 0;
    if (eai_connector_modbus_ops.read(&conn, "0", buf, sizeof(buf), &nread) != EAI_ERR_CONNECT) {
        FAIL("disconnected modbus read did not return EAI_ERR_CONNECT");
        return;
    }
#endif
    PASS();
}

static eai_fw_orchestrator_t *g_orch_cb_target = NULL;
static int g_orch_tool_calls = 0;

static eai_status_t orch_test_count_tool(const eai_kv_t *args, int count, eai_tool_result_t *res)
{
    (void)args; (void)count;
    g_orch_tool_calls++;
    if (res) memset(res, 0, sizeof(*res));
    return EAI_OK;
}

static eai_status_t orch_test_pause_tool(const eai_kv_t *args, int count, eai_tool_result_t *res)
{
    (void)args; (void)count;
    g_orch_tool_calls++;
    if (res) memset(res, 0, sizeof(*res));
    if (g_orch_cb_target) return eai_fw_orch_pause(g_orch_cb_target);
    return EAI_ERR_INVALID;
}

static eai_status_t orch_test_reset_tool(const eai_kv_t *args, int count, eai_tool_result_t *res)
{
    (void)args; (void)count;
    g_orch_tool_calls++;
    if (res) memset(res, 0, sizeof(*res));
    if (g_orch_cb_target) eai_fw_orch_reset(g_orch_cb_target);
    return EAI_OK;
}

static eai_status_t orch_test_reset_fail_tool(const eai_kv_t *args, int count, eai_tool_result_t *res)
{
    (void)args; (void)count;
    g_orch_tool_calls++;
    if (res) memset(res, 0, sizeof(*res));
    if (g_orch_cb_target) eai_fw_orch_reset(g_orch_cb_target);
    return EAI_ERR_IO;
}

static void test_policy_wildcard_null_and_bounds(void)
{
    TEST(policy_wildcard_null_and_bounds);
    eai_fw_policy_t pol;
    eai_fw_policy_init(&pol);

    eai_policy_rule_t bad_null = { .subject = "*", .resource = NULL, .operation = "exec", .action = EAI_POLICY_DENY };
    eai_policy_rule_t bad_act = { .subject = "*", .resource = "*", .operation = "*", .action = (eai_policy_action_t)99 };
    if (eai_fw_policy_add_rule(&pol, &bad_null) != EAI_ERR_INVALID ||
        eai_fw_policy_add_rule(&pol, &bad_act) != EAI_ERR_INVALID ||
        pol.rule_count != 0) {
        FAIL("add_rule accepted NULL field or invalid action");
        return;
    }

    eai_policy_rule_t audit_all = { .subject = "*", .resource = "*", .operation = "*", .action = EAI_POLICY_AUDIT };
    eai_policy_rule_t deny_all = { .subject = "*", .resource = "*", .operation = "*", .action = EAI_POLICY_DENY };
    if (eai_fw_policy_add_rule(&pol, &audit_all) != EAI_OK ||
        eai_fw_policy_check(&pol, NULL, NULL, NULL) != EAI_POLICY_AUDIT) {
        FAIL("wildcard audit rule failed with NULL attributes");
        return;
    }

    eai_fw_policy_init(&pol);
    if (eai_fw_policy_add_rule(&pol, &deny_all) != EAI_OK ||
        eai_fw_policy_check(&pol, "orchestrator", NULL, "exec") != EAI_POLICY_DENY ||
        eai_fw_policy_check(&pol, NULL, "res", NULL) != EAI_POLICY_DENY) {
        FAIL("wildcard deny rule bypassed when attributes were NULL");
        return;
    }

    pol.rule_count = -1;
    if (eai_fw_policy_check(&pol, "a", "b", "c") != EAI_POLICY_DENY) {
        FAIL("negative rule_count did not fail closed");
        return;
    }
    pol.rule_count = EAI_POLICY_MAX_RULES + 1;
    if (eai_fw_policy_check(&pol, "a", "b", "c") != EAI_POLICY_DENY) {
        FAIL("overflowed rule_count did not fail closed");
        return;
    }
    if (eai_fw_policy_check(NULL, "a", "b", "c") != EAI_POLICY_DENY) {
        FAIL("NULL policy did not fail closed");
        return;
    }
    PASS();
}

static void test_orch_policy_enforcement_and_bounds(void)
{
    TEST(orch_policy_enforcement_and_bounds);
    eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);
    eai_tool_t t = { .name = "count_tool", .description = "count", .exec = orch_test_count_tool };
    eai_tool_register(&reg, &t);

    eai_fw_policy_t pol;
    eai_fw_policy_init(&pol); /* allow_external_tools == false */

    eai_fw_orchestrator_t orch;
    eai_fw_orch_init(&orch, NULL, &reg, NULL, &pol);

    eai_workflow_t tool_wf = {
        .name = "tool-wf",
        .step_count = 1,
        .steps = {{
            .type = EAI_STEP_TOOL_CALL, .name = "s0", .target = "count_tool",
            .next_on_success = -1, .next_on_failure = -1
        }},
    };
    g_orch_tool_calls = 0;
    if (eai_fw_orch_load_workflow(&orch, &tool_wf) != EAI_OK ||
        eai_fw_orch_run(&orch) != EAI_ERR_PERMISSION ||
        g_orch_tool_calls != 0) {
        FAIL("allow_external_tools == false did not block tool call");
        return;
    }

    pol.allow_external_tools = true;
    if (eai_fw_orch_run(&orch) != EAI_OK || g_orch_tool_calls != 1) {
        FAIL("tool call failed when allow_external_tools == true");
        return;
    }

    /* Setting pol.allow_on_device_learning = false blocks LEARN, FEEDBACK, PREFERENCE,
     * and direct adaptive calls. */
    pol.allow_on_device_learning = false;
    eai_workflow_t learn_wf = {
        .name = "learn-wf",
        .step_count = 1,
        .steps = {{
            .type = EAI_STEP_LEARN, .name = "learn0", .target = NULL,
            .next_on_success = -1, .next_on_failure = -1
        }},
    };
    if (eai_fw_orch_load_workflow(&orch, &learn_wf) != EAI_OK ||
        eai_fw_orch_run(&orch) != EAI_ERR_PERMISSION) {
        FAIL("allow_on_device_learning == false did not block EAI_STEP_LEARN");
        return;
    }
    learn_wf.steps[0].type = EAI_STEP_FEEDBACK;
    if (eai_fw_orch_run(&orch) != EAI_ERR_PERMISSION) {
        FAIL("allow_on_device_learning == false did not block EAI_STEP_FEEDBACK");
        return;
    }
    learn_wf.steps[0].type = EAI_STEP_PREFERENCE;
    if (eai_fw_orch_run(&orch) != EAI_ERR_PERMISSION) {
        FAIL("allow_on_device_learning == false did not block EAI_STEP_PREFERENCE");
        return;
    }

    eai_fw_adaptive_t adaptive;
    if (eai_fw_adaptive_init(&adaptive, NULL, NULL) != EAI_ERR_INVALID) {
        FAIL("adaptive_init accepted NULL policy");
        return;
    }
    eai_fw_adaptive_init(&adaptive, NULL, &pol);
    if (eai_fw_adaptive_should_train(&adaptive, 1024, 30.0f) ||
        eai_fw_adaptive_update_preferences(&adaptive, 1.0f) != EAI_ERR_PERMISSION ||
        eai_fw_adaptive_record_feedback(&adaptive, 0.9f, "ctx", "in", "out") != EAI_ERR_PERMISSION ||
        eai_fw_adaptive_run_training_cycle(&adaptive) != EAI_ERR_PERMISSION) {
        eai_fw_adaptive_shutdown(&adaptive);
        FAIL("adaptive callee did not enforce allow_on_device_learning == false");
        return;
    }
    pol.allow_on_device_learning = true;
    adaptive.policy = NULL;
    if (eai_fw_adaptive_should_train(&adaptive, 1024, 30.0f) ||
        eai_fw_adaptive_update_preferences(&adaptive, 1.0f) != EAI_ERR_PERMISSION ||
        eai_fw_adaptive_record_feedback(&adaptive, 0.9f, "ctx", "in", "out") != EAI_ERR_PERMISSION ||
        eai_fw_adaptive_run_training_cycle(&adaptive) != EAI_ERR_PERMISSION) {
        eai_fw_adaptive_shutdown(&adaptive);
        FAIL("adaptive callee failed open with NULL policy");
        return;
    }
    pol.allow_on_device_learning = false;
    eai_fw_adaptive_shutdown(&adaptive);

    /* NULL policy is rejected by init() and fails closed in exec_step(). */
    eai_fw_orchestrator_t no_pol_orch;
    if (eai_fw_orch_init(&no_pol_orch, NULL, &reg, NULL, NULL) != EAI_ERR_INVALID) {
        FAIL("orch_init accepted NULL policy");
        return;
    }
    orch.policy = NULL;
    if (eai_fw_orch_step(&orch) != EAI_ERR_PERMISSION) {
        FAIL("exec_step allowed execution with NULL policy");
        return;
    }
    orch.policy = &pol;

    /* Wildcard DENY rule blocks steps with NULL target (e.g. DELAY). */
    eai_policy_rule_t deny_all = { .subject = "*", .resource = "*", .operation = "*", .action = EAI_POLICY_DENY };
    eai_fw_policy_add_rule(&pol, &deny_all);
    eai_workflow_t delay_wf = {
        .name = "delay-wf",
        .step_count = 1,
        .steps = {{
            .type = EAI_STEP_DELAY, .name = "d0", .target = NULL,
            .next_on_success = -1, .next_on_failure = -1
        }},
    };
    if (eai_fw_orch_load_workflow(&orch, &delay_wf) != EAI_OK ||
        eai_fw_orch_run(&orch) != EAI_ERR_PERMISSION) {
        FAIL("wildcard deny bypassed on NULL step->target");
        return;
    }

    /* Invalid workflow step_count, current_step, param_count, and NULL params are rejected safely. */
    eai_workflow_t bad_wf = { .name = "bad", .step_count = EAI_FW_MAX_WORKFLOW_STEPS + 1 };
    if (eai_fw_orch_load_workflow(&orch, &bad_wf) != EAI_ERR_INVALID) {
        FAIL("load_workflow accepted step_count > MAX");
        return;
    }

    eai_fw_policy_init(&pol);
    delay_wf.steps[0].param_count = 9;
    eai_fw_orch_load_workflow(&orch, &delay_wf);
    if (eai_fw_orch_step(&orch) != EAI_ERR_INVALID) {
        FAIL("step accepted param_count > 8");
        return;
    }
    delay_wf.steps[0].param_count = 1;
    delay_wf.steps[0].type = EAI_STEP_FEEDBACK;
    delay_wf.steps[0].params[0].key = NULL;
    delay_wf.steps[0].params[0].value = "0.5";
    orch.current_step = -1;
    if (eai_fw_orch_step(&orch) != EAI_ERR_INVALID) {
        FAIL("step accepted negative current_step");
        return;
    }
    orch.current_step = 0;
    if (eai_fw_orch_step(&orch) != EAI_OK) {
        FAIL("NULL param key caused failure on EAI_STEP_FEEDBACK");
        return;
    }
    PASS();
}

static void test_orch_pause_resume_and_reset_lifecycle(void)
{
    TEST(orch_pause_resume_and_reset_lifecycle);
    eai_tool_registry_t reg;
    eai_tool_registry_init(&reg);
    eai_tool_t t_pause = { .name = "pause_tool", .description = "pause", .exec = orch_test_pause_tool };
    eai_tool_t t_count = { .name = "count_tool", .description = "count", .exec = orch_test_count_tool };
    eai_tool_t t_reset = { .name = "reset_tool", .description = "reset", .exec = orch_test_reset_tool };
    eai_tool_t t_reset_fail = { .name = "reset_fail_tool", .description = "reset fail", .exec = orch_test_reset_fail_tool };
    eai_tool_register(&reg, &t_pause);
    eai_tool_register(&reg, &t_count);
    eai_tool_register(&reg, &t_reset);
    eai_tool_register(&reg, &t_reset_fail);

    eai_fw_policy_t pol;
    eai_fw_policy_init(&pol);
    pol.allow_external_tools = true;

    eai_fw_orchestrator_t orch;
    g_orch_cb_target = &orch;
    eai_fw_orch_init(&orch, NULL, &reg, NULL, &pol);

    eai_workflow_t pause_wf = {
        .name = "pause-resume-wf",
        .step_count = 2,
        .steps = {
            { .type = EAI_STEP_TOOL_CALL, .name = "s0", .target = "pause_tool",
              .next_on_success = -1, .next_on_failure = -1 },
            { .type = EAI_STEP_TOOL_CALL, .name = "s1", .target = "count_tool",
              .next_on_success = -1, .next_on_failure = -1 },
        },
    };
    g_orch_tool_calls = 0;
    if (eai_fw_orch_load_workflow(&orch, &pause_wf) != EAI_OK ||
        eai_fw_orch_run(&orch) != EAI_OK ||
        orch.state != EAI_ORCH_PAUSED ||
        orch.current_step != 1 ||
        g_orch_tool_calls != 1) {
        g_orch_cb_target = NULL;
        FAIL("pause during run did not preserve EAI_ORCH_PAUSED state");
        return;
    }

    if (eai_fw_orch_resume(&orch) != EAI_OK ||
        orch.state != EAI_ORCH_IDLE ||
        g_orch_tool_calls != 2) {
        g_orch_cb_target = NULL;
        FAIL("resume did not complete remaining step cleanly");
        return;
    }

    /* Reset called from within a step callback must not dereference NULL active_workflow. */
    eai_workflow_t reset_wf = {
        .name = "reset-wf",
        .step_count = 2,
        .steps = {
            { .type = EAI_STEP_TOOL_CALL, .name = "s0", .target = "reset_tool",
              .next_on_success = -1, .next_on_failure = -1 },
            { .type = EAI_STEP_TOOL_CALL, .name = "s1", .target = "count_tool",
              .next_on_success = -1, .next_on_failure = -1 },
        },
    };
    g_orch_tool_calls = 0;
    if (eai_fw_orch_load_workflow(&orch, &reset_wf) != EAI_OK ||
        eai_fw_orch_run(&orch) != EAI_OK ||
        orch.active_workflow != NULL ||
        orch.state != EAI_ORCH_IDLE ||
        orch.current_step != 0 ||
        g_orch_tool_calls != 1) {
        g_orch_cb_target = NULL;
        FAIL("reset during run left invalid state or ran subsequent steps");
        return;
    }

    /* Reset coupled with a failing status must still propagate the step error. */
    reset_wf.steps[0].target = "reset_fail_tool";
    g_orch_tool_calls = 0;
    if (eai_fw_orch_load_workflow(&orch, &reset_wf) != EAI_OK ||
        eai_fw_orch_run(&orch) != EAI_ERR_IO ||
        orch.active_workflow != NULL ||
        orch.state != EAI_ORCH_IDLE ||
        g_orch_tool_calls != 1) {
        g_orch_cb_target = NULL;
        FAIL("reset + error dropped failure status");
        return;
    }

    g_orch_cb_target = NULL;
    PASS();
}

int main(void)
{
    printf("=== EAI Framework Tests ===\n\n");

    test_policy_init();
    test_policy_check();
    test_observability_counters();
    test_observability_long_metric_name();
    test_observability_long_span_name();
    test_observability_short_names_stay_distinct();
    test_fed_aggregate_skips_removed_participant();
    test_fw_mem_update_to_no_ttl_is_saved();
    test_fw_mem_update_to_ttl_is_not_saved();
    test_fw_mem_long_namespace_and_key();
    test_fw_mem_value_bounds_and_nul_terminated();
    test_fw_mem_delimiters_and_roundtrip();
    test_fw_mem_load_reports_rejected();
    test_updmgr_clears_stale_hash_on_new_check();
    test_updmgr_refuses_unverified_or_empty_apply();
    test_updmgr_rejects_oversized_and_empty_inputs();
    test_updmgr_up_to_date_clears_pending();
    test_updmgr_history_overflow_tracks_drops();
    test_updmgr_retains_rejection_and_requires_staging();
    test_updmgr_rollback_and_reentrancy();
    test_opcua_refuses_unimplemented_read_and_write();
    test_opcua_rejects_bad_ack_length();
    test_opcua_times_out_on_stalling_peer();
    test_netsec_dtls_does_not_bypass_tls13_min();
    test_netsec_enforces_pinning_revocation_and_expiry();
    test_netsec_add_cert_validation_and_duplicates();
    test_netsec_session_slots_reused_after_close();
    test_netsec_expiring_certs_accuracy();
    test_netsec_duplicate_and_aliased_sessions();
    test_netsec_rejects_out_of_range_counts();
    test_netsec_replace_cert_lifecycle();
    test_sc_duplicate_name_blocked_vendor_not_shadowed();
    test_sc_trust_downgrade_and_add_invalidate_verification();
    test_sc_validation_bounds_and_license();
    test_fw_modbus_ops_linkage();
    test_policy_wildcard_null_and_bounds();
    test_orch_policy_enforcement_and_bounds();
    test_orch_pause_resume_and_reset_lifecycle();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
