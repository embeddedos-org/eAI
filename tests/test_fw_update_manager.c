// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_update_manager.c
 * @brief Tests for the OTA update manager (framework/src/update_manager.c).
 *
 * tests/test_framework.c already covers input validation, stale-hash
 * clearing, authenticator rejection and re-entrancy. This file covers the
 * rest: default and custom config, the A/B partition swap across apply and
 * rollback, the history record, single-partition mode, verification without
 * signatures, the arguments the authenticator receives, confirm_boot and the
 * maintenance window.
 *
 * The maintenance window reads the local wall-clock hour. Each window is
 * built around the hour read just before the call, and the check is retried
 * if the hour changed during it, so the result does not depend on when the
 * test runs.
 */

#include "eai_fw/update_manager.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static int tests_run = 0;
static int tests_passed = 0;

#define CHECK(cond, msg)                                                  \
    do {                                                                  \
        tests_run++;                                                      \
        if (!(cond)) {                                                    \
            printf("  [FAIL] %s (line %d)\n", (msg), __LINE__);           \
            return 1;                                                     \
        }                                                                 \
        tests_passed++;                                                   \
    } while (0)

/* eai_fw_update_manager_t is ~12 KB: keep it off the stack. */
static eai_fw_update_manager_t g_mgr;

typedef struct {
    int  calls;
    bool accept;
    bool hash_was_null;
    char version[EAI_UPDMGR_VERSION_MAX];
    char hash[EAI_UPDMGR_HASH_MAX];
    char path[EAI_UPDMGR_PATH_MAX];
} auth_rec_t;

static bool record_auth(const char *version, const char *hash, const char *staged_path,
                        void *user_data)
{
    auth_rec_t *r = (auth_rec_t *)user_data;
    r->calls++;
    snprintf(r->version, sizeof(r->version), "%s", version);
    r->hash_was_null = (hash == NULL);
    snprintf(r->hash, sizeof(r->hash), "%s", hash ? hash : "");
    snprintf(r->path, sizeof(r->path), "%s", staged_path);
    return r->accept;
}

static eai_updmgr_config_t make_cfg(bool ab, bool sig)
{
    eai_updmgr_config_t c;
    memset(&c, 0, sizeof(c));
    c.ab_partition_enabled = ab;
    c.auto_rollback = false;
    c.max_consecutive_failures = 5;
    c.maintenance_window_start_hour = 1;
    c.maintenance_window_end_hour = 4;
    c.require_signature = sig;
    c.require_compatibility_check = false;
    return c;
}

/* check + stage + verify + apply for one version. */
static eai_status_t install(const char *version, const char *hash, const char *path)
{
    eai_status_t s = eai_fw_updmgr_check_update(&g_mgr, version, hash);
    if (s != EAI_OK) return s;
    s = eai_fw_updmgr_stage(&g_mgr, path);
    if (s != EAI_OK) return s;
    s = eai_fw_updmgr_verify(&g_mgr);
    if (s != EAI_OK) return s;
    return eai_fw_updmgr_apply(&g_mgr);
}

