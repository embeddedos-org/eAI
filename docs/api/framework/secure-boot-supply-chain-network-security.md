# Framework trust chain: secure boot, supply chain and network security

The EAI-Framework ships three small bookkeeping modules that model the trust chain of an edge AI device: a boot-chain and attestation record (`secure_boot`), a software bill of materials with vendor trust and vulnerability flags (`supply_chain`), and a TLS policy, certificate and session registry (`network_security`). All three operate only on caller-allocated, fixed-size structs in memory. None of them reads firmware from flash, verifies a signature, parses an X.509 certificate or performs a TLS handshake. `secure_boot.c` is explicitly a development stub: it hashes the component *name string* with SHA-256 instead of the component binary, and prints a compiler warning unless `EAI_SECBOOT_REAL` is defined. Treat these modules as policy and state tracking that a real crypto/TLS stack must feed, not as security controls in themselves.

## Source files

- `framework/include/eai_fw/secure_boot.h`, `framework/src/secure_boot.c`
- `framework/include/eai_fw/supply_chain.h`, `framework/src/supply_chain.c`
- `framework/include/eai_fw/network_security.h`, `framework/src/network_security.c`
- `framework/include/eai_fw/eai_framework.h` (umbrella header; includes all three)
- `framework/CMakeLists.txt` (all three are compiled into the `eai_framework` static library)
- Tests: `tests/test_framework.c` (`test_netsec_*` cases only; there are no tests for `secure_boot` or `supply_chain`)

## Common conventions

- Every function returns `eai_status_t` from `common/include/eai/types.h` unless noted. Values used here: `EAI_OK` (0), `EAI_ERR_NOMEM` (1), `EAI_ERR_INVALID` (2), `EAI_ERR_NOT_FOUND` (3), `EAI_ERR_TIMEOUT` (5), `EAI_ERR_PERMISSION` (6).
- Contexts are plain structs the caller owns (stack, static or heap). There is no heap allocation, no `deinit`, and nothing to free.
- No module takes a lock. Confine each context to one thread or serialise access externally. `network_security.h` states this explicitly; the other two have no locking either.
- Timestamps come from `time(NULL)` (Unix seconds).
- Diagnostics go through `EAI_LOG_*` (module tags `secboot`, `supply-chain`, `netsec`); the `*_report()` functions print to `stdout` with `printf` and their format is not a stable interface.

---

## 1. Secure boot (`eai_fw/secure_boot.h`) - development stub

### Status and the `EAI_SECBOOT_REAL` macro

`secure_boot.c` opens with a "DEVELOPMENT-STUB WARNING" block. What is real and what is not:

| Part | State |
|------|-------|
| SHA-256 (FIPS 180-4) | Real, internal `static` implementation; not exported. |
| Input to the hash | The `component_name` string, **not** firmware bytes. |
| Signature verification | Not implemented. Trusted keys are stored but never used by verification. |
| Runtime integrity check | Copies `chain_verified`; does not re-measure anything. |
| Attestation report | Copies the computed hashes into a struct; not signed, not nonce-bound. |

Unless `EAI_SECBOOT_REAL` is defined to a non-zero value, compiling `secure_boot.c` emits `#warning "eAI secure_boot.c is the DEVELOPMENT STUB. ..."` on GCC/Clang, or `#pragma message(...)` on MSVC. Defining `EAI_SECBOOT_REAL=1` **only removes that warning**; it does not change any code path. The comment in the file lists what a real port must do first: hash the actual stage image in `eai_fw_secboot_verify_chain`, add Ed25519/ECDSA verification against the keys from `eai_fw_secboot_add_key`, then define the macro.

There is no CMake option for this macro. To set it, add the definition yourself, for example `target_compile_definitions(eai_framework PRIVATE EAI_SECBOOT_REAL=1)` in your own build, or `-DCMAKE_C_FLAGS=-DEAI_SECBOOT_REAL=1` at configure time. The project does not use `-Werror` in its CMake files, so the default warning does not break the build.

### Constants

| Macro | Value | Meaning |
|-------|-------|---------|
| `EAI_BOOT_CHAIN_MAX` | 4 | Maximum boot-chain entries and attestation measurements. |
| `EAI_BOOT_HASH_MAX` | 72 | Size of hash/fingerprint buffers (64 hex chars + NUL fits). |
| `EAI_BOOT_KEY_MAX` | 8 | Maximum trusted keys. |
| `EAI_BOOT_KEY_ID_MAX` | 64 | Size of `key_id` buffer. |

