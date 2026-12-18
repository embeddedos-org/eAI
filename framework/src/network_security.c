// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_fw/network_security.h"
#include "eai/log.h"

#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

#define MOD "netsec"

static uint64_t netsec_now(void) {
    return (uint64_t)time(NULL);
}

static int tls_version_rank(eai_tls_version_t v) {
    switch (v) {
        case EAI_TLS_1_2:
        case EAI_DTLS_1_2: return 1;
        case EAI_TLS_1_3:  return 2;
        default:           return -1;
    }
}

static const char *tls_version_str(eai_tls_version_t v) {
    switch (v) {
        case EAI_TLS_1_2:  return "TLS 1.2";
        case EAI_TLS_1_3:  return "TLS 1.3";
        case EAI_DTLS_1_2: return "DTLS 1.2";
        default:           return "UNKNOWN";
    }
}

/* The context is caller-allocated, so cert_count/session_count are inputs at this
 * boundary, not invariants this module can assume. A context that was never passed
 * through eai_fw_netsec_init() (or was corrupted afterwards) can carry counts beyond
 * the array capacities, which would make the lookup loops below index past certs[] /
 * sessions[] before any capacity check runs. Validate the counts, do not clamp them:
 * a count that large means the whole context is untrustworthy. */
static bool netsec_counts_valid(const eai_fw_network_security_t *ns) {
    return ns->cert_count >= 0 && ns->cert_count <= EAI_NETSEC_MAX_CERTS &&
           ns->session_count >= 0 && ns->session_count <= EAI_NETSEC_MAX_SESSIONS;
}

static char fold_ascii_upper(char ch) {
    return (ch >= 'a' && ch <= 'z') ? (char)(ch - ('a' - 'A')) : ch;
}

static bool cn_equals_ci(const char *a, const char *b) {
    size_t i = 0;
    for (; a[i] != '\0' && b[i] != '\0'; i++) {
        if (fold_ascii_upper(a[i]) != fold_ascii_upper(b[i])) {
            return false;
        }
    }
    return a[i] == '\0' && b[i] == '\0';
}

static int find_cert_index(const eai_fw_network_security_t *ns, const char *cn) {
    for (int i = 0; i < ns->cert_count; i++) {
        if (cn_equals_ci(ns->certs[i].common_name, cn)) {
            return i;
        }
    }
    return -1;
}

static int find_active_session_index(const eai_fw_network_security_t *ns, const char *endpoint) {
    for (int i = 0; i < ns->session_count; i++) {
        if (ns->sessions[i].active && cn_equals_ci(ns->sessions[i].endpoint, endpoint)) {
            return i;
        }
    }
    return -1;
}

eai_status_t eai_fw_netsec_init(eai_fw_network_security_t *ns, const eai_netsec_config_t *cfg) {
    if (!ns) return EAI_ERR_INVALID;
    memset(ns, 0, sizeof(*ns));
    if (cfg && tls_version_rank(cfg->min_tls_version) < 0) return EAI_ERR_INVALID;

    if (cfg) {
        ns->config = *cfg;
    } else {
        ns->config.min_tls_version = EAI_TLS_1_2;
        ns->config.require_mtls = false;
        ns->config.enable_cert_pinning = true;
        ns->config.key_rotation_interval_hours = 720;
        ns->config.session_timeout_ms = 30000;
    }

    ns->last_key_rotation = netsec_now();
    ns->next_key_rotation = ns->last_key_rotation +
                            (uint64_t)ns->config.key_rotation_interval_hours * 3600;
    ns->initialized = true;

    EAI_LOG_INFO(MOD, "network security initialized (%s+, mTLS=%s)",
                 tls_version_str(ns->config.min_tls_version),
                 ns->config.require_mtls ? "required" : "optional");
    return EAI_OK;
}

static bool is_fp_separator(char ch) {
    return ch == ':' || ch == '-' || ch == ' ' || ch == '\t';
}

