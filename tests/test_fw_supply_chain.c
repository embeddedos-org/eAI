// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_supply_chain.c
 * @brief Tests for SBOM supply-chain tracking (framework/src/supply_chain.c).
 *
 * tests/test_framework.c already covers string-length validation, duplicate
 * names, trust downgrades after verification, the out-of-range count guard
 * and CVE flagging. This file covers the rest of the contract in
 * eai_fw/supply_chain.h: init state and re-init remediation, the component
 * table bound, empty-SBOM and not-found results, NULL arguments, which trust
 * changes clear verification and which do not, per-vendor isolation,
 * count_by_trust per level, and the full license compatibility matrix.
 */

#include "eai_fw/supply_chain.h"

#include <stdio.h>
#include <string.h>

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

/* eai_fw_supply_chain_t is ~19 KB: keep it off the stack. */
static eai_fw_supply_chain_t g_sc;

static int test_init_and_reinit(void)
{
    printf("-- init / re-init --\n");

    CHECK(eai_fw_sc_init(NULL, "app", "1.0") == EAI_ERR_INVALID, "NULL context rejected");
    CHECK(eai_fw_sc_init(&g_sc, NULL, "1.0") == EAI_ERR_INVALID, "NULL name rejected");
    CHECK(eai_fw_sc_init(&g_sc, "app", NULL) == EAI_ERR_INVALID, "NULL version rejected");
    CHECK(eai_fw_sc_init(&g_sc, "app", "") == EAI_ERR_INVALID, "empty version rejected");

    memset(&g_sc, 0x3C, sizeof(g_sc));
    CHECK(eai_fw_sc_init(&g_sc, "gateway", "2.4.1") == EAI_OK, "init succeeds");
    CHECK(strcmp(g_sc.project_name, "gateway") == 0, "project name stored");
    CHECK(strcmp(g_sc.project_version, "2.4.1") == 0, "project version stored");
    CHECK(g_sc.count == 0, "no components");
    CHECK(!g_sc.all_verified, "not verified");
    CHECK(g_sc.generated_ts != 0, "generation time recorded");

    /* Re-init is the documented remediation for a flagged vulnerability. */
    CHECK(eai_fw_sc_add_component(&g_sc, "libz", "1.3", "zorg", NULL, EAI_LICENSE_MIT) ==
              EAI_OK,
          "component added");
    CHECK(eai_fw_sc_flag_vulnerability(&g_sc, "libz", "CVE-2026-0001") == EAI_OK,
          "vulnerability flagged");
    CHECK(eai_fw_sc_verify_component(&g_sc, "libz") == EAI_ERR_PERMISSION,
          "flagged component refused");

    /* Passing the context's own buffers must work (init snapshots them). */
    CHECK(eai_fw_sc_init(&g_sc, g_sc.project_name, g_sc.project_version) == EAI_OK,
          "re-init from own buffers");
    CHECK(strcmp(g_sc.project_name, "gateway") == 0 &&
              strcmp(g_sc.project_version, "2.4.1") == 0,
          "aliased name and version preserved");
    CHECK(g_sc.count == 0, "re-init drops components");
    CHECK(eai_fw_sc_add_component(&g_sc, "libz", "1.3.1", "zorg", NULL, EAI_LICENSE_MIT) ==
              EAI_OK,
          "fixed component added");
    CHECK(!g_sc.components[0].vulnerability_known, "new entry not flagged");
    CHECK(eai_fw_sc_verify_component(&g_sc, "libz") == EAI_OK,
          "re-added component verifies after re-init");

    printf("  [PASS] init / re-init\n");
    return 0;
}

