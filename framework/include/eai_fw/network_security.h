// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_FW_NETWORK_SECURITY_H
#define EAI_FW_NETWORK_SECURITY_H

#include "eai/types.h"

#define EAI_NETSEC_MAX_CERTS     16
#define EAI_NETSEC_MAX_SESSIONS  32
#define EAI_NETSEC_CERT_CN_MAX   128
#define EAI_NETSEC_HASH_MAX      72

typedef enum {
    EAI_TLS_1_2,
    EAI_TLS_1_3,
    EAI_DTLS_1_2,
} eai_tls_version_t;

typedef enum {
    EAI_CERT_VALID,
    EAI_CERT_EXPIRED,
    EAI_CERT_REVOKED,
    EAI_CERT_NOT_YET_VALID,
    EAI_CERT_UNKNOWN,
} eai_cert_status_t;

typedef struct {
    char              common_name[EAI_NETSEC_CERT_CN_MAX];
    char              fingerprint[EAI_NETSEC_HASH_MAX];
    eai_cert_status_t status;
    uint64_t          not_before;
    uint64_t          not_after;
    bool              pinned;
    bool              is_ca;
} eai_certificate_t;

typedef struct {
    char              endpoint[EAI_NETSEC_CERT_CN_MAX];
    eai_tls_version_t tls_version;
    bool              mutual_tls;
    bool              active;
    uint64_t          established_ts;
    uint64_t          last_activity_ts;
    uint32_t          bytes_sent;
    uint32_t          bytes_received;
} eai_net_session_t;

typedef struct {
    eai_tls_version_t min_tls_version;
    bool              require_mtls;
    bool              enable_cert_pinning;
    uint32_t          key_rotation_interval_hours;
    uint32_t          session_timeout_ms;
} eai_netsec_config_t;

typedef struct {
    eai_netsec_config_t config;
    eai_certificate_t   certs[EAI_NETSEC_MAX_CERTS];
    int                 cert_count;
    eai_net_session_t   sessions[EAI_NETSEC_MAX_SESSIONS];
    int                 session_count;
    uint64_t            last_key_rotation;
    uint64_t            next_key_rotation;
    bool                initialized;
} eai_fw_network_security_t;

/*
 * All examples below are excerpts from one program that was compiled and run
 * against this implementation (tools note: gcc -std=gnu11 -Wall -Wextra
 * -Iframework/include -Icommon/include h.c framework/src/network_security.c
 * common/src/log.c). The quoted return values are that run's actual output, with
 * `now = 1796000000` and a context configured min_tls_version = EAI_TLS_1_3,
 * require_mtls = false, enable_cert_pinning = true. Status codes referenced:
 * EAI_OK = 0, EAI_ERR_INVALID = 2, EAI_ERR_NOT_FOUND = 3, EAI_ERR_PERMISSION = 6.
 *
 *   eai_netsec_config_t cfg = { .min_tls_version = EAI_TLS_1_3, .require_mtls = false,
 *                               .enable_cert_pinning = true,
 *                               .key_rotation_interval_hours = 720,
 *                               .session_timeout_ms = 30000 };
 *   eai_fw_network_security_t ns;
 *   eai_fw_netsec_init(&ns, &cfg);                                            // 0
 *
 * THREADING: this module performs no synchronisation of its own. A context must be
 * confined to a single thread, or externally serialised by its owner, for every
 * function declared here.
 */

/* Initialize a network security context in place.
 *
 * Zeroes the context, applies `cfg` (or the built-in defaults when `cfg` is NULL:
 * TLS 1.2 floor, mTLS optional, cert pinning enabled, 720 h rotation, 30 s session
 * timeout) and arms the key-rotation clock. Re-initializing an existing context is
 * allowed and discards all certificates and sessions.
 * Note: min_tls_version enforces protocol version rank (1.2 vs 1.3) only; transport
 * family (TLS vs DTLS) is not policed.
 *
 * @param ns   Context to initialize. Must not be NULL.
 * @param cfg  Configuration to copy, or NULL for defaults.
 * @return EAI_OK on success;
 *         EAI_ERR_INVALID if `ns` is NULL or `cfg->min_tls_version` is not a
 *         recognised version.
 *
 * Example:
 *   eai_fw_netsec_init(&ns, &cfg);                                            // 0
 *   eai_netsec_config_t bad = cfg; bad.min_tls_version = (eai_tls_version_t)99;
 *   eai_fw_netsec_init(&ns, &bad);                                            // 2
 *   eai_fw_netsec_init(&ns, &cfg);                                            // 0 (re-init)
 */