static int test_init(void)
{
    printf("-- init --\n");

    CHECK(eai_fw_updmgr_init(NULL, NULL) == EAI_ERR_INVALID, "NULL manager rejected");

    memset(&g_mgr, 0x7F, sizeof(g_mgr));
    CHECK(eai_fw_updmgr_init(&g_mgr, NULL) == EAI_OK, "default init");
    CHECK(g_mgr.state == EAI_UPDMGR_IDLE, "state IDLE");
    CHECK(g_mgr.active_partition == EAI_PARTITION_A, "A active");
    CHECK(g_mgr.staging_partition == EAI_PARTITION_B, "B staging");
    CHECK(g_mgr.config.ab_partition_enabled, "A/B on by default");
    CHECK(g_mgr.config.require_signature, "signatures required by default");
    CHECK(g_mgr.config.auto_rollback, "auto rollback on by default");
    CHECK(g_mgr.config.max_consecutive_failures == 3, "default failure limit");
    CHECK(g_mgr.config.maintenance_window_start_hour == 2 &&
              g_mgr.config.maintenance_window_end_hour == 5,
          "default maintenance window 02-05");
    CHECK(g_mgr.current_version[0] == '\0' && g_mgr.pending_version[0] == '\0',
          "no versions after init");
    CHECK(g_mgr.history_count == 0 && g_mgr.dropped_history == 0, "empty history");
    CHECK(!g_mgr.verified && !g_mgr.auth_rejected, "nothing verified or rejected");
    CHECK(g_mgr.authenticator == NULL, "no authenticator");

    eai_updmgr_config_t cfg = make_cfg(false, false);
    CHECK(eai_fw_updmgr_init(&g_mgr, &cfg) == EAI_OK, "custom init");
    CHECK(!g_mgr.config.ab_partition_enabled && !g_mgr.config.require_signature,
          "custom flags copied");
    CHECK(g_mgr.config.max_consecutive_failures == 5 &&
              g_mgr.config.maintenance_window_start_hour == 1 &&
              g_mgr.config.maintenance_window_end_hour == 4,
          "custom numbers copied");

    CHECK(eai_fw_updmgr_set_authenticator(NULL, record_auth, NULL) == EAI_ERR_INVALID,
          "set_authenticator NULL manager");
    CHECK(eai_fw_updmgr_set_partitions(NULL, "a", "b") == EAI_ERR_INVALID,
          "set_partitions NULL manager");
    CHECK(eai_fw_updmgr_set_partitions(&g_mgr, NULL, "b") == EAI_ERR_INVALID,
          "set_partitions NULL path_a");
    CHECK(eai_fw_updmgr_set_partitions(&g_mgr, "a", NULL) == EAI_ERR_INVALID,
          "set_partitions NULL path_b");
    CHECK(eai_fw_updmgr_set_partitions(&g_mgr, "a", "") == EAI_ERR_INVALID,
          "set_partitions empty path_b");
    CHECK(eai_fw_updmgr_rollback(NULL) == EAI_ERR_INVALID, "rollback NULL");
    CHECK(eai_fw_updmgr_confirm_boot(NULL) == EAI_ERR_INVALID, "confirm_boot NULL");
    CHECK(eai_fw_updmgr_verify(NULL) == EAI_ERR_INVALID, "verify NULL");
    CHECK(eai_fw_updmgr_apply(NULL) == EAI_ERR_INVALID, "apply NULL");
    CHECK(!eai_fw_updmgr_in_maintenance_window(NULL), "NULL never in window");
    eai_fw_updmgr_report(NULL);

    printf("  [PASS] init\n");
    return 0;
}

static int test_ab_apply_and_rollback(void)
{
    printf("-- A/B apply and rollback --\n");
    auth_rec_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.accept = true;

    eai_updmgr_config_t cfg = make_cfg(true, true);
    eai_fw_updmgr_init(&g_mgr, &cfg);
    CHECK(eai_fw_updmgr_set_partitions(&g_mgr, "/slot/a", "/slot/b") == EAI_OK,
          "partitions set");
    CHECK(strcmp(g_mgr.partition_a_path, "/slot/a") == 0 &&
              strcmp(g_mgr.partition_b_path, "/slot/b") == 0,
          "partition paths stored");
    eai_fw_updmgr_set_authenticator(&g_mgr, record_auth, &rec);

    CHECK(install("1.1.0", "sha256:aa", "/stage/1.1.0.bin") == EAI_OK, "1.1.0 installed");
    CHECK(rec.calls == 1, "authenticator called once");
    CHECK(strcmp(rec.version, "1.1.0") == 0, "authenticator sees version");
    CHECK(strcmp(rec.hash, "sha256:aa") == 0 && !rec.hash_was_null,
          "authenticator sees hash");
    CHECK(strcmp(rec.path, "/stage/1.1.0.bin") == 0, "authenticator sees staged path");

    CHECK(g_mgr.state == EAI_UPDMGR_DONE, "state DONE after apply");
    CHECK(strcmp(g_mgr.current_version, "1.1.0") == 0, "current version updated");
    CHECK(g_mgr.active_partition == EAI_PARTITION_B, "B active after first apply");
    CHECK(g_mgr.staging_partition == EAI_PARTITION_A, "A staging after first apply");
    CHECK(g_mgr.pending_version[0] == '\0' && g_mgr.pending_hash[0] == '\0' &&
              g_mgr.staged_path[0] == '\0' && !g_mgr.verified,
          "pending state cleared by apply");
    CHECK(g_mgr.history_count == 1, "one history entry");
    CHECK(strcmp(g_mgr.history[0].version, "1.1.0") == 0 &&
              strcmp(g_mgr.history[0].hash, "sha256:aa") == 0,
          "history records version and hash");
    CHECK(g_mgr.history[0].success, "history marks success");
    CHECK(g_mgr.history[0].partition == EAI_PARTITION_B, "history records new partition");

    /* Applying the same verified candidate twice is not possible. */
    CHECK(eai_fw_updmgr_apply(&g_mgr) == EAI_ERR_INVALID, "nothing pending after apply");

    CHECK(install("1.2.0", "sha256:bb", "/stage/1.2.0.bin") == EAI_OK, "1.2.0 installed");
    CHECK(g_mgr.active_partition == EAI_PARTITION_A, "A active after second apply");
    CHECK(g_mgr.history_count == 2 && g_mgr.history[1].partition == EAI_PARTITION_A,
          "second history entry on A");

    /* Rollback swaps back and abandons a staged candidate. */
    CHECK(eai_fw_updmgr_check_update(&g_mgr, "1.3.0", "sha256:cc") == EAI_OK,
          "1.3.0 offered");
    CHECK(eai_fw_updmgr_stage(&g_mgr, "/stage/1.3.0.bin") == EAI_OK, "1.3.0 staged");
    CHECK(eai_fw_updmgr_verify(&g_mgr) == EAI_OK, "1.3.0 verified");
    CHECK(eai_fw_updmgr_rollback(&g_mgr) == EAI_OK, "rollback");
    CHECK(g_mgr.active_partition == EAI_PARTITION_B, "B active after rollback");
    CHECK(g_mgr.staging_partition == EAI_PARTITION_A, "A staging after rollback");
    CHECK(g_mgr.state == EAI_UPDMGR_DONE, "state DONE after rollback");
    CHECK(g_mgr.pending_version[0] == '\0' && !g_mgr.verified,
          "rollback abandons the verified candidate");
    CHECK(eai_fw_updmgr_apply(&g_mgr) == EAI_ERR_INVALID, "abandoned candidate not applied");
    CHECK(g_mgr.history_count == 2, "rollback adds no history entry");

    /* A second rollback swaps again. */
    CHECK(eai_fw_updmgr_rollback(&g_mgr) == EAI_OK, "second rollback");
    CHECK(g_mgr.active_partition == EAI_PARTITION_A, "A active after second rollback");

    eai_fw_updmgr_report(&g_mgr);

    printf("  [PASS] A/B apply and rollback\n");
    return 0;
}