static bool fingerprints_match(const char *a, const char *b) {
    size_t ia = 0, ib = 0;
    for (;;) {
        while (a[ia] != '\0' && is_fp_separator(a[ia])) ia++;
        while (b[ib] != '\0' && is_fp_separator(b[ib])) ib++;
        if (a[ia] == '\0' || b[ib] == '\0') {
            return a[ia] == '\0' && b[ib] == '\0';
        }
        if (fold_ascii_upper(a[ia]) != fold_ascii_upper(b[ib])) {
            return false;
        }
        ia++;
        ib++;
    }
}

static eai_status_t validate_cert_args(const eai_fw_network_security_t *ns,
                                       const char *cn, const char *fingerprint,
                                       uint64_t not_before, uint64_t not_after,
                                       size_t *cn_len_out, size_t *fp_len_out) {
    if (!ns || !cn || !fingerprint) return EAI_ERR_INVALID;
    if (!netsec_counts_valid(ns)) return EAI_ERR_INVALID;
    if (cn[0] == '\0' || fingerprint[0] == '\0') return EAI_ERR_INVALID;

    size_t cn_len = strlen(cn);
    size_t fp_len = strlen(fingerprint);
    if (cn_len >= EAI_NETSEC_CERT_CN_MAX || fp_len >= EAI_NETSEC_HASH_MAX) {
        return EAI_ERR_INVALID;
    }
    bool has_token_char = false;
    for (size_t i = 0; i < fp_len; i++) {
        if (!is_fp_separator(fingerprint[i])) {
            has_token_char = true;
            break;
        }
    }
    if (!has_token_char) return EAI_ERR_INVALID;
    if (not_before > not_after) return EAI_ERR_INVALID;

    *cn_len_out = cn_len;
    *fp_len_out = fp_len;
    return EAI_OK;
}

static void populate_cert(eai_certificate_t *c,
                          const char *cn, size_t cn_len,
                          const char *fingerprint, size_t fp_len,
                          uint64_t not_before, uint64_t not_after,
                          bool is_ca) {
    /* Snapshot inputs before zeroing `c` in case a caller aliases c->common_name
     * or c->fingerprint when replacing a certificate in place. */
    char cn_copy[EAI_NETSEC_CERT_CN_MAX];
    char fp_copy[EAI_NETSEC_HASH_MAX];
    memcpy(cn_copy, cn, cn_len + 1);
    memcpy(fp_copy, fingerprint, fp_len + 1);

    memset(c, 0, sizeof(*c));
    memcpy(c->common_name, cn_copy, cn_len + 1);
    memcpy(c->fingerprint, fp_copy, fp_len + 1);
    c->not_before = not_before;
    c->not_after = not_after;
    c->is_ca = is_ca;
    c->pinned = false;

    uint64_t now = netsec_now();
    if (now < not_before) {
        c->status = EAI_CERT_NOT_YET_VALID;
    } else if (now > not_after) {
        c->status = EAI_CERT_EXPIRED;
    } else {
        c->status = EAI_CERT_VALID;
    }
}

eai_status_t eai_fw_netsec_add_cert(eai_fw_network_security_t *ns,
                                     const char *cn, const char *fingerprint,
                                     uint64_t not_before, uint64_t not_after,
                                     bool is_ca) {
    size_t cn_len = 0, fp_len = 0;
    eai_status_t st = validate_cert_args(ns, cn, fingerprint,
                                         not_before, not_after,
                                         &cn_len, &fp_len);
    if (st != EAI_OK) return st;
    if (find_cert_index(ns, cn) >= 0) return EAI_ERR_INVALID;
    if (ns->cert_count >= EAI_NETSEC_MAX_CERTS) return EAI_ERR_NOMEM;

    populate_cert(&ns->certs[ns->cert_count], cn, cn_len, fingerprint, fp_len,
                  not_before, not_after, is_ca);
    ns->cert_count++;
    EAI_LOG_INFO(MOD, "added certificate: %s (CA=%s)", cn, is_ca ? "yes" : "no");
    return EAI_OK;
}