### Types

- `eai_boot_stage_t`: `EAI_BOOT_STAGE_BOOTLOADER`, `EAI_BOOT_STAGE_KERNEL`, `EAI_BOOT_STAGE_RUNTIME`, `EAI_BOOT_STAGE_MODEL`. The stage is a label only; entries are verified in insertion order and stage ordering is not enforced.
- `eai_boot_status_t`: `EAI_BOOT_UNVERIFIED` (0), `EAI_BOOT_VERIFIED` (1), `EAI_BOOT_FAILED` (2), `EAI_BOOT_SKIPPED` (3). `EAI_BOOT_SKIPPED` is never assigned by the implementation.
- `eai_boot_chain_entry_t`: `stage`, `status`, `component_name[64]`, `hash[EAI_BOOT_HASH_MAX]` (computed), `expected_hash[EAI_BOOT_HASH_MAX]`, `verified_ts`.
- `eai_trusted_key_t`: `key_id`, `fingerprint`, `expiry_ts`, `revoked`, `active`.
- `eai_attestation_report_t`: `device_id[64]`, `firmware_version[32]`, `measurements[EAI_BOOT_CHAIN_MAX][EAI_BOOT_HASH_MAX]`, `measurement_count`, `generated_ts`, `valid`.
- `eai_fw_secure_boot_t`: `chain[]`, `chain_length`, `trusted_keys[]`, `key_count`, `attestation`, `chain_verified`, `runtime_integrity`, `last_integrity_check`, `integrity_check_interval_ms`.

### Functions

```c
eai_status_t eai_fw_secboot_init(eai_fw_secure_boot_t *sb);
eai_status_t eai_fw_secboot_add_chain_entry(eai_fw_secure_boot_t *sb,
                                             eai_boot_stage_t stage,
                                             const char *component,
                                             const char *expected_hash);
eai_status_t eai_fw_secboot_verify_chain(eai_fw_secure_boot_t *sb);
eai_status_t eai_fw_secboot_add_key(eai_fw_secure_boot_t *sb,
                                     const char *key_id, const char *fingerprint,
                                     uint64_t expiry_ts);
eai_status_t eai_fw_secboot_revoke_key(eai_fw_secure_boot_t *sb, const char *key_id);
eai_status_t eai_fw_secboot_generate_attestation(eai_fw_secure_boot_t *sb,
                                                  const char *device_id,
                                                  const char *firmware_version);
eai_status_t eai_fw_secboot_check_integrity(eai_fw_secure_boot_t *sb);
bool         eai_fw_secboot_is_verified(const eai_fw_secure_boot_t *sb);
void         eai_fw_secboot_report(const eai_fw_secure_boot_t *sb);
```

| Function | Behaviour | Returns |
|----------|-----------|---------|
| `eai_fw_secboot_init` | Zeroes the struct, sets `integrity_check_interval_ms = 60000` (stored, never read by the module). | `EAI_OK`; `EAI_ERR_INVALID` if `sb` is NULL. |
| `eai_fw_secboot_add_chain_entry` | Appends an entry with status `EAI_BOOT_UNVERIFIED`. `component` is truncated to 63 chars and `expected_hash` to 71 chars with `strncpy`. | `EAI_OK`; `EAI_ERR_INVALID` on NULL args; `EAI_ERR_NOMEM` when 4 entries exist. |
| `eai_fw_secboot_verify_chain` | For each entry, computes `sha256_hex(component_name)` into `hash` (lowercase hex, 64 chars) and `strcmp`s it with `expected_hash`. Match sets `EAI_BOOT_VERIFIED` and `verified_ts`; mismatch sets `EAI_BOOT_FAILED` and clears `chain_verified`. All entries are evaluated (no early exit). | `EAI_OK` if all match; `EAI_ERR_PERMISSION` if any fails; `EAI_ERR_INVALID` if `sb` is NULL. An empty chain returns `EAI_OK`. |
| `eai_fw_secboot_add_key` | Appends a key with `active = true`, `revoked = false`. Duplicate IDs are not rejected. `expiry_ts` is stored but never checked. | `EAI_OK`; `EAI_ERR_INVALID`; `EAI_ERR_NOMEM` at 8 keys. |
| `eai_fw_secboot_revoke_key` | Sets `revoked = true`, `active = false` on the first key with a matching ID (exact `strcmp`). | `EAI_OK`; `EAI_ERR_INVALID`; `EAI_ERR_NOT_FOUND`. |
| `eai_fw_secboot_generate_attestation` | Zeroes `sb->attestation`, copies `device_id` (63 chars max) and `firmware_version` (31 chars max), copies each entry's computed `hash` into `measurements[]`, sets `valid = chain_verified`. Call after `verify_chain`, otherwise measurements are empty strings. | `EAI_OK` (even when `valid` is false); `EAI_ERR_INVALID` on NULL args. |
| `eai_fw_secboot_check_integrity` | Sets `last_integrity_check = now` and `runtime_integrity = chain_verified`. No re-measurement. | `EAI_OK` or `EAI_ERR_PERMISSION`; `EAI_ERR_INVALID` if NULL. |
| `eai_fw_secboot_is_verified` | `chain_verified && runtime_integrity`. Both start false, so it stays false until both `verify_chain` and `check_integrity` have succeeded. | `bool`; false for NULL. |
| `eai_fw_secboot_report` | Prints chain, keys and (if `valid`) attestation summary to stdout. | none |