eai_status_t eai_fw_netsec_init(eai_fw_network_security_t *ns, const eai_netsec_config_t *cfg);

/* Register a certificate under its common name.
 *
 * The CN is the lookup key for every other call in this API and must be unique;
 * matching is exact and case-sensitive. The initial status is derived from the
 * validity window against the current time. A newly added certificate is NOT
 * pinned; see eai_fw_netsec_pin_cert().
 *
 * @param ns           Initialized context. Must not be NULL.
 * @param cn           Common name, non-empty, < EAI_NETSEC_CERT_CN_MAX chars.
 *                     Matched ASCII case-insensitively (RFC 4343).
 * @param fingerprint  Fingerprint, non-empty, < EAI_NETSEC_HASH_MAX chars.
 * @param not_before   Start of validity (Unix seconds), <= not_after.
 * @param not_after    End of validity (Unix seconds).
 * @param is_ca        True to record the certificate as a CA.
 * @return EAI_OK on success;
 *         EAI_ERR_INVALID for a NULL/empty/oversized argument, an inverted window
 *         (not_before > not_after), a duplicate CN, or a context whose counts are
 *         out of range;
 *         EAI_ERR_NOMEM when EAI_NETSEC_MAX_CERTS certificates are already held.
 *
 * Example:
 *   eai_fw_netsec_add_cert(&ns, "api.example.com", "AB:CD",
 *                          now - 86400, now + 86400*20, false);               // 0
 *   eai_fw_netsec_add_cert(&ns, "api.example.com", "EF:01", now, now+86400, false); // 2 (dup CN)
 *   eai_fw_netsec_add_cert(&ns, "bad.example.com", "EF:01", now+86400, now, false); // 2 (inverted)
 */
eai_status_t eai_fw_netsec_add_cert(eai_fw_network_security_t *ns,
                                     const char *cn, const char *fingerprint,
                                     uint64_t not_before, uint64_t not_after,
                                     bool is_ca);

/* Replace an existing registered certificate in place (same slot index).
 *
 * Updates the fingerprint, validity window and CA flag for `cn`, recomputes
 * `status` against the current time, and clears `pinned` so rotated key material
 * must be re-pinned deliberately via eai_fw_netsec_pin_cert(). A revoked
 * certificate (`EAI_CERT_REVOKED`) cannot be re-activated with an equivalent
 * `fingerprint` (returns EAI_ERR_PERMISSION; comparisons fold ASCII case and
 * ignore `:`, `-`, and whitespace so variants such as `ab:cd:ef` and `ABCDEF`
 * still match); rotating it requires a different fingerprint. Existing open
 * sessions are not disturbed or re-validated; the replacement takes effect on
 * subsequent eai_fw_netsec_check_cert() and eai_fw_netsec_open_session() calls.
 *
 * @param ns           Initialized context. Must not be NULL.
 * @param cn           Common name of an existing certificate, non-empty,
 *                     < EAI_NETSEC_CERT_CN_MAX chars (matched ASCII case-insensitively).
 * @param fingerprint  New fingerprint, non-empty, < EAI_NETSEC_HASH_MAX chars.
 * @param not_before   Start of validity (Unix seconds), <= not_after.
 * @param not_after    End of validity (Unix seconds).
 * @param is_ca        True to record the replacement certificate as a CA.
 * @return EAI_OK on success;
 *         EAI_ERR_INVALID for a NULL/empty/oversized argument, an inverted window
 *         (not_before > not_after), or a context whose counts are out of range;
 *         EAI_ERR_NOT_FOUND if no certificate carries `cn`;
 *         EAI_ERR_PERMISSION if the stored certificate for `cn` is revoked and
 *         `fingerprint` matches the revoked fingerprint.
 *
 * Example:
 *   eai_fw_netsec_replace_cert(&ns, "api.example.com", "EF:01",
 *                              now - 60, now + 86400*30, false);              // 0
 *   eai_fw_netsec_replace_cert(&ns, "missing.example.com", "EF:01",
 *                              now, now + 86400, false);                      // 3
 */
eai_status_t eai_fw_netsec_replace_cert(eai_fw_network_security_t *ns,
                                          const char *cn, const char *fingerprint,
                                          uint64_t not_before, uint64_t not_after,
                                          bool is_ca);

/* Mark a registered certificate as pinned.
 *
 * When config.enable_cert_pinning is set, eai_fw_netsec_open_session() refuses any
 * endpoint whose certificate is not pinned.
 *
 * @param ns  Initialized context. Must not be NULL.
 * @param cn  Common name of a registered certificate. Must not be NULL.
 * @return EAI_OK on success;
 *         EAI_ERR_INVALID for NULL arguments or out-of-range context counts;
 *         EAI_ERR_NOT_FOUND if no certificate carries that CN.
 *
 * Example:
 *   eai_fw_netsec_pin_cert(&ns, "api.example.com");                           // 0
 */
