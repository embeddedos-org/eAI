// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_FW_SUPPLY_CHAIN_H
#define EAI_FW_SUPPLY_CHAIN_H

#include "eai/types.h"

#define EAI_SBOM_MAX_COMPONENTS 64
#define EAI_SBOM_NAME_MAX      64
#define EAI_SBOM_VERSION_MAX   32
#define EAI_SBOM_HASH_MAX      72
#define EAI_SBOM_LICENSE_MAX   32
#define EAI_SBOM_VENDOR_MAX    64

typedef enum {
    EAI_VENDOR_VERIFIED,
    EAI_VENDOR_TRUSTED,
    EAI_VENDOR_UNKNOWN,
    EAI_VENDOR_UNTRUSTED,
    EAI_VENDOR_BLOCKED,
} eai_vendor_trust_t;

typedef enum {
    EAI_LICENSE_MIT,
    EAI_LICENSE_APACHE_2_0,
    EAI_LICENSE_GPL_3_0,
    EAI_LICENSE_BSD_3,
    EAI_LICENSE_PROPRIETARY,
    EAI_LICENSE_UNKNOWN,
} eai_license_type_t;

typedef struct {
    char              name[EAI_SBOM_NAME_MAX];
    char              version[EAI_SBOM_VERSION_MAX];
    char              vendor[EAI_SBOM_VENDOR_MAX];
    char              hash[EAI_SBOM_HASH_MAX];
    eai_license_type_t license;
    eai_vendor_trust_t vendor_trust;
    bool              integrity_verified;
    bool              vulnerability_known;
    char              vulnerability_id[32];
    uint64_t          added_ts;
    uint64_t          last_checked_ts;
} eai_sbom_component_t;

typedef struct {
    eai_sbom_component_t components[EAI_SBOM_MAX_COMPONENTS];
    int                  count;
    char                 project_name[EAI_SBOM_NAME_MAX];
    char                 project_version[EAI_SBOM_VERSION_MAX];
    uint64_t             generated_ts;
    bool                 all_verified;
} eai_fw_supply_chain_t;

/* Initialize an SBOM supply-chain tracking context.
 *
 * Caller-allocated context with no internal locking; not thread-safe. Must be
 * called before any other eai_fw_sc_* function.
 *
 * @param sc               Caller-allocated context. Must not be NULL.
 * @param project_name     Project name, non-empty, < EAI_SBOM_NAME_MAX chars.
 * @param project_version  Project version, non-empty, < EAI_SBOM_VERSION_MAX chars.
 * @return EAI_OK on success; EAI_ERR_INVALID for NULL/empty/oversized inputs.
 *
 * Example:
 *   eai_fw_sc_init(&sc, "app", "1.0.0");                                    // 0
 */
eai_status_t eai_fw_sc_init(eai_fw_supply_chain_t *sc, const char *project_name,
                             const char *project_version);

/* Append a component entry with initial trust EAI_VENDOR_UNKNOWN and clear
 * sc->all_verified.
 *
 * @param sc       Initialized context. Must not be NULL.
 * @param name     Component name, non-empty, < EAI_SBOM_NAME_MAX chars.
 * @param version  Version string, non-empty, < EAI_SBOM_VERSION_MAX chars.
 * @param vendor   Vendor name, non-empty, < EAI_SBOM_VENDOR_MAX chars.
 * @param hash     Optional hash token (NULL allowed; if non-NULL must be
 *                 non-empty and < EAI_SBOM_HASH_MAX chars).
 * @param license  SPDX/license enum value in [EAI_LICENSE_MIT, EAI_LICENSE_UNKNOWN].
 * @return EAI_OK on success; EAI_ERR_INVALID on invalid args/counts/enum;
 *         EAI_ERR_NOMEM when EAI_SBOM_MAX_COMPONENTS entries are already held.
 *
 * Example:
 *   eai_fw_sc_add_component(&sc, "mod1", "1.0", "vendor-x",
 *                           "sha256:ccc", EAI_LICENSE_MIT);                  // 0
 */
eai_status_t eai_fw_sc_add_component(eai_fw_supply_chain_t *sc, const char *name,
                                      const char *version, const char *vendor,
                                      const char *hash, eai_license_type_t license);

/* Update vendor_trust for every component belonging to vendor.
 *
 * Downgrading to EAI_VENDOR_BLOCKED / EAI_VENDOR_UNTRUSTED (or from
 * VERIFIED/TRUSTED back to UNKNOWN) clears integrity_verified and
 * last_checked_ts on affected entries and resets sc->all_verified to false.
 *
 * @param sc      Initialized context. Must not be NULL.
 * @param vendor  Vendor name, non-empty, < EAI_SBOM_VENDOR_MAX chars.
 * @param trust   Trust enum value in [EAI_VENDOR_VERIFIED, EAI_VENDOR_BLOCKED].
 * @return EAI_OK on success; EAI_ERR_INVALID on invalid args/counts/enum;
 *         EAI_ERR_NOT_FOUND if no component carries vendor.
 *
 * Example:
 *   eai_fw_sc_set_vendor_trust(&sc, "vendor-x", EAI_VENDOR_TRUSTED);         // 0
 */
eai_status_t eai_fw_sc_set_vendor_trust(eai_fw_supply_chain_t *sc, const char *vendor,
                                         eai_vendor_trust_t trust);