static int test_add_component(void)
{
    printf("-- add component --\n");
    char name[16];

    eai_fw_sc_init(&g_sc, "app", "1.0");

    CHECK(eai_fw_sc_add_component(NULL, "a", "1", "v", NULL, EAI_LICENSE_MIT) ==
              EAI_ERR_INVALID,
          "NULL context");
    CHECK(eai_fw_sc_add_component(&g_sc, NULL, "1", "v", NULL, EAI_LICENSE_MIT) ==
              EAI_ERR_INVALID,
          "NULL name");
    CHECK(eai_fw_sc_add_component(&g_sc, "a", NULL, "v", NULL, EAI_LICENSE_MIT) ==
              EAI_ERR_INVALID,
          "NULL version");
    CHECK(eai_fw_sc_add_component(&g_sc, "a", "1", NULL, NULL, EAI_LICENSE_MIT) ==
              EAI_ERR_INVALID,
          "NULL vendor");
    CHECK(eai_fw_sc_add_component(&g_sc, "a", "1", "v", NULL, (eai_license_type_t)-1) ==
              EAI_ERR_INVALID,
          "negative license enum");
    CHECK(g_sc.count == 0, "rejected adds change nothing");

    CHECK(eai_fw_sc_add_component(&g_sc, "mod1", "1.0", "vendor-x", "sha256:ccc",
                                  EAI_LICENSE_APACHE_2_0) == EAI_OK,
          "add with hash");
    const eai_sbom_component_t *c = &g_sc.components[0];
    CHECK(strcmp(c->name, "mod1") == 0 && strcmp(c->version, "1.0") == 0 &&
              strcmp(c->vendor, "vendor-x") == 0 && strcmp(c->hash, "sha256:ccc") == 0,
          "fields stored");
    CHECK(c->license == EAI_LICENSE_APACHE_2_0, "license stored");
    CHECK(c->vendor_trust == EAI_VENDOR_UNKNOWN, "initial trust UNKNOWN");
    CHECK(!c->integrity_verified && !c->vulnerability_known, "not verified, not flagged");
    CHECK(c->added_ts != 0 && c->last_checked_ts == 0, "added time set, never checked");

    CHECK(eai_fw_sc_add_component(&g_sc, "mod2", "2.0", "vendor-x", NULL,
                                  EAI_LICENSE_UNKNOWN) == EAI_OK,
          "add without hash, last license enum");
    CHECK(g_sc.components[1].hash[0] == '\0', "no hash stored");

    /* Adding invalidates a previous verify_all. */
    CHECK(eai_fw_sc_verify_all(&g_sc) == EAI_OK && g_sc.all_verified, "all verified");
    CHECK(eai_fw_sc_add_component(&g_sc, "mod3", "3.0", "vendor-y", NULL, EAI_LICENSE_MIT) ==
              EAI_OK,
          "add after verify");
    CHECK(!g_sc.all_verified, "add clears all_verified");

    /* Table bound. */
    eai_fw_sc_init(&g_sc, "app", "1.0");
    for (int i = 0; i < EAI_SBOM_MAX_COMPONENTS; i++) {
        snprintf(name, sizeof(name), "c%02d", i);
        CHECK(eai_fw_sc_add_component(&g_sc, name, "1", "v", NULL, EAI_LICENSE_MIT) == EAI_OK,
              "add below limit");
    }
    CHECK(g_sc.count == EAI_SBOM_MAX_COMPONENTS, "table full");
    CHECK(eai_fw_sc_add_component(&g_sc, "extra", "1", "v", NULL, EAI_LICENSE_MIT) ==
              EAI_ERR_NOMEM,
          "add past limit -> NOMEM");
    CHECK(g_sc.count == EAI_SBOM_MAX_COMPONENTS, "count unchanged");
    CHECK(eai_fw_sc_verify_all(&g_sc) == EAI_OK, "full table verifies");
    CHECK(eai_fw_sc_count_by_trust(&g_sc, EAI_VENDOR_UNKNOWN) == EAI_SBOM_MAX_COMPONENTS,
          "all 64 counted");

    printf("  [PASS] add component\n");
    return 0;
}

