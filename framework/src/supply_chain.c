// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_fw/supply_chain.h"
#include "eai/log.h"

#include <string.h>
#include <stdio.h>
#include <time.h>

#define MOD "supply-chain"

static uint64_t sc_now(void) {
    return (uint64_t)time(NULL);
}

static bool sc_counts_valid(const eai_fw_supply_chain_t *sc) {
    return sc->count >= 0 && sc->count <= EAI_SBOM_MAX_COMPONENTS;
}

static bool sc_trust_valid(eai_vendor_trust_t trust) {
    return trust >= EAI_VENDOR_VERIFIED && trust <= EAI_VENDOR_BLOCKED;
}

static bool sc_license_valid(eai_license_type_t license) {
    return license >= EAI_LICENSE_MIT && license <= EAI_LICENSE_UNKNOWN;
}

static bool sc_valid_str(const char *s, size_t max_buf, size_t *len_out) {
    if (!s || s[0] == '\0') return false;
    const char *nul = (const char *)memchr(s, '\0', max_buf);
    if (!nul) return false;
    if (len_out) *len_out = (size_t)(nul - s);
    return true;
}

static eai_status_t verify_slot(eai_sbom_component_t *c, uint64_t now) {
    if (c->vendor_trust == EAI_VENDOR_BLOCKED ||
        c->vendor_trust == EAI_VENDOR_UNTRUSTED) {
        c->integrity_verified = false;
        c->last_checked_ts = now;
        EAI_LOG_ERROR(MOD, "component '%s' (%s) rejected (%s vendor '%s')",
                      c->name, c->version,
                      c->vendor_trust == EAI_VENDOR_BLOCKED ? "blocked" : "untrusted",
                      c->vendor);
        return EAI_ERR_PERMISSION;
    }
    if (c->vulnerability_known) {
        c->integrity_verified = false;
        c->last_checked_ts = now;
        EAI_LOG_ERROR(MOD, "component '%s' (%s) has known vulnerability (%s)",
                      c->name, c->version, c->vulnerability_id);
        return EAI_ERR_PERMISSION;
    }
    c->integrity_verified = true;
    c->last_checked_ts = now;
    EAI_LOG_INFO(MOD, "verified component: %s", c->name);
    return EAI_OK;
}

static const char *trust_str(eai_vendor_trust_t t) {
    switch (t) {
        case EAI_VENDOR_VERIFIED:  return "VERIFIED";
        case EAI_VENDOR_TRUSTED:   return "TRUSTED";
        case EAI_VENDOR_UNKNOWN:   return "UNKNOWN";
        case EAI_VENDOR_UNTRUSTED: return "UNTRUSTED";
        case EAI_VENDOR_BLOCKED:   return "BLOCKED";
        default:                   return "?";
    }
}

static const char *license_str(eai_license_type_t l) {
    switch (l) {
        case EAI_LICENSE_MIT:         return "MIT";
        case EAI_LICENSE_APACHE_2_0:  return "Apache-2.0";
        case EAI_LICENSE_GPL_3_0:     return "GPL-3.0";
        case EAI_LICENSE_BSD_3:       return "BSD-3-Clause";
        case EAI_LICENSE_PROPRIETARY: return "Proprietary";
        case EAI_LICENSE_UNKNOWN:     return "Unknown";
        default:                      return "?";
    }
}

eai_status_t eai_fw_sc_init(eai_fw_supply_chain_t *sc, const char *project_name,
                             const char *project_version) {
    size_t name_len = 0, ver_len = 0;
    if (!sc ||
        !sc_valid_str(project_name, EAI_SBOM_NAME_MAX, &name_len) ||
        !sc_valid_str(project_version, EAI_SBOM_VERSION_MAX, &ver_len)) {
        return EAI_ERR_INVALID;
    }

    /* Snapshot before zeroing in case caller aliases sc->project_name/version. */
    char name_copy[EAI_SBOM_NAME_MAX];
    char ver_copy[EAI_SBOM_VERSION_MAX];
    memcpy(name_copy, project_name, name_len + 1);
    memcpy(ver_copy, project_version, ver_len + 1);

    memset(sc, 0, sizeof(*sc));
    memcpy(sc->project_name, name_copy, name_len + 1);
    memcpy(sc->project_version, ver_copy, ver_len + 1);
    sc->generated_ts = sc_now();
    EAI_LOG_INFO(MOD, "SBOM initialized for %s v%s", sc->project_name, sc->project_version);
    return EAI_OK;
}