### Example

The expected hash for an entry is the SHA-256 of its component name, because that is what the stub hashes. `3b4a1288...adf0` is SHA-256 of the ASCII string `bootloader` (checked with `sha256sum` and by running this code).

```c
#include "eai_fw/secure_boot.h"

eai_fw_secure_boot_t sb;
eai_fw_secboot_init(&sb);
eai_fw_secboot_add_chain_entry(&sb, EAI_BOOT_STAGE_BOOTLOADER, "bootloader",
    "3b4a12881d11f33cff968a24d7c53723a8232cde9a8d91e29fdbd6a95ae6adf0");
eai_fw_secboot_verify_chain(&sb);        /* EAI_OK */
eai_fw_secboot_is_verified(&sb);         /* false: runtime_integrity not yet set */
eai_fw_secboot_check_integrity(&sb);     /* EAI_OK */
eai_fw_secboot_is_verified(&sb);         /* true */
eai_fw_secboot_generate_attestation(&sb, "dev-1", "1.0.0");
/* sb.attestation.valid == true, sb.attestation.measurement_count == 1 */
```

### Limitations

- Hashes names, not images; any party that knows the component name can compute the "expected" hash. Not usable as attestation.
- Trusted keys, key expiry and revocation have no effect on verification.
- An empty chain verifies successfully (fail-open).
- `integrity_check_interval_ms` is not used for scheduling; callers must call `check_integrity` themselves.
- No unit tests cover this module.

---

## 2. Supply chain / SBOM (`eai_fw/supply_chain.h`)

### Concepts

An `eai_fw_supply_chain_t` holds up to 64 `eai_sbom_component_t` entries for one project. Each entry has a name, version, vendor, optional hash token, license enum, vendor trust level and an optional vulnerability flag. Verification is a local policy decision over those fields: it refuses entries whose vendor is `EAI_VENDOR_BLOCKED` or `EAI_VENDOR_UNTRUSTED`, or that carry a vulnerability flag, and passes everything else. The header marks this "Experimental" and states that it does not compute cryptographic hashes; the `hash` field is stored and printed nowhere and is never compared.

New components start at `EAI_VENDOR_UNKNOWN`, and `UNKNOWN` passes verification. `EAI_OK` therefore means "nothing is explicitly refused", not "provenance confirmed".

### Constants and enums

| Macro | Value |
|-------|-------|
| `EAI_SBOM_MAX_COMPONENTS` | 64 |
| `EAI_SBOM_NAME_MAX` | 64 |
| `EAI_SBOM_VERSION_MAX` | 32 |
| `EAI_SBOM_HASH_MAX` | 72 |
| `EAI_SBOM_LICENSE_MAX` | 32 (defined, not used by any field) |
| `EAI_SBOM_VENDOR_MAX` | 64 |