eai_status_t eai_fw_netsec_pin_cert(eai_fw_network_security_t *ns, const char *cn);

/* Mark a registered certificate as revoked.
 *
 * Revocation binds to the normalized fingerprint token (ASCII case-folded with
 * `:`, `-`, and whitespace ignored) under the ASCII case-insensitive subject CN
 * (RFC 4343): a revoked CN cannot be re-registered under another casing
 * (eai_fw_netsec_add_cert() returns EAI_ERR_INVALID), check/open reject every
 * casing with EAI_ERR_PERMISSION, and eai_fw_netsec_replace_cert() may rotate it
 * only with a different fingerprint (which clears `pinned`, so the caller must
 * re-pin explicitly); attempting to replace it with an equivalent fingerprint is
 * refused with EAI_ERR_PERMISSION. Existing sessions are not torn down; the
 * revocation takes effect on the next check or open.
 *
 * @param ns  Initialized context. Must not be NULL.
 * @param cn  Common name of a registered certificate. Must not be NULL.
 * @return EAI_OK on success;
 *         EAI_ERR_INVALID for NULL arguments or out-of-range context counts;
 *         EAI_ERR_NOT_FOUND if no certificate carries that CN.
 *
 * Example:
 *   eai_fw_netsec_revoke_cert(&ns, "api.example.com");                        // 0
 *   eai_fw_netsec_check_cert(&ns, "api.example.com");                         // 6
 */
eai_status_t eai_fw_netsec_revoke_cert(eai_fw_network_security_t *ns, const char *cn);

/* Evaluate the locally recorded status of a registered certificate.
 *
 * Re-evaluates the validity window against the current time and updates the stored
 * status as a side effect. This checks local bookkeeping only: no peer certificate
 * is presented to this API and the fingerprint is not compared against peer material.
 *
 * @param ns  Initialized context. Must not be NULL.
 * @param cn  Common name of a registered certificate. Must not be NULL.
 * @return EAI_OK if currently valid;
 *         EAI_ERR_PERMISSION if revoked;
 *         EAI_ERR_TIMEOUT if expired;
 *         EAI_ERR_INVALID if not yet valid, for NULL arguments, or for
 *         out-of-range context counts;
 *         EAI_ERR_NOT_FOUND if no certificate carries that CN.
 *
 * Example:
 *   eai_fw_netsec_check_cert(&ns, "api.example.com");                         // 0
 *   eai_fw_netsec_check_cert(&ns, "nope.example.com");                        // 3
 */
eai_status_t eai_fw_netsec_check_cert(eai_fw_network_security_t *ns, const char *cn);

/* Open (or refresh) a session to an endpoint.
 *
 * Enforces, in order: the configured version floor, the mTLS requirement, and the
 * locally recorded certificate status and pinning state for `endpoint`. All
 * certificate trust/validity failures are mapped onto EAI_ERR_PERMISSION here;
 * direct callers of eai_fw_netsec_check_cert() still receive the finer-grained code.
 * An already-active session for the same endpoint (matched on the same ASCII
 * case-insensitive RFC 4343 canonical form as certificate CNs) is refreshed in
 * place rather than consuming a second slot, and closed slots are reused before
 * new ones are taken.
 * NOTE: no peer certificate is presented to this API; enable_cert_pinning gates on
 * local registration and pinned == true only, and fingerprint is not compared
 * against peer material. Status per section 28: Experimental.
 *
 * @param ns        Initialized context. Must not be NULL.
 * @param endpoint  Endpoint name, non-empty, < EAI_NETSEC_CERT_CN_MAX chars. Matched
 *                  ASCII case-insensitively (RFC 4343) against both certificate
 *                  CNs and active session endpoints.
 * @param version   Negotiated TLS/DTLS version for this session.
 * @param mtls      True if mutual TLS was performed.
 * @return EAI_OK on success;
 *         EAI_ERR_INVALID for a NULL/empty/oversized endpoint, an unrecognised
 *         `version`, or out-of-range context counts;
 *         EAI_ERR_PERMISSION if `version` ranks below the configured floor, mTLS is
 *         required but absent, the certificate is not usable, or pinning is enabled
 *         and the endpoint is unregistered or unpinned;
 *         EAI_ERR_NOMEM when EAI_NETSEC_MAX_SESSIONS slots are all active.
 *
 * Example (pinning enabled, TLS 1.3 floor):
 *   eai_fw_netsec_open_session(&ns, "api.example.com", EAI_TLS_1_3, false);   // 6 (not pinned)
 *   eai_fw_netsec_pin_cert(&ns, "api.example.com");                           // 0
 *   eai_fw_netsec_open_session(&ns, "api.example.com", EAI_TLS_1_3, false);   // 0, session_count 1
 *   eai_fw_netsec_open_session(&ns, "api.example.com", EAI_TLS_1_3, false);   // 0, session_count 1 (refresh)
 *   eai_fw_netsec_open_session(&ns, "api.example.com", EAI_TLS_1_2, false);   // 6 (below floor)
 */