eai_status_t eai_fw_netsec_replace_cert(eai_fw_network_security_t *ns,
                                          const char *cn, const char *fingerprint,
                                          uint64_t not_before, uint64_t not_after,
                                          bool is_ca) {
    size_t cn_len = 0, fp_len = 0;
    eai_status_t st = validate_cert_args(ns, cn, fingerprint,
                                         not_before, not_after,
                                         &cn_len, &fp_len);
    if (st != EAI_OK) return st;

    int idx = find_cert_index(ns, cn);
    if (idx < 0) return EAI_ERR_NOT_FOUND;

    if (ns->certs[idx].status == EAI_CERT_REVOKED &&
        fingerprints_match(ns->certs[idx].fingerprint, fingerprint)) {
        EAI_LOG_ERROR(MOD, "refusing to reinstate revoked certificate %s with identical fingerprint",
                      cn);
        return EAI_ERR_PERMISSION;
    }

    populate_cert(&ns->certs[idx], cn, cn_len, fingerprint, fp_len,
                  not_before, not_after, is_ca);
    EAI_LOG_INFO(MOD, "replaced certificate: %s (CA=%s)",
                 ns->certs[idx].common_name, is_ca ? "yes" : "no");
    return EAI_OK;
}

eai_status_t eai_fw_netsec_pin_cert(eai_fw_network_security_t *ns, const char *cn) {
    if (!ns || !cn) return EAI_ERR_INVALID;
    if (!netsec_counts_valid(ns)) return EAI_ERR_INVALID;

    int idx = find_cert_index(ns, cn);
    if (idx < 0) return EAI_ERR_NOT_FOUND;

    ns->certs[idx].pinned = true;
    EAI_LOG_INFO(MOD, "pinned certificate: %s", ns->certs[idx].common_name);
    return EAI_OK;
}

eai_status_t eai_fw_netsec_revoke_cert(eai_fw_network_security_t *ns, const char *cn) {
    if (!ns || !cn) return EAI_ERR_INVALID;
    if (!netsec_counts_valid(ns)) return EAI_ERR_INVALID;

    int idx = find_cert_index(ns, cn);
    if (idx < 0) return EAI_ERR_NOT_FOUND;

    ns->certs[idx].status = EAI_CERT_REVOKED;
    EAI_LOG_WARN(MOD, "revoked certificate: %s", ns->certs[idx].common_name);
    return EAI_OK;
}

/* Validity check of certs[idx], which the caller has already looked up. */
static eai_status_t check_cert_at(eai_fw_network_security_t *ns, int idx) {
    uint64_t now = netsec_now();
    eai_certificate_t *c = &ns->certs[idx];

    if (c->status == EAI_CERT_REVOKED) return EAI_ERR_PERMISSION;
    if (now < c->not_before) { c->status = EAI_CERT_NOT_YET_VALID; return EAI_ERR_INVALID; }
    if (now > c->not_after)  { c->status = EAI_CERT_EXPIRED; return EAI_ERR_TIMEOUT; }

    c->status = EAI_CERT_VALID;
    return EAI_OK;
}

eai_status_t eai_fw_netsec_check_cert(eai_fw_network_security_t *ns, const char *cn) {
    if (!ns || !cn) return EAI_ERR_INVALID;
    if (!netsec_counts_valid(ns)) return EAI_ERR_INVALID;

    int idx = find_cert_index(ns, cn);
    if (idx < 0) return EAI_ERR_NOT_FOUND;

    return check_cert_at(ns, idx);
}