- `eai_vendor_trust_t`: `EAI_VENDOR_VERIFIED`, `EAI_VENDOR_TRUSTED`, `EAI_VENDOR_UNKNOWN`, `EAI_VENDOR_UNTRUSTED`, `EAI_VENDOR_BLOCKED`.
- `eai_license_type_t`: `EAI_LICENSE_MIT`, `EAI_LICENSE_APACHE_2_0`, `EAI_LICENSE_GPL_3_0`, `EAI_LICENSE_BSD_3`, `EAI_LICENSE_PROPRIETARY`, `EAI_LICENSE_UNKNOWN`.
- `eai_sbom_component_t`: `name`, `version`, `vendor`, `hash`, `license`, `vendor_trust`, `integrity_verified`, `vulnerability_known`, `vulnerability_id[32]`, `added_ts`, `last_checked_ts`.
- `eai_fw_supply_chain_t`: `components[]`, `count`, `project_name`, `project_version`, `generated_ts`, `all_verified`.

### String validation

All string inputs go through one check: non-NULL, non-empty, and NUL-terminated within the destination buffer size (so the maximum length is buffer size minus 1). Strings that are too long are rejected with `EAI_ERR_INVALID`, never truncated. Every function also rejects a context whose `count` is outside `[0, 64]`, and out-of-range enum values.

### Functions

```c
eai_status_t eai_fw_sc_init(eai_fw_supply_chain_t *sc, const char *project_name,
                             const char *project_version);
eai_status_t eai_fw_sc_add_component(eai_fw_supply_chain_t *sc, const char *name,
                                      const char *version, const char *vendor,
                                      const char *hash, eai_license_type_t license);
eai_status_t eai_fw_sc_set_vendor_trust(eai_fw_supply_chain_t *sc, const char *vendor,
                                         eai_vendor_trust_t trust);
eai_status_t eai_fw_sc_verify_component(eai_fw_supply_chain_t *sc, const char *name);
eai_status_t eai_fw_sc_verify_all(eai_fw_supply_chain_t *sc);
eai_status_t eai_fw_sc_flag_vulnerability(eai_fw_supply_chain_t *sc, const char *name,
                                           const char *vuln_id);
int          eai_fw_sc_count_by_trust(const eai_fw_supply_chain_t *sc, eai_vendor_trust_t trust);
bool         eai_fw_sc_license_compatible(const eai_fw_supply_chain_t *sc,
                                           eai_license_type_t project_license);
void         eai_fw_sc_report(const eai_fw_supply_chain_t *sc);
```

| Function | Behaviour | Returns |
|----------|-----------|---------|
| `eai_fw_sc_init` | Copies the names (safe if they alias the struct), zeroes the context, sets `generated_ts`. | `EAI_OK`; `EAI_ERR_INVALID`. |
| `eai_fw_sc_add_component` | Appends an entry with trust `EAI_VENDOR_UNKNOWN`; clears `all_verified`. `hash` may be NULL. Duplicate names are allowed. | `EAI_OK`; `EAI_ERR_INVALID`; `EAI_ERR_NOMEM` at 64 entries. |
| `eai_fw_sc_set_vendor_trust` | Sets trust on every entry whose `vendor` matches exactly. Moving to `BLOCKED`/`UNTRUSTED`, or from `VERIFIED`/`TRUSTED` back to `UNKNOWN`, clears `integrity_verified`, `last_checked_ts` and `all_verified`. | `EAI_OK`; `EAI_ERR_INVALID`; `EAI_ERR_NOT_FOUND` if no entry has that vendor. |
| `eai_fw_sc_verify_component` | Evaluates every entry with that name. Passing entries get `integrity_verified = true`; refused entries get false and clear `all_verified`. | `EAI_OK`; `EAI_ERR_PERMISSION` if any match is refused; `EAI_ERR_NOT_FOUND`; `EAI_ERR_INVALID`. |
| `eai_fw_sc_verify_all` | Evaluates every slot (so a duplicate name cannot hide a refused entry). Sets `all_verified` to the result. | `EAI_OK`; `EAI_ERR_PERMISSION`; `EAI_ERR_NOT_FOUND` for an empty SBOM (fails closed); `EAI_ERR_INVALID`. |
| `eai_fw_sc_flag_vulnerability` | Sets `vulnerability_known` and `vulnerability_id` (max 31 chars) on every entry with that name. There is no un-flag or remove API; only `eai_fw_sc_init` clears it. | `EAI_OK`; `EAI_ERR_NOT_FOUND`; `EAI_ERR_INVALID`. |
| `eai_fw_sc_count_by_trust` | Counts entries at a trust level. | count; 0 for NULL/invalid. |
| `eai_fw_sc_license_compatible` | Returns false if the project license is MIT, BSD-3 or Proprietary and any component is GPL-3.0. Nothing else is checked: Apache-2.0 and GPL-3.0 projects accept every component, and `EAI_LICENSE_UNKNOWN` components always pass. | `bool`; false for NULL/invalid. |
| `eai_fw_sc_report` | Prints a component table to stdout. | none |