eai_status_t eai_fw_netsec_open_session(eai_fw_network_security_t *ns,
                                         const char *endpoint, eai_tls_version_t version,
                                         bool mtls);

/* Close the active session for an endpoint, freeing its slot for reuse.
 *
 * Endpoints are matched ASCII case-insensitively (RFC 4343) using the same
 * canonical form as certificate CNs and open_session(), so a session opened
 * under one casing can be torn down under any casing.
 *
 * @param ns        Initialized context. Must not be NULL.
 * @param endpoint  Endpoint name. Must not be NULL.
 * @return EAI_OK on success;
 *         EAI_ERR_INVALID for NULL arguments or out-of-range context counts;
 *         EAI_ERR_NOT_FOUND if no ACTIVE session matches that endpoint.
 *
 * Example:
 *   eai_fw_netsec_close_session(&ns, "api.example.com");                      // 0
 *   eai_fw_netsec_close_session(&ns, "api.example.com");                      // 3
 */
eai_status_t eai_fw_netsec_close_session(eai_fw_network_security_t *ns, const char *endpoint);

/* Record a completed key rotation and re-arm the rotation clock.
 *
 * Bookkeeping only: this function rotates no key material itself.
 *
 * @param ns  Initialized context. Must not be NULL.
 * @return EAI_OK on success; EAI_ERR_INVALID if `ns` is NULL.
 *
 * Example:
 *   eai_fw_netsec_rotate_keys(&ns);                                           // 0
 */
eai_status_t eai_fw_netsec_rotate_keys(eai_fw_network_security_t *ns);

/* Report whether the key-rotation interval has elapsed.
 *
 * @param ns  Context to inspect. May be NULL.
 * @return true if now >= next_key_rotation; false otherwise, and false for NULL.
 *
 * Example (720 h after the last rotation):
 *   eai_fw_netsec_key_rotation_due(&ns);                                      // false
 */
bool         eai_fw_netsec_key_rotation_due(const eai_fw_network_security_t *ns);

/* Count currently valid certificates that lapse within `days`.
 *
 * Counts only certificates that are non-revoked AND currently inside
 * [not_before, not_after]; a certificate that has already lapsed is reported by
 * eai_fw_netsec_expired_certs() instead. The threshold saturates rather than
 * overflowing for very large `days`.
 *
 * @param ns    Context to inspect. May be NULL.
 * @param days  Look-ahead window in days.
 * @return The count; 0 for a NULL context or one whose counts are out of range.
 *
 * Example (one certificate expiring in 20 days):
 *   eai_fw_netsec_expiring_certs(&ns, 30);                                    // 1
 *   eai_fw_netsec_expiring_certs(&ns, 7);                                     // 0
 */
int          eai_fw_netsec_expiring_certs(const eai_fw_network_security_t *ns, uint32_t days);

/* Count non-revoked certificates that have already lapsed.
 *
 * A certificate counts as lapsed when not_after is in the past or its recorded
 * status is already EAI_CERT_EXPIRED.
 *
 * @param ns  Context to inspect. May be NULL.
 * @return The count; 0 for a NULL context or one whose counts are out of range.
 *
 * Example (one certificate valid for another 20 days):
 *   eai_fw_netsec_expired_certs(&ns);                                         // 0
 */
int          eai_fw_netsec_expired_certs(const eai_fw_network_security_t *ns);

/* Print a human-readable summary of configuration, certificates and sessions.
 *
 * Diagnostics only; the format is not a stable interface. Refuses to walk a context
 * whose counts are out of range, logging an error instead.
 *
 * @param ns  Context to inspect. May be NULL (no output).
 * @return Nothing.
 *
 * Example:
 *   eai_fw_netsec_report(&ns);   // prints "=== Network Security Report ===" and the tables
 */
void         eai_fw_netsec_report(const eai_fw_network_security_t *ns);

#endif /* EAI_FW_NETWORK_SECURITY_H */