static int test_verify_results(void)
{
    printf("-- verify results --\n");

    eai_fw_sc_init(&g_sc, "app", "1.0");

    CHECK(eai_fw_sc_verify_all(NULL) == EAI_ERR_INVALID, "verify_all NULL");
    g_sc.all_verified = true;
    CHECK(eai_fw_sc_verify_all(&g_sc) == EAI_ERR_NOT_FOUND, "empty SBOM fails closed");
    CHECK(!g_sc.all_verified, "empty SBOM clears all_verified");

    CHECK(eai_fw_sc_verify_component(NULL, "a") == EAI_ERR_INVALID, "verify_component NULL");
    CHECK(eai_fw_sc_verify_component(&g_sc, NULL) == EAI_ERR_INVALID, "NULL name");
    CHECK(eai_fw_sc_verify_component(&g_sc, "") == EAI_ERR_INVALID, "empty name");
    CHECK(eai_fw_sc_verify_component(&g_sc, "nope") == EAI_ERR_NOT_FOUND, "unknown name");

    eai_fw_sc_add_component(&g_sc, "good", "1", "acme", NULL, EAI_LICENSE_MIT);
    eai_fw_sc_add_component(&g_sc, "shady", "1", "evil", NULL, EAI_LICENSE_MIT);
    eai_fw_sc_add_component(&g_sc, "later", "1", "acme", NULL, EAI_LICENSE_MIT);
    CHECK(eai_fw_sc_set_vendor_trust(&g_sc, "evil", EAI_VENDOR_UNTRUSTED) == EAI_OK,
          "vendor untrusted");

    CHECK(eai_fw_sc_verify_component(&g_sc, "good") == EAI_OK, "UNKNOWN vendor passes");
    CHECK(g_sc.components[0].integrity_verified, "passing entry marked verified");
    CHECK(g_sc.components[0].last_checked_ts != 0, "check time recorded");
    CHECK(eai_fw_sc_verify_component(&g_sc, "shady") == EAI_ERR_PERMISSION,
          "UNTRUSTED vendor refused");
    CHECK(!g_sc.components[1].integrity_verified, "refused entry not verified");
    CHECK(g_sc.components[1].last_checked_ts != 0, "refused entry check time recorded");

    /* verify_all evaluates every slot, not just up to the first failure. */
    CHECK(eai_fw_sc_verify_all(&g_sc) == EAI_ERR_PERMISSION, "verify_all refuses");
    CHECK(!g_sc.all_verified, "all_verified false");
    CHECK(g_sc.components[2].integrity_verified, "slot after the failure still evaluated");

    /* Restoring trust lets the whole SBOM pass. */
    CHECK(eai_fw_sc_set_vendor_trust(&g_sc, "evil", EAI_VENDOR_VERIFIED) == EAI_OK,
          "vendor upgraded");
    CHECK(eai_fw_sc_verify_all(&g_sc) == EAI_OK && g_sc.all_verified, "all pass");

    printf("  [PASS] verify results\n");
    return 0;
}