### Example

Results below are from running this sequence against the implementation.

```c
#include "eai_fw/supply_chain.h"

eai_fw_supply_chain_t sc;
eai_fw_sc_init(&sc, "app", "1.0.0");                        /* EAI_OK */
eai_fw_sc_verify_all(&sc);                                  /* EAI_ERR_NOT_FOUND (empty) */
eai_fw_sc_add_component(&sc, "libfoo", "2.1", "vendor-x",
                        "sha256:ccc", EAI_LICENSE_MIT);     /* EAI_OK */
eai_fw_sc_add_component(&sc, "libgpl", "1.0", "vendor-y",
                        NULL, EAI_LICENSE_GPL_3_0);         /* EAI_OK */
eai_fw_sc_verify_all(&sc);                                  /* EAI_OK (both UNKNOWN) */
eai_fw_sc_license_compatible(&sc, EAI_LICENSE_MIT);         /* false */
eai_fw_sc_set_vendor_trust(&sc, "vendor-y", EAI_VENDOR_BLOCKED);
eai_fw_sc_verify_component(&sc, "libgpl");                  /* EAI_ERR_PERMISSION */
eai_fw_sc_flag_vulnerability(&sc, "libfoo", "CVE-2026-0001");
eai_fw_sc_verify_all(&sc);                                  /* EAI_ERR_PERMISSION */
```

### Limitations

- No hash computation or comparison; `hash` is informational.
- No SBOM import/export (no CycloneDX or SPDX output); `eai_fw_sc_report` is a human-readable table only.
- License model covers six enum values and one rule (GPL-3.0 into MIT/BSD-3/Proprietary).
- No unit tests cover this module.

---

## 3. Network security (`eai_fw/network_security.h`)

### Concepts

`eai_fw_network_security_t` holds a TLS policy (`eai_netsec_config_t`), up to 16 registered certificates and up to 32 session records. `eai_fw_netsec_open_session` is a policy gate: given an endpoint name, the TLS version and whether mTLS was performed (all reported by the caller), it decides whether that session is allowed and records it. No socket is opened, no peer certificate is presented, and the fingerprint is never compared to peer material. `pinned` means "the caller marked this registered certificate as pinned".

Certificate common names and session endpoints are matched ASCII case-insensitively (`cn_equals_ci`). Fingerprint comparison (used only to stop a revoked certificate being reinstated with the same key) folds ASCII case and ignores `:`, `-`, space and tab.

Note: the header comment for `eai_fw_netsec_add_cert` says both "matching is exact and case-sensitive" and "Matched ASCII case-insensitively"; the implementation and tests are case-insensitive.

### Constants and types

| Macro | Value |
|-------|-------|
| `EAI_NETSEC_MAX_CERTS` | 16 |
| `EAI_NETSEC_MAX_SESSIONS` | 32 |
| `EAI_NETSEC_CERT_CN_MAX` | 128 (CN and endpoint buffer) |
| `EAI_NETSEC_HASH_MAX` | 72 (fingerprint buffer) |

- `eai_tls_version_t`: `EAI_TLS_1_2`, `EAI_TLS_1_3`, `EAI_DTLS_1_2`. For the version floor, `EAI_TLS_1_2` and `EAI_DTLS_1_2` rank 1 and `EAI_TLS_1_3` ranks 2. TLS vs DTLS family is not policed, so a DTLS 1.2 session is refused under a TLS 1.3 floor (test `netsec_dtls_does_not_bypass_tls13_min`) and allowed under a TLS 1.2 floor.
- `eai_cert_status_t`: `EAI_CERT_VALID`, `EAI_CERT_EXPIRED`, `EAI_CERT_REVOKED`, `EAI_CERT_NOT_YET_VALID`, `EAI_CERT_UNKNOWN` (never assigned).
- `eai_certificate_t`: `common_name`, `fingerprint`, `status`, `not_before`, `not_after`, `pinned`, `is_ca` (`is_ca` is recorded and printed only; there is no chain building).
- `eai_net_session_t`: `endpoint`, `tls_version`, `mutual_tls`, `active`, `established_ts`, `last_activity_ts`, `bytes_sent`, `bytes_received` (the byte counters are never updated by the module).
- `eai_netsec_config_t`: `min_tls_version`, `require_mtls`, `enable_cert_pinning`, `key_rotation_interval_hours`, `session_timeout_ms`.