static int test_single_partition_mode(void)
{
    printf("-- single-partition mode --\n");

    eai_updmgr_config_t cfg = make_cfg(false, false);
    eai_fw_updmgr_init(&g_mgr, &cfg);

    CHECK(install("2.0.0", NULL, "/stage/2.0.0.bin") == EAI_OK,
          "unsigned install without A/B");
    CHECK(strcmp(g_mgr.current_version, "2.0.0") == 0, "version updated");
    CHECK(g_mgr.active_partition == EAI_PARTITION_A, "active partition unchanged");
    CHECK(g_mgr.staging_partition == EAI_PARTITION_B, "staging partition unchanged");
    CHECK(g_mgr.history_count == 1 && g_mgr.history[0].partition == EAI_PARTITION_A,
          "history records the single partition");
    CHECK(g_mgr.history[0].hash[0] == '\0', "no hash recorded for unsigned update");

    CHECK(eai_fw_updmgr_rollback(&g_mgr) == EAI_ERR_UNSUPPORTED,
          "rollback refused without A/B");
    CHECK(g_mgr.active_partition == EAI_PARTITION_A, "refused rollback changes nothing");
    CHECK(strcmp(g_mgr.current_version, "2.0.0") == 0, "version kept after refused rollback");

    printf("  [PASS] single-partition mode\n");
    return 0;
}

static int test_verify_without_signatures(void)
{
    printf("-- verify without signatures --\n");
    auth_rec_t rec;

    /* No authenticator, signatures not required: verification passes. */
    eai_updmgr_config_t cfg = make_cfg(true, false);
    eai_fw_updmgr_init(&g_mgr, &cfg);
    CHECK(eai_fw_updmgr_verify(&g_mgr) == EAI_ERR_INVALID, "verify with nothing pending");
    eai_fw_updmgr_check_update(&g_mgr, "3.0.0", NULL);
    eai_fw_updmgr_stage(&g_mgr, "/stage/3.0.0.bin");
    CHECK(eai_fw_updmgr_verify(&g_mgr) == EAI_OK, "verify passes without authenticator");
    CHECK(g_mgr.verified, "verified set");

    /* An authenticator still runs when signatures are optional, and receives
     * NULL for a missing hash, as the header documents. */
    memset(&rec, 0, sizeof(rec));
    rec.accept = true;
    eai_fw_updmgr_set_authenticator(&g_mgr, record_auth, &rec);
    CHECK(!g_mgr.verified, "new authenticator clears prior acceptance");
    CHECK(eai_fw_updmgr_verify(&g_mgr) == EAI_OK, "optional authenticator accepts");
    CHECK(rec.calls == 1 && rec.hash_was_null, "authenticator receives NULL hash");
    CHECK(strcmp(rec.path, "/stage/3.0.0.bin") == 0, "authenticator receives staged path");

    rec.accept = false;
    CHECK(eai_fw_updmgr_verify(&g_mgr) == EAI_ERR_PERMISSION,
          "optional authenticator can still reject");
    CHECK(eai_fw_updmgr_apply(&g_mgr) == EAI_ERR_PERMISSION,
          "rejected update not applied even without signatures");
    CHECK(g_mgr.current_version[0] == '\0', "version unchanged");

    /* Signatures required but no authenticator: refused, state FAILED. */
    cfg = make_cfg(true, true);
    eai_fw_updmgr_init(&g_mgr, &cfg);
    eai_fw_updmgr_check_update(&g_mgr, "3.1.0", "sha256:dd");
    eai_fw_updmgr_stage(&g_mgr, "/stage/3.1.0.bin");
    CHECK(eai_fw_updmgr_verify(&g_mgr) == EAI_ERR_PERMISSION,
          "required signature without authenticator refused");
    CHECK(g_mgr.state == EAI_UPDMGR_FAILED && !g_mgr.verified, "state FAILED");
    CHECK(eai_fw_updmgr_apply(&g_mgr) == EAI_ERR_PERMISSION, "FAILED update not applied");

    /* A new candidate recovers from FAILED once an authenticator is set. */
    memset(&rec, 0, sizeof(rec));
    rec.accept = true;
    eai_fw_updmgr_set_authenticator(&g_mgr, record_auth, &rec);
    CHECK(install("3.2.0", "sha256:ee", "/stage/3.2.0.bin") == EAI_OK,
          "new candidate installs after failure");
    CHECK(strcmp(g_mgr.current_version, "3.2.0") == 0, "recovered version");

    printf("  [PASS] verify without signatures\n");
    return 0;
}

