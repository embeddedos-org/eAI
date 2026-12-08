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
 * Must be called before any other eai_fw_sc_* function.
 * Returns EAI_ERR_INVALID for NULL, empty, or oversized project_name/version. */
eai_status_t eai_fw_sc_init(eai_fw_supply_chain_t *sc, const char *project_name,
                             const char *project_version);

/* Append a component entry with initial trust EAI_VENDOR_UNKNOWN and clear
 * sc->all_verified. Rejects NULL/empty/oversized inputs, invalid license enum,
 * or corrupted sc->count with EAI_ERR_INVALID, and full tables (>=
 * EAI_SBOM_MAX_COMPONENTS) with EAI_ERR_NOMEM. */
eai_status_t eai_fw_sc_add_component(eai_fw_supply_chain_t *sc, const char *name,
                                      const char *version, const char *vendor,
                                      const char *hash, eai_license_type_t license);

/* Update vendor_trust for all components belonging to vendor. Downgrading to
 * EAI_VENDOR_BLOCKED / EAI_VENDOR_UNTRUSTED (or from TRUSTED/VERIFIED back to
 * UNKNOWN) invalidates integrity_verified on affected entries and clears
 * sc->all_verified. Returns EAI_ERR_NOT_FOUND if no component matches vendor. */
eai_status_t eai_fw_sc_set_vendor_trust(eai_fw_supply_chain_t *sc, const char *vendor,
                                         eai_vendor_trust_t trust);

/* Evaluate local vendor-trust status for every SBOM entry matching name
 * (bookkeeping only: does not compute cryptographic hashes; Section 28 status:
 * Experimental). If any matching entry belongs to EAI_VENDOR_BLOCKED, clears
 * integrity_verified on that entry and sc->all_verified and returns
 * EAI_ERR_PERMISSION. */
eai_status_t eai_fw_sc_verify_component(eai_fw_supply_chain_t *sc, const char *name);

/* Evaluate every SBOM slot directly (so duplicate component names cannot shadow
 * an EAI_VENDOR_BLOCKED entry). Sets sc->all_verified to true only when all slots
 * pass; returns EAI_ERR_PERMISSION otherwise. */
eai_status_t eai_fw_sc_verify_all(eai_fw_supply_chain_t *sc);

/* Flag all SBOM entries matching name with vuln_id (< 32 chars). */
eai_status_t eai_fw_sc_flag_vulnerability(eai_fw_supply_chain_t *sc, const char *name,
                                           const char *vuln_id);

/* Count components with the given trust level (returns 0 on invalid inputs). */
int          eai_fw_sc_count_by_trust(const eai_fw_supply_chain_t *sc, eai_vendor_trust_t trust);

/* Check whether all SBOM component licenses are compatible with project_license
 * (refuses GPL-3.0 dependencies for MIT, BSD-3, and Proprietary projects). */
bool         eai_fw_sc_license_compatible(const eai_fw_supply_chain_t *sc,
                                           eai_license_type_t project_license);

/* Print the SBOM summary table for an initialized sc to stdout. */
void         eai_fw_sc_report(const eai_fw_supply_chain_t *sc);

#endif /* EAI_FW_SUPPLY_CHAIN_H */