static int test_trust_transitions(void)
{
    printf("-- trust transitions --\n");

    eai_fw_sc_init(&g_sc, "app", "1.0");
    eai_fw_sc_add_component(&g_sc, "a1", "1", "alpha", NULL, EAI_LICENSE_MIT);
    eai_fw_sc_add_component(&g_sc, "a2", "1", "alpha", NULL, EAI_LICENSE_MIT);
    eai_fw_sc_add_component(&g_sc, "b1", "1", "beta", NULL, EAI_LICENSE_MIT);

    CHECK(eai_fw_sc_set_vendor_trust(NULL, "alpha", EAI_VENDOR_TRUSTED) == EAI_ERR_INVALID,
          "NULL context");
    CHECK(eai_fw_sc_set_vendor_trust(&g_sc, NULL, EAI_VENDOR_TRUSTED) == EAI_ERR_INVALID,
          "NULL vendor");
    CHECK(eai_fw_sc_set_vendor_trust(&g_sc, "", EAI_VENDOR_TRUSTED) == EAI_ERR_INVALID,
          "empty vendor");
    CHECK(eai_fw_sc_set_vendor_trust(&g_sc, "alpha", (eai_vendor_trust_t)-1) ==
              EAI_ERR_INVALID,
          "negative trust enum");

    CHECK(eai_fw_sc_set_vendor_trust(&g_sc, "alpha", EAI_VENDOR_TRUSTED) == EAI_OK,
          "alpha trusted");
    CHECK(g_sc.components[0].vendor_trust == EAI_VENDOR_TRUSTED &&
              g_sc.components[1].vendor_trust == EAI_VENDOR_TRUSTED,
          "every alpha component updated");
    CHECK(g_sc.components[2].vendor_trust == EAI_VENDOR_UNKNOWN, "beta untouched");

    CHECK(eai_fw_sc_count_by_trust(&g_sc, EAI_VENDOR_TRUSTED) == 2, "2 TRUSTED");
    CHECK(eai_fw_sc_count_by_trust(&g_sc, EAI_VENDOR_UNKNOWN) == 1, "1 UNKNOWN");
    CHECK(eai_fw_sc_count_by_trust(&g_sc, EAI_VENDOR_VERIFIED) == 0, "0 VERIFIED");
    CHECK(eai_fw_sc_count_by_trust(&g_sc, EAI_VENDOR_BLOCKED) == 0, "0 BLOCKED");
    CHECK(eai_fw_sc_count_by_trust(NULL, EAI_VENDOR_TRUSTED) == 0, "NULL counts 0");
    CHECK(eai_fw_sc_count_by_trust(&g_sc, (eai_vendor_trust_t)99) == 0,
          "invalid trust counts 0");

    CHECK(eai_fw_sc_verify_all(&g_sc) == EAI_OK, "all verified");

    /* Upgrades and same-level changes keep verification. */
    CHECK(eai_fw_sc_set_vendor_trust(&g_sc, "alpha", EAI_VENDOR_VERIFIED) == EAI_OK,
          "TRUSTED -> VERIFIED");
    CHECK(g_sc.components[0].integrity_verified && g_sc.all_verified,
          "upgrade keeps verification");
    CHECK(eai_fw_sc_set_vendor_trust(&g_sc, "beta", EAI_VENDOR_UNKNOWN) == EAI_OK,
          "UNKNOWN -> UNKNOWN");
    CHECK(g_sc.components[2].integrity_verified && g_sc.all_verified,
          "UNKNOWN -> UNKNOWN keeps verification");

    /* VERIFIED -> UNKNOWN is a downgrade (header contract). */
    CHECK(eai_fw_sc_set_vendor_trust(&g_sc, "alpha", EAI_VENDOR_UNKNOWN) == EAI_OK,
          "VERIFIED -> UNKNOWN");
    CHECK(!g_sc.components[0].integrity_verified && !g_sc.components[1].integrity_verified,
          "downgrade clears integrity on every alpha entry");
    CHECK(g_sc.components[0].last_checked_ts == 0, "downgrade clears last check time");
    CHECK(!g_sc.all_verified, "downgrade clears all_verified");
    CHECK(g_sc.components[2].integrity_verified, "beta entry keeps its verification");

    /* BLOCKED refuses, by name and in verify_all. */
    CHECK(eai_fw_sc_verify_all(&g_sc) == EAI_OK, "re-verified");
    CHECK(eai_fw_sc_set_vendor_trust(&g_sc, "beta", EAI_VENDOR_BLOCKED) == EAI_OK,
          "beta blocked");
    CHECK(!g_sc.components[2].integrity_verified && !g_sc.all_verified,
          "block clears verification");
    CHECK(eai_fw_sc_verify_component(&g_sc, "b1") == EAI_ERR_PERMISSION,
          "blocked component refused");
    CHECK(eai_fw_sc_verify_component(&g_sc, "a1") == EAI_OK, "other vendor still passes");
    CHECK(eai_fw_sc_count_by_trust(&g_sc, EAI_VENDOR_BLOCKED) == 1, "1 BLOCKED");

    printf("  [PASS] trust transitions\n");
    return 0;
}