static int test_confirm_boot(void)
{
    printf("-- confirm boot --\n");

    eai_fw_updmgr_init(&g_mgr, NULL);
    g_mgr.consecutive_failures = 2;
    CHECK(eai_fw_updmgr_confirm_boot(&g_mgr) == EAI_OK, "confirm boot");
    CHECK(g_mgr.consecutive_failures == 0, "failure count cleared");
    CHECK(g_mgr.active_partition == EAI_PARTITION_A, "partition unchanged");

    printf("  [PASS] confirm boot\n");
    return 0;
}

static int local_hour(void)
{
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    return tm ? tm->tm_hour : -1;
}

/* Sets the window and checks it, retrying if the hour rolled over mid-check. */
static int window_result(uint32_t start, uint32_t end, int hour, bool *out)
{
    g_mgr.config.maintenance_window_start_hour = start;
    g_mgr.config.maintenance_window_end_hour = end;
    *out = eai_fw_updmgr_in_maintenance_window(&g_mgr);
    return local_hour() == hour ? 0 : -1;
}

static int test_maintenance_window(void)
{
    printf("-- maintenance window --\n");
    bool in_win = false;

    eai_fw_updmgr_init(&g_mgr, NULL);

    for (int attempt = 0; attempt < 3; attempt++) {
        int h = local_hour();
        CHECK(h >= 0 && h <= 23, "local hour available");
        uint32_t uh = (uint32_t)h;
        int changed = 0;

        /* Same-day window [h, h+1) contains h. */
        changed |= window_result(uh, uh + 1, h, &in_win);
        if (changed) continue;
        CHECK(in_win, "same-day window containing the hour");

        /* Same-day window [h+1, h+2) does not (end is exclusive at h+1). */
        changed |= window_result(uh + 1, uh + 2, h, &in_win);
        if (changed) continue;
        CHECK(!in_win, "same-day window after the hour");

        /* [h-1, h) excludes h: end hour is exclusive. */
        if (h > 0) {
            changed |= window_result(uh - 1, uh, h, &in_win);
            if (changed) continue;
            CHECK(!in_win, "window ending at the hour excludes it");
        }

        /* Empty window (start == end). */
        changed |= window_result(uh, uh, h, &in_win);
        if (changed) continue;
        CHECK(!in_win, "empty window");

        /* Window wrapping midnight that contains h. */
        if (h > 0) {
            changed |= window_result(uh, uh - 1, h, &in_win);
        } else {
            changed |= window_result(23, 1, h, &in_win);
        }
        if (changed) continue;
        CHECK(in_win, "midnight-wrapping window containing the hour");

        /* Window wrapping midnight that excludes only h: [h+1, h). */
        changed |= window_result(uh + 1, uh, h, &in_win);
        if (changed) continue;
        CHECK(!in_win, "midnight-wrapping window excluding the hour");

        printf("  [PASS] maintenance window\n");
        return 0;
    }
    CHECK(0, "local hour kept changing during the window checks");
    return 1;
}

int main(void)
{
    printf("=== eAI Framework Update Manager Tests ===\n\n");

    if (test_init()) return 1;
    if (test_ab_apply_and_rollback()) return 1;
    if (test_single_partition_mode()) return 1;
    if (test_verify_without_signatures()) return 1;
    if (test_confirm_boot()) return 1;
    if (test_maintenance_window()) return 1;

    printf("\n=== %d/%d checks passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
