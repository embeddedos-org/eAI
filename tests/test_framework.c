// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include "eai/common.h"
#include "eai_fw/eai_framework.h"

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

    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:aaa") != EAI_OK) {
        FAIL("initial check_update failed");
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
    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:valid") != EAI_OK) {
        FAIL("check_update failed");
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
    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:wrong") != EAI_OK) {
        FAIL("check_update failed");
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

    /* Apply without staging when ab_partition_enabled must fail even if verified. */
    if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:valid") != EAI_OK ||
        eai_fw_updmgr_verify(&mgr) != EAI_OK) {
        FAIL("check/verify failed");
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
    test_updmgr_clears_stale_hash_on_new_check();
    test_updmgr_refuses_unverified_or_empty_apply();
    test_updmgr_rejects_oversized_and_empty_inputs();
    test_updmgr_up_to_date_clears_pending();
    test_updmgr_history_overflow_tracks_drops();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