/* Evaluate local vendor-trust and vulnerability status for every SBOM entry
 * matching name.
 *
 * Bookkeeping only: does not compute cryptographic hashes (Section 28 status:
 * Experimental). EAI_VENDOR_UNKNOWN (default on add), EAI_VENDOR_VERIFIED, and
 * EAI_VENDOR_TRUSTED all pass unless vulnerability_known is set — so EAI_OK
 * means no matched entry is explicitly refused, not that provenance has been
 * affirmatively verified. Refuses any entry with EAI_VENDOR_BLOCKED,
 * EAI_VENDOR_UNTRUSTED, or vulnerability_known == true, clearing
 * integrity_verified on that entry and sc->all_verified before returning
 * EAI_ERR_PERMISSION.
 *
 * @param sc    Initialized context. Must not be NULL.
 * @param name  Component name, non-empty, < EAI_SBOM_NAME_MAX chars.
 * @return EAI_OK if all matching entries pass (including EAI_VENDOR_UNKNOWN,
 *         EAI_VENDOR_VERIFIED, and EAI_VENDOR_TRUSTED);
 *         EAI_ERR_INVALID on invalid args/counts;
 *         EAI_ERR_NOT_FOUND if no entry matches name;
 *         EAI_ERR_PERMISSION if any matching entry is BLOCKED, UNTRUSTED, or
 *         has vulnerability_known == true.
 *
 * Example:
 *   eai_fw_sc_verify_component(&sc, "mod1");                                 // 0 (or 6 if refused)
 */
eai_status_t eai_fw_sc_verify_component(eai_fw_supply_chain_t *sc, const char *name);

/* Evaluate every SBOM slot directly so duplicate component names cannot shadow
 * an EAI_VENDOR_BLOCKED, EAI_VENDOR_UNTRUSTED, or vulnerable entry.
 *
 * EAI_VENDOR_UNKNOWN (initial trust from add_component), EAI_VENDOR_VERIFIED,
 * and EAI_VENDOR_TRUSTED all pass unless vulnerability_known is set; EAI_OK
 * means no registered component is explicitly refused, not that every vendor
 * has been affirmatively vouched for. Empty SBOMs fail closed (EAI_ERR_NOT_FOUND).
 *
 * @param sc  Initialized context. Must not be NULL.
 * @return EAI_OK if count > 0 and all entries pass (including EAI_VENDOR_UNKNOWN,
 *         sets sc->all_verified = true);
 *         EAI_ERR_INVALID if sc is NULL or counts are out of range;
 *         EAI_ERR_NOT_FOUND if sc->count == 0 (sets sc->all_verified = false);
 *         EAI_ERR_PERMISSION if any slot is BLOCKED, UNTRUSTED, or vulnerable
 *         (sets sc->all_verified = false).
 *
 * Example:
 *   eai_fw_sc_verify_all(&sc);                                               // 0 (or 3 empty / 6 refused)
 */
eai_status_t eai_fw_sc_verify_all(eai_fw_supply_chain_t *sc);

/* Flag every SBOM entry matching name with a known vulnerability identifier
 * and clear integrity_verified / last_checked_ts and sc->all_verified so
 * subsequent verify_* calls refuse that name with EAI_ERR_PERMISSION. This
 * flag persists for the lifetime of the sc context (there is no un-flag or
 * remove-component API, so adding a newer entry under the same name still fails
 * verification); remediation requires re-initializing via eai_fw_sc_init().
 *
 * @param sc       Initialized context. Must not be NULL.
 * @param name     Component name, non-empty, < EAI_SBOM_NAME_MAX chars.
 * @param vuln_id  Vulnerability ID, non-empty, < 32 chars.
 * @return EAI_OK on success; EAI_ERR_INVALID on invalid args/counts;
 *         EAI_ERR_NOT_FOUND if no entry matches name.
 *
 * Example:
 *   eai_fw_sc_flag_vulnerability(&sc, "libcrypto", "CVE-2026-0001");         // 0
 */
eai_status_t eai_fw_sc_flag_vulnerability(eai_fw_supply_chain_t *sc, const char *name,
                                           const char *vuln_id);

/* Count components carrying the specified vendor_trust level.
 *
 * @param sc     Initialized context. May be NULL.
 * @param trust  Trust enum value in [EAI_VENDOR_VERIFIED, EAI_VENDOR_BLOCKED].
 * @return Matching component count, or 0 if sc is NULL, counts are out of range,
 *         or trust is invalid.
 *
 * Example:
 *   eai_fw_sc_count_by_trust(&sc, EAI_VENDOR_UNKNOWN);                       // 1
 */
int          eai_fw_sc_count_by_trust(const eai_fw_supply_chain_t *sc, eai_vendor_trust_t trust);

/* Check whether all component licenses are compatible with project_license
 * (refuses GPL-3.0 dependencies for MIT, BSD-3, and Proprietary projects).
 *
 * @param sc               Initialized context. May be NULL.
 * @param project_license  Target project license enum value.
 * @return true if compatible; false on GPL-3.0 conflict or invalid args/counts/enum.
 *
 * Example:
 *   eai_fw_sc_license_compatible(&sc, EAI_LICENSE_MIT);                      // false if GPL-3.0 present
 */
bool         eai_fw_sc_license_compatible(const eai_fw_supply_chain_t *sc,
                                           eai_license_type_t project_license);

/* Print the SBOM summary table for an initialized context to stdout.
 *
 * @param sc  Initialized context. May be NULL (no-op on NULL or invalid counts).
 *
 * Example:
 *   eai_fw_sc_report(&sc);
 */
void         eai_fw_sc_report(const eai_fw_supply_chain_t *sc);

#endif /* EAI_FW_SUPPLY_CHAIN_H */
