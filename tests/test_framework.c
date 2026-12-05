// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include <time.h>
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
    test_netsec_dtls_does_not_bypass_tls13_min();
    test_netsec_enforces_pinning_revocation_and_expiry();
    test_netsec_add_cert_validation_and_duplicates();
    test_netsec_session_slots_reused_after_close();
    test_netsec_expiring_certs_accuracy();
    test_netsec_duplicate_and_aliased_sessions();

    printf("\n=== Results: %d/%d passed, %d failed ===\n",
           tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