eai_status_t eai_fw_sc_add_component(eai_fw_supply_chain_t *sc, const char *name,
                                      const char *version, const char *vendor,
                                      const char *hash, eai_license_type_t license) {
    if (!sc || !sc_counts_valid(sc) || !sc_license_valid(license)) {
        return EAI_ERR_INVALID;
    }
    size_t name_len = 0, ver_len = 0, vendor_len = 0, hash_len = 0;
    if (!sc_valid_str(name, EAI_SBOM_NAME_MAX, &name_len) ||
        !sc_valid_str(version, EAI_SBOM_VERSION_MAX, &ver_len) ||
        !sc_valid_str(vendor, EAI_SBOM_VENDOR_MAX, &vendor_len)) {
        return EAI_ERR_INVALID;
    }
    if (hash && !sc_valid_str(hash, EAI_SBOM_HASH_MAX, &hash_len)) {
        return EAI_ERR_INVALID;
    }
    if (sc->count >= EAI_SBOM_MAX_COMPONENTS) return EAI_ERR_NOMEM;

    eai_sbom_component_t *c = &sc->components[sc->count];
    memset(c, 0, sizeof(*c));
    memcpy(c->name, name, name_len + 1);
    memcpy(c->version, version, ver_len + 1);
    memcpy(c->vendor, vendor, vendor_len + 1);
    if (hash) memcpy(c->hash, hash, hash_len + 1);
    c->license = license;
    c->vendor_trust = EAI_VENDOR_UNKNOWN;
    c->added_ts = sc_now();
    sc->count++;
    sc->all_verified = false;

    EAI_LOG_INFO(MOD, "added component: %s v%s (%s)", name, version, vendor);
    return EAI_OK;
}

eai_status_t eai_fw_sc_set_vendor_trust(eai_fw_supply_chain_t *sc, const char *vendor,
                                         eai_vendor_trust_t trust) {
    if (!sc || !sc_counts_valid(sc) || !sc_trust_valid(trust)) {
        return EAI_ERR_INVALID;
    }
    if (!sc_valid_str(vendor, EAI_SBOM_VENDOR_MAX, NULL)) {
        return EAI_ERR_INVALID;
    }

    int updated = 0;
    for (int i = 0; i < sc->count; i++) {
        if (strcmp(sc->components[i].vendor, vendor) == 0) {
            eai_vendor_trust_t prev = sc->components[i].vendor_trust;
            sc->components[i].vendor_trust = trust;
            if (trust == EAI_VENDOR_BLOCKED || trust == EAI_VENDOR_UNTRUSTED ||
                (trust == EAI_VENDOR_UNKNOWN &&
                 (prev == EAI_VENDOR_VERIFIED || prev == EAI_VENDOR_TRUSTED))) {
                sc->components[i].integrity_verified = false;
                sc->components[i].last_checked_ts = 0;
                sc->all_verified = false;
            }
            updated++;
        }
    }

    if (updated == 0) return EAI_ERR_NOT_FOUND;
    EAI_LOG_INFO(MOD, "set vendor '%s' trust to %s (%d components)",
                 vendor, trust_str(trust), updated);
    return EAI_OK;
}

eai_status_t eai_fw_sc_verify_component(eai_fw_supply_chain_t *sc, const char *name) {
    if (!sc || !sc_counts_valid(sc) ||
        !sc_valid_str(name, EAI_SBOM_NAME_MAX, NULL)) {
        return EAI_ERR_INVALID;
    }

    uint64_t now = sc_now();
    int matches = 0;
    bool failed = false;
    for (int i = 0; i < sc->count; i++) {
        if (strcmp(sc->components[i].name, name) == 0) {
            matches++;
            if (verify_slot(&sc->components[i], now) != EAI_OK) {
                failed = true;
            }
        }
    }

    if (matches == 0) return EAI_ERR_NOT_FOUND;
    if (failed) {
        sc->all_verified = false;
        return EAI_ERR_PERMISSION;
    }
    return EAI_OK;
}

