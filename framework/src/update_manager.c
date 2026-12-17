// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_fw/update_manager.h"
#include "eai/log.h"

#include <string.h>
#include <stdio.h>
#include <time.h>

#define MOD "updmgr"

static uint64_t updmgr_now(void) {
    return (uint64_t)time(NULL);
}

eai_status_t eai_fw_updmgr_init(eai_fw_update_manager_t *mgr, const eai_updmgr_config_t *cfg) {
    if (!mgr) return EAI_ERR_INVALID;
    memset(mgr, 0, sizeof(*mgr));
    mgr->state = EAI_UPDMGR_IDLE;
    mgr->active_partition = EAI_PARTITION_A;
    mgr->staging_partition = EAI_PARTITION_B;

    if (cfg) {
        mgr->config = *cfg;
    } else {
        mgr->config.ab_partition_enabled = true;
        mgr->config.auto_rollback = true;
        mgr->config.max_consecutive_failures = 3;
        mgr->config.maintenance_window_start_hour = 2;
        mgr->config.maintenance_window_end_hour = 5;
        mgr->config.require_signature = true;
        mgr->config.require_compatibility_check = true;
    }

    EAI_LOG_INFO(MOD, "update manager initialized (A/B=%s, auto_rollback=%s)",
                 mgr->config.ab_partition_enabled ? "on" : "off",
                 mgr->config.auto_rollback ? "on" : "off");
    return EAI_OK;
}

eai_status_t eai_fw_updmgr_set_authenticator(eai_fw_update_manager_t *mgr,
                                              eai_updmgr_verify_fn fn, void *user_data) {
    if (!mgr) return EAI_ERR_INVALID;
    mgr->authenticator = fn;
    mgr->authenticator_ctx = user_data;
    /* A prior acceptance belongs to the previous authenticator; force re-verification. */
    mgr->verified = false;
    mgr->verify_generation++;
    return EAI_OK;
}

eai_status_t eai_fw_updmgr_set_partitions(eai_fw_update_manager_t *mgr,
                                            const char *path_a, const char *path_b) {
    if (!mgr || !path_a || !path_b) return EAI_ERR_INVALID;
    if (path_a[0] == '\0' || path_b[0] == '\0') return EAI_ERR_INVALID;
    if (strlen(path_a) >= EAI_UPDMGR_PATH_MAX || strlen(path_b) >= EAI_UPDMGR_PATH_MAX) {
        return EAI_ERR_INVALID;
    }

    strncpy(mgr->partition_a_path, path_a, EAI_UPDMGR_PATH_MAX - 1);
    mgr->partition_a_path[EAI_UPDMGR_PATH_MAX - 1] = '\0';
    strncpy(mgr->partition_b_path, path_b, EAI_UPDMGR_PATH_MAX - 1);
    mgr->partition_b_path[EAI_UPDMGR_PATH_MAX - 1] = '\0';
    EAI_LOG_INFO(MOD, "partitions set: A=%s B=%s", path_a, path_b);
    return EAI_OK;
}

eai_status_t eai_fw_updmgr_check_update(eai_fw_update_manager_t *mgr,
                                          const char *version, const char *hash) {
    if (!mgr || !version || version[0] == '\0') return EAI_ERR_INVALID;
    size_t vlen = strlen(version);
    if (vlen >= sizeof(mgr->pending_version)) return EAI_ERR_INVALID;
    size_t hlen = 0;
    if (hash) {
        if (hash[0] == '\0') return EAI_ERR_INVALID;
        hlen = strlen(hash);
        if (hlen >= EAI_UPDMGR_HASH_MAX) return EAI_ERR_INVALID;
    }

    /* Copy inputs before mutating mgr in case version/hash alias mgr buffers. */
    char next_ver[sizeof(mgr->pending_version)];
    char next_hash[EAI_UPDMGR_HASH_MAX];
    memcpy(next_ver, version, vlen + 1);
    if (hash) {
        memcpy(next_hash, hash, hlen + 1);
    } else {
        next_hash[0] = '\0';
    }

    mgr->state = EAI_UPDMGR_CHECKING;
    mgr->last_check_ts = updmgr_now();
    mgr->verified = false;
    mgr->auth_rejected = false;
    mgr->verify_generation++;
    mgr->staged_path[0] = '\0';
    mgr->pending_hash[0] = '\0';

    if (strcmp(next_ver, mgr->current_version) == 0) {
        EAI_LOG_INFO(MOD, "already up to date: %s", next_ver);
        mgr->pending_version[0] = '\0';
        mgr->state = EAI_UPDMGR_IDLE;
        return EAI_OK;
    }

    memcpy(mgr->pending_version, next_ver, vlen + 1);
    if (hash) {
        memcpy(mgr->pending_hash, next_hash, hlen + 1);
    }

    mgr->state = EAI_UPDMGR_DOWNLOADING;
    EAI_LOG_INFO(MOD, "update available: %s -> %s", mgr->current_version, next_ver);
    return EAI_OK;
}