eai_status_t eai_fw_netsec_open_session(eai_fw_network_security_t *ns,
                                         const char *endpoint, eai_tls_version_t version,
                                         bool mtls) {
    if (!ns || !endpoint || endpoint[0] == '\0') return EAI_ERR_INVALID;
    if (!netsec_counts_valid(ns)) return EAI_ERR_INVALID;
    size_t elen = strlen(endpoint);
    if (elen >= EAI_NETSEC_CERT_CN_MAX) return EAI_ERR_INVALID;

    int vrank = tls_version_rank(version);
    int mrank = tls_version_rank(ns->config.min_tls_version);
    if (vrank < 0 || mrank < 0) return EAI_ERR_INVALID;

    if (vrank < mrank) {
        EAI_LOG_ERROR(MOD, "TLS version %s below minimum %s for endpoint %s",
                      tls_version_str(version),
                      tls_version_str(ns->config.min_tls_version),
                      endpoint);
        return EAI_ERR_PERMISSION;
    }

    if (ns->config.require_mtls && !mtls) {
        EAI_LOG_ERROR(MOD, "mTLS required but not provided for %s", endpoint);
        return EAI_ERR_PERMISSION;
    }

    int cert_idx = find_cert_index(ns, endpoint);
    if (cert_idx >= 0) {
        eai_status_t cst = check_cert_at(ns, cert_idx);
        if (cst != EAI_OK) {
            EAI_LOG_ERROR(MOD, "certificate rejected for %s (status=%d)",
                          endpoint, (int)ns->certs[cert_idx].status);
            return EAI_ERR_PERMISSION;
        }
        if (ns->config.enable_cert_pinning && !ns->certs[cert_idx].pinned) {
            EAI_LOG_ERROR(MOD, "certificate pinning required but %s is not pinned", endpoint);
            return EAI_ERR_PERMISSION;
        }
    } else if (ns->config.enable_cert_pinning) {
        EAI_LOG_ERROR(MOD, "certificate pinning enabled and no certificate registered for %s",
                      endpoint);
        return EAI_ERR_PERMISSION;
    }

    char ep_copy[EAI_NETSEC_CERT_CN_MAX];
    memcpy(ep_copy, endpoint, elen + 1);

    /* Refresh an existing active session for this endpoint instead of consuming another slot. */
    int active_idx = find_active_session_index(ns, ep_copy);
    if (active_idx >= 0) {
        eai_net_session_t *existing = &ns->sessions[active_idx];
        existing->tls_version = version;
        existing->mutual_tls = mtls;
        existing->last_activity_ts = netsec_now();
        EAI_LOG_INFO(MOD, "refreshed active session to %s (%s, mTLS=%s)",
                     existing->endpoint, tls_version_str(version), mtls ? "yes" : "no");
        return EAI_OK;
    }

    int slot = -1;
    for (int i = 0; i < ns->session_count; i++) {
        if (!ns->sessions[i].active) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        if (ns->session_count >= EAI_NETSEC_MAX_SESSIONS) return EAI_ERR_NOMEM;
        slot = ns->session_count++;
    }

    eai_net_session_t *s = &ns->sessions[slot];
    memset(s, 0, sizeof(*s));
    memcpy(s->endpoint, ep_copy, elen + 1);
    s->tls_version = version;
    s->mutual_tls = mtls;
    s->active = true;
    s->established_ts = netsec_now();
    s->last_activity_ts = s->established_ts;

    EAI_LOG_INFO(MOD, "opened session to %s (%s, mTLS=%s)",
                 ep_copy, tls_version_str(version), mtls ? "yes" : "no");
    return EAI_OK;
}

eai_status_t eai_fw_netsec_close_session(eai_fw_network_security_t *ns, const char *endpoint) {
    if (!ns || !endpoint) return EAI_ERR_INVALID;
    if (!netsec_counts_valid(ns)) return EAI_ERR_INVALID;

    int idx = find_active_session_index(ns, endpoint);
    if (idx < 0) return EAI_ERR_NOT_FOUND;

    ns->sessions[idx].active = false;
    EAI_LOG_INFO(MOD, "closed session to %s", ns->sessions[idx].endpoint);
    return EAI_OK;
}