eai_status_t eai_fw_sc_verify_all(eai_fw_supply_chain_t *sc) {
    if (!sc || !sc_counts_valid(sc)) return EAI_ERR_INVALID;
    if (sc->count == 0) {
        sc->all_verified = false;
        EAI_LOG_WARN(MOD, "SBOM verification failed: no components registered");
        return EAI_ERR_NOT_FOUND;
    }

    uint64_t now = sc_now();
    bool all_ok = true;
    for (int i = 0; i < sc->count; i++) {
        if (verify_slot(&sc->components[i], now) != EAI_OK) {
            all_ok = false;
        }
    }
    sc->all_verified = all_ok;

    EAI_LOG_INFO(MOD, "SBOM verification: %s", sc->all_verified ? "ALL PASSED" : "SOME FAILED");
    return sc->all_verified ? EAI_OK : EAI_ERR_PERMISSION;
}

eai_status_t eai_fw_sc_flag_vulnerability(eai_fw_supply_chain_t *sc, const char *name,
                                           const char *vuln_id) {
    size_t vlen = 0;
    if (!sc || !sc_counts_valid(sc) ||
        !sc_valid_str(name, EAI_SBOM_NAME_MAX, NULL) ||
        !sc_valid_str(vuln_id, sizeof(sc->components[0].vulnerability_id), &vlen)) {
        return EAI_ERR_INVALID;
    }

    int matches = 0;
    for (int i = 0; i < sc->count; i++) {
        if (strcmp(sc->components[i].name, name) == 0) {
            sc->components[i].vulnerability_known = true;
            sc->components[i].integrity_verified = false;
            sc->components[i].last_checked_ts = 0;
            memcpy(sc->components[i].vulnerability_id, vuln_id, vlen + 1);
            EAI_LOG_WARN(MOD, "vulnerability flagged: %s (%s)", name, vuln_id);
            matches++;
        }
    }
    if (matches == 0) return EAI_ERR_NOT_FOUND;
    sc->all_verified = false;
    return EAI_OK;
}

int eai_fw_sc_count_by_trust(const eai_fw_supply_chain_t *sc, eai_vendor_trust_t trust) {
    if (!sc || !sc_counts_valid(sc) || !sc_trust_valid(trust)) return 0;
    int count = 0;
    for (int i = 0; i < sc->count; i++) {
        if (sc->components[i].vendor_trust == trust) count++;
    }
    return count;
}

bool eai_fw_sc_license_compatible(const eai_fw_supply_chain_t *sc,
                                   eai_license_type_t project_license) {
    if (!sc || !sc_counts_valid(sc) || !sc_license_valid(project_license)) return false;

    for (int i = 0; i < sc->count; i++) {
        if (project_license == EAI_LICENSE_MIT || project_license == EAI_LICENSE_BSD_3) {
            if (sc->components[i].license == EAI_LICENSE_GPL_3_0) {
                EAI_LOG_WARN(MOD, "license conflict: %s is GPL-3.0 in %s project",
                             sc->components[i].name, license_str(project_license));
                return false;
            }
        }
        if (project_license == EAI_LICENSE_PROPRIETARY) {
            if (sc->components[i].license == EAI_LICENSE_GPL_3_0) {
                return false;
            }
        }
    }
    return true;
}

void eai_fw_sc_report(const eai_fw_supply_chain_t *sc) {
    if (!sc || !sc_counts_valid(sc)) return;

    printf("\n=== Software Bill of Materials ===\n");
    printf("Project: %s v%s\n", sc->project_name, sc->project_version);
    printf("Components: %d | Verified: %s\n", sc->count, sc->all_verified ? "ALL" : "PARTIAL");

    int vulns = 0;
    for (int i = 0; i < sc->count; i++) {
        if (sc->components[i].vulnerability_known) vulns++;
    }
    printf("Known vulnerabilities: %d\n", vulns);

    printf("\n%-24s %-10s %-16s %-12s %-10s %s\n",
           "Component", "Version", "Vendor", "License", "Trust", "Vuln");
    printf("------------------------------------------------------------------------------------\n");

    for (int i = 0; i < sc->count; i++) {
        const eai_sbom_component_t *c = &sc->components[i];
        printf("%-24s %-10s %-16s %-12s %-10s %s\n",
               c->name, c->version, c->vendor,
               license_str(c->license), trust_str(c->vendor_trust),
               c->vulnerability_known ? c->vulnerability_id : "-");
    }
}