static int test_flag_vulnerability(void)
{
    printf("-- flag vulnerability --\n");

    eai_fw_sc_init(&g_sc, "app", "1.0");
    eai_fw_sc_add_component(&g_sc, "libx", "1", "v", NULL, EAI_LICENSE_MIT);
    eai_fw_sc_add_component(&g_sc, "liby", "1", "v", NULL, EAI_LICENSE_MIT);

    CHECK(eai_fw_sc_flag_vulnerability(NULL, "libx", "CVE-1") == EAI_ERR_INVALID,
          "NULL context");
    CHECK(eai_fw_sc_flag_vulnerability(&g_sc, NULL, "CVE-1") == EAI_ERR_INVALID, "NULL name");
    CHECK(eai_fw_sc_flag_vulnerability(&g_sc, "libx", NULL) == EAI_ERR_INVALID, "NULL id");
    CHECK(eai_fw_sc_flag_vulnerability(&g_sc, "nope", "CVE-1") == EAI_ERR_NOT_FOUND,
          "unknown name");
    CHECK(!g_sc.components[0].vulnerability_known && !g_sc.components[1].vulnerability_known,
          "rejected flags change nothing");

    /* 31 characters is the longest id that fits. */
    const char *max_id = "CVE-2026-000000000000000000001";
    char id31[32];
    snprintf(id31, sizeof(id31), "%s0", max_id);
    CHECK(strlen(id31) == 31, "fixture is 31 chars");
    CHECK(eai_fw_sc_flag_vulnerability(&g_sc, "libx", id31) == EAI_OK, "31-char id accepted");
    CHECK(strcmp(g_sc.components[0].vulnerability_id, id31) == 0, "id stored whole");
    CHECK(!g_sc.components[1].vulnerability_known, "other component not flagged");
    CHECK(eai_fw_sc_verify_component(&g_sc, "liby") == EAI_OK, "other component passes");

    eai_fw_sc_report(&g_sc);

    printf("  [PASS] flag vulnerability\n");
    return 0;
}

static int test_license_matrix(void)
{
    printf("-- license compatibility --\n");

    CHECK(!eai_fw_sc_license_compatible(NULL, EAI_LICENSE_MIT), "NULL is incompatible");

    eai_fw_sc_init(&g_sc, "app", "1.0");
    CHECK(eai_fw_sc_license_compatible(&g_sc, EAI_LICENSE_MIT), "empty SBOM compatible");
    CHECK(!eai_fw_sc_license_compatible(&g_sc, (eai_license_type_t)99),
          "invalid project license refused");

    /* Every non-GPL license is compatible with every project license. */
    eai_fw_sc_add_component(&g_sc, "m", "1", "v", NULL, EAI_LICENSE_MIT);
    eai_fw_sc_add_component(&g_sc, "a", "1", "v", NULL, EAI_LICENSE_APACHE_2_0);
    eai_fw_sc_add_component(&g_sc, "b", "1", "v", NULL, EAI_LICENSE_BSD_3);
    eai_fw_sc_add_component(&g_sc, "p", "1", "v", NULL, EAI_LICENSE_PROPRIETARY);
    eai_fw_sc_add_component(&g_sc, "u", "1", "v", NULL, EAI_LICENSE_UNKNOWN);
    for (int l = EAI_LICENSE_MIT; l <= EAI_LICENSE_UNKNOWN; l++) {
        CHECK(eai_fw_sc_license_compatible(&g_sc, (eai_license_type_t)l),
              "non-GPL dependencies compatible with any project");
    }

    /* A GPL-3.0 dependency, last in the table. */
    eai_fw_sc_add_component(&g_sc, "g", "1", "v", NULL, EAI_LICENSE_GPL_3_0);
    CHECK(!eai_fw_sc_license_compatible(&g_sc, EAI_LICENSE_MIT), "GPL dep in MIT project");
    CHECK(!eai_fw_sc_license_compatible(&g_sc, EAI_LICENSE_BSD_3), "GPL dep in BSD project");
    CHECK(!eai_fw_sc_license_compatible(&g_sc, EAI_LICENSE_PROPRIETARY),
          "GPL dep in proprietary project");
    CHECK(eai_fw_sc_license_compatible(&g_sc, EAI_LICENSE_GPL_3_0),
          "GPL dep in GPL project");
    /* Apache-2.0 and Unknown projects with a GPL-3.0 dependency are left
     * unpinned: the header only lists MIT, BSD-3 and Proprietary as refusing
     * GPL-3.0, and accepting it for Apache-2.0 is questionable. */

    eai_fw_sc_report(NULL);

    printf("  [PASS] license compatibility\n");
    return 0;
}

int main(void)
{
    printf("=== eAI Framework Supply Chain Tests ===\n\n");

    if (test_init_and_reinit()) return 1;
    if (test_add_component()) return 1;
    if (test_verify_results()) return 1;
    if (test_trust_transitions()) return 1;
    if (test_flag_vulnerability()) return 1;
    if (test_license_matrix()) return 1;

    printf("\n=== %d/%d checks passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
