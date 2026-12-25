// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_MIN_UPDATE_H
#define EAI_MIN_UPDATE_H

#include "eai/types.h"
#include "eai/manifest.h"

#define EAI_UPDATE_PATH_MAX  256
#define EAI_UPDATE_HASH_MAX  72

typedef enum {
    EAI_UPDATE_IDLE,
    EAI_UPDATE_DOWNLOADING,
    EAI_UPDATE_VERIFYING,
    EAI_UPDATE_APPLYING,
    EAI_UPDATE_DONE,
    EAI_UPDATE_FAILED,
    EAI_UPDATE_ROLLING_BACK,
} eai_update_state_t;

typedef enum {
    EAI_UPDATE_MODEL,
    EAI_UPDATE_ADAPTER,
    EAI_UPDATE_FIRMWARE,
    EAI_UPDATE_CONFIG,
} eai_update_type_t;

typedef struct {
    eai_update_state_t state;
    eai_update_type_t  type;
    char               current_path[EAI_UPDATE_PATH_MAX];
    char               pending_path[EAI_UPDATE_PATH_MAX];
    char               rollback_path[EAI_UPDATE_PATH_MAX];
    char               expected_hash[EAI_UPDATE_HASH_MAX];
    char               computed_hash[EAI_UPDATE_HASH_MAX];
    uint32_t           file_size_bytes;
    uint32_t           bytes_received;
    uint64_t           started_ts;
    uint64_t           completed_ts;
    bool               signature_valid;
    int                retry_count;
    int                max_retries;
} eai_min_update_t;

eai_status_t eai_min_update_init(eai_min_update_t *upd);
eai_status_t eai_min_update_prepare(eai_min_update_t *upd, eai_update_type_t type,
                                     const char *new_path, const char *expected_hash);
/* Verify the staged update file's SHA-256 digest against upd->expected_hash.
 *
 * Computes a lowercase hex SHA-256 digest of upd->pending_path, stores it in
 * upd->computed_hash (when the file is readable), and compares it to
 * upd->expected_hash with strcmp(). This checks file integrity against a
 * caller-supplied digest only; it does NOT verify a cryptographic signature
 * or prove publisher authenticity. The legacy field name signature_valid
 * reflects digest equality, not asymmetric signature verification.
 *
 * Parameters:
 *   upd  update context populated by eai_min_update_init() and
 *        eai_min_update_prepare(); may be NULL.
 *
 * Returns and state changes (issue #150):
 *   Every non-NULL call resets signature_valid = false before any check, so a
 *   prior successful verification cannot leave signature_valid == true after a
 *   subsequent failure.
 *   EAI_OK             - computed SHA-256 matches expected_hash (exact
 *                        lowercase hex); sets signature_valid = true and
 *                        state = EAI_UPDATE_APPLYING.
 *   EAI_ERR_INVALID    - upd is NULL (no state changes).
 *   EAI_ERR_SIGNATURE  - upd->expected_hash is empty; sets
 *                        signature_valid = false and state = EAI_UPDATE_FAILED.
 *                        Does not clear computed_hash if set by a prior call.
 *   EAI_ERR_NOT_FOUND  - upd->pending_path could not be opened for reading;
 *                        sets signature_valid = false and
 *                        state = EAI_UPDATE_FAILED. Does not clear
 *                        computed_hash if set by a prior call.
 *   EAI_ERR_PERMISSION - expected_hash is non-empty but does not match the
 *                        computed SHA-256 digest (security refusal
 *                        convention, matching security_lite.h and
 *                        update_manager.c); sets signature_valid = false and
 *                        state = EAI_UPDATE_FAILED.
 *
 * Example:
 *     eai_min_update_t upd;
 *     eai_min_update_init(&upd);
 *     eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, "update.bin",
 *         "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
 *     if (eai_min_update_verify(&upd) == EAI_OK) {
 *         // upd.state == EAI_UPDATE_APPLYING && upd.signature_valid
 *     }
 */
eai_status_t eai_min_update_verify(eai_min_update_t *upd);
eai_status_t eai_min_update_apply(eai_min_update_t *upd, const char *target_path);
eai_status_t eai_min_update_rollback(eai_min_update_t *upd);
eai_status_t eai_min_update_set_current(eai_min_update_t *upd, const char *path);
eai_update_state_t eai_min_update_state(const eai_min_update_t *upd);
float        eai_min_update_progress(const eai_min_update_t *upd);

#endif /* EAI_MIN_UPDATE_H */