eai_status_t eai_fw_updmgr_stage(eai_fw_update_manager_t *mgr, const char *update_path) {
    if (!mgr || !update_path || update_path[0] == '\0') return EAI_ERR_INVALID;
    if (mgr->pending_version[0] == '\0') return EAI_ERR_INVALID;
    size_t plen = strlen(update_path);
    if (plen >= EAI_UPDMGR_PATH_MAX) return EAI_ERR_INVALID;

    memcpy(mgr->staged_path, update_path, plen + 1);
    mgr->verified = false;
    mgr->verify_generation++;
    mgr->state = EAI_UPDMGR_STAGING;
    EAI_LOG_INFO(MOD, "staging update %s to partition %c",
                 mgr->staged_path,
                 mgr->staging_partition == EAI_PARTITION_A ? 'A' : 'B');
    return EAI_OK;
}

eai_status_t eai_fw_updmgr_verify(eai_fw_update_manager_t *mgr) {
    if (!mgr || mgr->pending_version[0] == '\0') return EAI_ERR_INVALID;
    if (mgr->staged_path[0] == '\0') {
        EAI_LOG_ERROR(MOD, "cannot verify: no artifact staged");
        mgr->verified = false;
        return EAI_ERR_INVALID;
    }

    mgr->verified = false;
    mgr->state = EAI_UPDMGR_VERIFYING;

    if (mgr->config.require_signature) {
        if (mgr->pending_hash[0] == '\0') {
            EAI_LOG_ERROR(MOD, "signature required but no hash provided");
            mgr->state = EAI_UPDMGR_FAILED;
            return EAI_ERR_PERMISSION;
        }
        if (!mgr->authenticator) {
            EAI_LOG_ERROR(MOD, "signature required but no authenticator configured");
            mgr->state = EAI_UPDMGR_FAILED;
            return EAI_ERR_PERMISSION;
        }
    }

    const uint32_t generation = mgr->verify_generation;

    if (mgr->authenticator &&
        !mgr->authenticator(mgr->pending_version,
                            mgr->pending_hash[0] ? mgr->pending_hash : NULL,
                            mgr->staged_path[0] ? mgr->staged_path : NULL,
                            mgr->authenticator_ctx)) {
        EAI_LOG_ERROR(MOD, "authenticator rejected update %s", mgr->pending_version);
        mgr->state = EAI_UPDMGR_FAILED;
        /* Retain the rejection: re-staging or rolling back must not clear it. */
        mgr->auth_rejected = true;
        return EAI_ERR_PERMISSION;
    }

    /* The callback may have re-entered the manager and swapped the candidate or the
       authenticator underneath us. Acceptance applies only to what was evaluated. */
    if (mgr->verify_generation != generation) {
        EAI_LOG_ERROR(MOD, "update state changed during verification; refusing acceptance");
        mgr->state = EAI_UPDMGR_FAILED;
        return EAI_ERR_INVALID;
    }

    mgr->verified = true;
    mgr->auth_rejected = false;
    if (mgr->authenticator || mgr->config.require_signature) {
        EAI_LOG_INFO(MOD, "verification passed for version %s", mgr->pending_version);
    } else {
        EAI_LOG_INFO(MOD, "verification skipped for version %s (require_signature=false)",
                     mgr->pending_version);
    }
    return EAI_OK;
}

eai_status_t eai_fw_updmgr_apply(eai_fw_update_manager_t *mgr) {
    if (!mgr || mgr->pending_version[0] == '\0') return EAI_ERR_INVALID;
    if (mgr->state == EAI_UPDMGR_FAILED) return EAI_ERR_PERMISSION;
    if (mgr->auth_rejected) {
        EAI_LOG_ERROR(MOD, "cannot apply: authenticator rejected this update");
        mgr->state = EAI_UPDMGR_FAILED;
        return EAI_ERR_PERMISSION;
    }

    if (mgr->config.require_signature && mgr->pending_hash[0] == '\0') {
        EAI_LOG_ERROR(MOD, "cannot apply unverified update: signature required");
        mgr->state = EAI_UPDMGR_FAILED;
        return EAI_ERR_PERMISSION;
    }
    if (mgr->config.require_signature && !mgr->verified) {
        EAI_LOG_ERROR(MOD, "cannot apply: update not verified");
        mgr->state = EAI_UPDMGR_FAILED;
        return EAI_ERR_PERMISSION;
    }
    if (mgr->staged_path[0] == '\0') {
        EAI_LOG_ERROR(MOD, "cannot apply: nothing staged");
        mgr->state = EAI_UPDMGR_FAILED;
        return EAI_ERR_PERMISSION;
    }

    mgr->state = EAI_UPDMGR_APPLYING;

    if (mgr->config.ab_partition_enabled) {
        eai_partition_t tmp = mgr->active_partition;
        mgr->active_partition = mgr->staging_partition;
        mgr->staging_partition = tmp;
        EAI_LOG_INFO(MOD, "switched active partition to %c",
                     mgr->active_partition == EAI_PARTITION_A ? 'A' : 'B');
    }

    if (mgr->history_count < EAI_UPDMGR_HISTORY_MAX) {
        eai_update_history_t *h = &mgr->history[mgr->history_count];
        memset(h, 0, sizeof(*h));
        strncpy(h->version, mgr->pending_version, sizeof(h->version) - 1);
        h->version[sizeof(h->version) - 1] = '\0';
        strncpy(h->hash, mgr->pending_hash, EAI_UPDMGR_HASH_MAX - 1);
        h->hash[EAI_UPDMGR_HASH_MAX - 1] = '\0';
        h->applied_ts = updmgr_now();
        h->success = true;
        h->partition = mgr->active_partition;
        mgr->history_count++;
    } else {
        mgr->dropped_history++;
    }

    memcpy(mgr->previous_version, mgr->current_version, sizeof(mgr->previous_version));
    strncpy(mgr->current_version, mgr->pending_version, sizeof(mgr->current_version) - 1);
    mgr->current_version[sizeof(mgr->current_version) - 1] = '\0';
    mgr->pending_version[0] = '\0';
    mgr->pending_hash[0] = '\0';
    mgr->staged_path[0] = '\0';
    mgr->verified = false;
    mgr->consecutive_failures = 0;
    mgr->state = EAI_UPDMGR_DONE;

    EAI_LOG_INFO(MOD, "update applied: now running version %s", mgr->current_version);
    return EAI_OK;
}