eai_status_t eai_fw_netsec_rotate_keys(eai_fw_network_security_t *ns) {
    if (!ns) return EAI_ERR_INVALID;

    ns->last_key_rotation = netsec_now();
    ns->next_key_rotation = ns->last_key_rotation +
                            (uint64_t)ns->config.key_rotation_interval_hours * 3600;

    EAI_LOG_INFO(MOD, "key rotation completed, next rotation in %u hours",
                 ns->config.key_rotation_interval_hours);
    return EAI_OK;
}

bool eai_fw_netsec_key_rotation_due(const eai_fw_network_security_t *ns) {
    if (!ns) return false;
    return netsec_now() >= ns->next_key_rotation;
}

int eai_fw_netsec_expiring_certs(const eai_fw_network_security_t *ns, uint32_t days) {
    if (!ns || !netsec_counts_valid(ns)) return 0;

    uint64_t now = netsec_now();
    uint64_t delta = (uint64_t)days * 86400ULL;
    uint64_t threshold = (delta > UINT64_MAX - now) ? UINT64_MAX : now + delta;
    int count = 0;
    for (int i = 0; i < ns->cert_count; i++) {
        const eai_certificate_t *c = &ns->certs[i];
        if (c->status != EAI_CERT_REVOKED &&
            now >= c->not_before && now <= c->not_after &&
            c->not_after <= threshold) {
            count++;
        }
    }
    return count;
}

int eai_fw_netsec_expired_certs(const eai_fw_network_security_t *ns) {
    if (!ns || !netsec_counts_valid(ns)) return 0;

    uint64_t now = netsec_now();
    int count = 0;
    for (int i = 0; i < ns->cert_count; i++) {
        const eai_certificate_t *c = &ns->certs[i];
        if (c->status != EAI_CERT_REVOKED &&
            (c->status == EAI_CERT_EXPIRED || now > c->not_after)) {
            count++;
        }
    }
    return count;
}

void eai_fw_netsec_report(const eai_fw_network_security_t *ns) {
    if (!ns) return;
    if (!netsec_counts_valid(ns)) {
        EAI_LOG_ERROR(MOD, "refusing to report on a context with out-of-range counts (certs=%d, sessions=%d)",
                      ns->cert_count, ns->session_count);
        return;
    }

    printf("\n=== Network Security Report ===\n");
    printf("Min TLS: %s | mTLS: %s | Cert pinning: %s\n",
           tls_version_str(ns->config.min_tls_version),
           ns->config.require_mtls ? "required" : "optional",
           ns->config.enable_cert_pinning ? "enabled" : "disabled");
    printf("Key rotation due: %s\n",
           eai_fw_netsec_key_rotation_due(ns) ? "YES" : "no");

    printf("\nCertificates (%d | expiring<=30d: %d | expired: %d):\n",
           ns->cert_count,
           eai_fw_netsec_expiring_certs(ns, 30),
           eai_fw_netsec_expired_certs(ns));
    for (int i = 0; i < ns->cert_count; i++) {
        const eai_certificate_t *c = &ns->certs[i];
        const char *st;
        switch (c->status) {
            case EAI_CERT_VALID:         st = "VALID";         break;
            case EAI_CERT_EXPIRED:       st = "EXPIRED";       break;
            case EAI_CERT_REVOKED:       st = "REVOKED";       break;
            case EAI_CERT_NOT_YET_VALID: st = "NOT_YET_VALID"; break;
            default:                     st = "UNKNOWN";        break;
        }
        printf("  %-32s %-15s CA=%s pinned=%s\n",
               c->common_name, st, c->is_ca ? "yes" : "no", c->pinned ? "yes" : "no");
    }

    int active_sessions = 0;
    for (int i = 0; i < ns->session_count; i++) {
        if (ns->sessions[i].active) active_sessions++;
    }
    printf("\nActive sessions: %d / %d\n", active_sessions, ns->session_count);
}