### Configuration defaults (`cfg == NULL`)

| Field | Default | Used by |
|-------|---------|---------|
| `min_tls_version` | `EAI_TLS_1_2` | `open_session` floor |
| `require_mtls` | `false` | `open_session` |
| `enable_cert_pinning` | `true` | `open_session` |
| `key_rotation_interval_hours` | 720 | rotation clock |
| `session_timeout_ms` | 30000 | stored only; sessions never time out |

When a `cfg` is passed it is copied as-is, so unset fields are zero (`key_rotation_interval_hours = 0` makes `eai_fw_netsec_key_rotation_due` return true immediately).

### Functions

```c
eai_status_t eai_fw_netsec_init(eai_fw_network_security_t *ns, const eai_netsec_config_t *cfg);
eai_status_t eai_fw_netsec_add_cert(eai_fw_network_security_t *ns,
                                     const char *cn, const char *fingerprint,
                                     uint64_t not_before, uint64_t not_after,
                                     bool is_ca);
eai_status_t eai_fw_netsec_replace_cert(eai_fw_network_security_t *ns,
                                          const char *cn, const char *fingerprint,
                                          uint64_t not_before, uint64_t not_after,
                                          bool is_ca);
eai_status_t eai_fw_netsec_pin_cert(eai_fw_network_security_t *ns, const char *cn);
eai_status_t eai_fw_netsec_revoke_cert(eai_fw_network_security_t *ns, const char *cn);
eai_status_t eai_fw_netsec_check_cert(eai_fw_network_security_t *ns, const char *cn);
eai_status_t eai_fw_netsec_open_session(eai_fw_network_security_t *ns,
                                         const char *endpoint, eai_tls_version_t version,
                                         bool mtls);
eai_status_t eai_fw_netsec_close_session(eai_fw_network_security_t *ns, const char *endpoint);
eai_status_t eai_fw_netsec_rotate_keys(eai_fw_network_security_t *ns);
bool         eai_fw_netsec_key_rotation_due(const eai_fw_network_security_t *ns);
int          eai_fw_netsec_expiring_certs(const eai_fw_network_security_t *ns, uint32_t days);
int          eai_fw_netsec_expired_certs(const eai_fw_network_security_t *ns);
void         eai_fw_netsec_report(const eai_fw_network_security_t *ns);
```

| Function | Behaviour | Returns |
|----------|-----------|---------|
| `eai_fw_netsec_init` | Zeroes the context, then validates `cfg->min_tls_version`, applies `cfg` or defaults, sets `last_key_rotation = now`, `next_key_rotation = now + hours*3600`, `initialized = true`. Re-init discards all certs and sessions. | `EAI_OK`; `EAI_ERR_INVALID` for NULL `ns` or bad version (context left zeroed, `initialized == false`). |
| `eai_fw_netsec_add_cert` | Validates args (non-empty CN < 128 chars, fingerprint < 72 chars containing at least one non-separator char, `not_before <= not_after`), rejects a CN already registered under any casing, sets status from the window, `pinned = false`. | `EAI_OK`; `EAI_ERR_INVALID` (bad args, duplicate CN, bad counts); `EAI_ERR_NOMEM` at 16 certs. |
| `eai_fw_netsec_replace_cert` | Same validation; rewrites the existing slot, recomputes status, clears `pinned` and any revoked status. Refuses if the stored cert is revoked and the new fingerprint is equivalent. Open sessions are not touched. | `EAI_OK`; `EAI_ERR_INVALID`; `EAI_ERR_NOT_FOUND`; `EAI_ERR_PERMISSION`. |
| `eai_fw_netsec_pin_cert` | Sets `pinned = true`. | `EAI_OK`; `EAI_ERR_INVALID`; `EAI_ERR_NOT_FOUND`. |
| `eai_fw_netsec_revoke_cert` | Sets status `EAI_CERT_REVOKED`. Existing sessions stay active. | `EAI_OK`; `EAI_ERR_INVALID`; `EAI_ERR_NOT_FOUND`. |
| `eai_fw_netsec_check_cert` | Re-evaluates the window against now and updates `status`. | `EAI_OK` valid; `EAI_ERR_PERMISSION` revoked; `EAI_ERR_TIMEOUT` expired; `EAI_ERR_INVALID` not yet valid / bad args; `EAI_ERR_NOT_FOUND`. |
| `eai_fw_netsec_open_session` | Checks, in order: endpoint and version validity; version rank >= floor; mTLS if required; if a cert is registered for the endpoint it must pass `check_cert` and, with pinning enabled, be pinned; with pinning enabled an unregistered endpoint is refused. With pinning disabled an unregistered endpoint is allowed, but a registered revoked/expired cert is still refused. An active session for the same endpoint is refreshed in place; otherwise the first inactive slot is reused, then a new slot is taken. | `EAI_OK`; `EAI_ERR_INVALID`; `EAI_ERR_PERMISSION` (all policy and cert failures); `EAI_ERR_NOMEM` when 32 slots are active. |
| `eai_fw_netsec_close_session` | Marks the active session for the endpoint inactive (slot reusable). | `EAI_OK`; `EAI_ERR_INVALID`; `EAI_ERR_NOT_FOUND` if no active session. |
| `eai_fw_netsec_rotate_keys` | Re-arms the rotation clock. Rotates no key material. | `EAI_OK`; `EAI_ERR_INVALID`. |
| `eai_fw_netsec_key_rotation_due` | `now >= next_key_rotation`. | `bool`; false for NULL. |
| `eai_fw_netsec_expiring_certs` | Counts non-revoked certs currently inside their window whose `not_after <= now + days*86400` (saturating). | count; 0 for NULL/bad counts. |
| `eai_fw_netsec_expired_certs` | Counts non-revoked certs with `not_after < now` or status `EAI_CERT_EXPIRED`. | count; 0 for NULL/bad counts. |
| `eai_fw_netsec_report` | Prints policy, certs and active session count. Refuses (logs an error) on out-of-range counts. | none |