eai_status_t eai_fw_updmgr_rollback(eai_fw_update_manager_t *mgr) {
    if (!mgr) return EAI_ERR_INVALID;

    if (!mgr->config.ab_partition_enabled) {
        EAI_LOG_ERROR(MOD, "rollback requires A/B partitions");
        return EAI_ERR_UNSUPPORTED;
    }

    mgr->state = EAI_UPDMGR_ROLLING_BACK;

    eai_partition_t tmp = mgr->active_partition;
    mgr->active_partition = mgr->staging_partition;
    mgr->staging_partition = tmp;

    /* Abandon the pending candidate: apply() must not resume what rollback discarded. */
    mgr->pending_version[0] = '\0';
    mgr->pending_hash[0] = '\0';
    mgr->staged_path[0] = '\0';
    mgr->verified = false;
    mgr->verify_generation++;

    memcpy(mgr->current_version, mgr->previous_version, sizeof(mgr->current_version));
    mgr->previous_version[0] = '\0';

    EAI_LOG_WARN(MOD, "rolled back to partition %c (version %s)",
                 mgr->active_partition == EAI_PARTITION_A ? 'A' : 'B',
                 mgr->current_version);
    mgr->state = EAI_UPDMGR_DONE;
    return EAI_OK;
}

eai_status_t eai_fw_updmgr_confirm_boot(eai_fw_update_manager_t *mgr) {
    if (!mgr) return EAI_ERR_INVALID;

    mgr->consecutive_failures = 0;
    EAI_LOG_INFO(MOD, "boot confirmed on partition %c",
                 mgr->active_partition == EAI_PARTITION_A ? 'A' : 'B');
    return EAI_OK;
}

bool eai_fw_updmgr_in_maintenance_window(const eai_fw_update_manager_t *mgr) {
    if (!mgr) return false;

    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    if (!tm) return false;

    uint32_t hour = (uint32_t)tm->tm_hour;
    if (mgr->config.maintenance_window_start_hour <= mgr->config.maintenance_window_end_hour) {
        return hour >= mgr->config.maintenance_window_start_hour &&
               hour < mgr->config.maintenance_window_end_hour;
    }
    return hour >= mgr->config.maintenance_window_start_hour ||
           hour < mgr->config.maintenance_window_end_hour;
}

void eai_fw_updmgr_report(const eai_fw_update_manager_t *mgr) {
    if (!mgr) return;

    printf("\n=== Update Manager Report ===\n");
    printf("Current version:  %s\n", mgr->current_version);
    printf("Active partition: %c\n", mgr->active_partition == EAI_PARTITION_A ? 'A' : 'B');
    printf("Failures:         %u / %u\n", mgr->consecutive_failures,
           mgr->config.max_consecutive_failures);
    printf("A/B partitions:   %s\n", mgr->config.ab_partition_enabled ? "enabled" : "disabled");

    printf("\nUpdate History (%d entries):\n", mgr->history_count);
    for (int i = 0; i < mgr->history_count; i++) {
        const eai_update_history_t *h = &mgr->history[i];
        printf("  [%d] v%s partition=%c success=%s\n",
               i, h->version,
               h->partition == EAI_PARTITION_A ? 'A' : 'B',
               h->success ? "yes" : "no");
    }
    if (mgr->dropped_history > 0) {
        printf("  (%u newer entries dropped)\n", mgr->dropped_history);
    }
}