Every entry point that walks the arrays first rejects a context whose `cert_count`/`session_count` is outside its capacity (test `netsec_rejects_out_of_range_counts`).

### Example

Drawn from `tests/test_framework.c` (`test_netsec_enforces_pinning_revocation_and_expiry`, `test_netsec_replace_cert_lifecycle`) and confirmed by running it.

```c
#include "eai_fw/network_security.h"
#include <time.h>

eai_fw_network_security_t ns;
uint64_t now = (uint64_t)time(NULL);

eai_fw_netsec_init(&ns, NULL);   /* TLS 1.2 floor, pinning on */
eai_fw_netsec_add_cert(&ns, "broker.local", "AB:CD:EF",
                       now - 60, now + 20ULL * 86400ULL, false);           /* EAI_OK */
eai_fw_netsec_open_session(&ns, "broker.local", EAI_TLS_1_3, false);   /* EAI_ERR_PERMISSION: not pinned */
eai_fw_netsec_pin_cert(&ns, "broker.local");                           /* EAI_OK */
eai_fw_netsec_open_session(&ns, "broker.local", EAI_TLS_1_2, false);   /* EAI_OK */
eai_fw_netsec_open_session(&ns, "other.local", EAI_TLS_1_2, false);    /* EAI_ERR_PERMISSION: unregistered */
eai_fw_netsec_expiring_certs(&ns, 30);                                 /* 1 */

eai_fw_netsec_revoke_cert(&ns, "broker.local");
eai_fw_netsec_check_cert(&ns, "BROKER.local");                         /* EAI_ERR_PERMISSION */
eai_fw_netsec_replace_cert(&ns, "broker.local", "abcdef",
                           now - 60, now + 86400, false);              /* EAI_ERR_PERMISSION: same key */
eai_fw_netsec_replace_cert(&ns, "broker.local", "11:22",
                           now - 60, now + 86400, false);              /* EAI_OK, pinned cleared */
eai_fw_netsec_close_session(&ns, "broker.local");                      /* EAI_OK (session survived revoke) */
```

### Limitations

- No TLS stack, no handshake, no X.509 parsing, no CA chain validation, no CRL/OCSP. Pinning does not compare peer fingerprints.
- `session_timeout_ms` is never enforced and session byte counters are never updated.
- Revocation and replacement do not tear down or re-validate existing sessions.
- `rotate_keys` only records that a rotation happened.

---

## Related documents

- [ISO/IEC 20243 (O-TTPS) compliance notes](../../compliance/ISO_20243_OTTPS.md)
- [Porting guide](../../porting-guide.md)
