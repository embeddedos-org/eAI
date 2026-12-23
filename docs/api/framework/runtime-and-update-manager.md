# EAI-Framework: runtime manager and update manager

Two independent bookkeeping modules in the `eai_framework` static library. The
**runtime manager** (`eai_fw_runtime_manager_t`) holds up to eight inference
backends that implement the common runtime contract (`eai_runtime_ops_t`), loads
a model into each, and routes inference to a chosen or "active" backend. The
**update manager** (`eai_fw_update_manager_t`) is an in-memory state machine for
over-the-air updates: it records a candidate version and hash, the path of a
staged artifact, asks a caller-supplied authenticator to accept it, and then
flips an A/B partition flag and appends a history entry. Neither module
allocates memory; both work on a caller-owned struct. The update manager does
**not** download, read, write or boot anything: partition paths and the staged
path are stored strings only, and cryptographic checking is entirely the job of
the authenticator callback you register.

## Source files

- `framework/include/eai_fw/runtime_manager.h`, `framework/src/runtime_manager.c`
- `framework/include/eai_fw/update_manager.h`, `framework/src/update_manager.c`
- `common/include/eai/runtime_contract.h`, `common/src/runtime_contract.c` (the
  `eai_runtime_*` helpers the runtime manager delegates to)
- Tests: `tests/test_framework.c` (`test_updmgr_*` cases). There is no
  dedicated runtime manager test; it is exercised by the framework mode of
  `cli/src/main.c` and indirectly by the orchestrator's `EAI_STEP_INFER` step
  (`framework/src/orchestrator.c`).

Both headers are pulled in by the umbrella `eai_fw/eai_framework.h`. The library
is built when the CMake option `EAI_BUILD_FRAMEWORK` is `ON` (the default) and
links `eai_common`.

---

## Runtime manager

### Types and limits

```c
#define EAI_FW_MAX_RUNTIMES 8

typedef struct {
    eai_runtime_t runtimes[EAI_FW_MAX_RUNTIMES];
    int           count;
    int           active_index;
} eai_fw_runtime_manager_t;
```

Each slot is an `eai_runtime_t` (from `eai/runtime_contract.h`): a pointer to
the backend's `eai_runtime_ops_t` vtable, a backend `ctx` pointer, a `loaded`
flag and a copy of the loaded model's `eai_model_manifest_t`. Runtimes are
addressed by their insertion index `0 .. count-1`. `active_index` is `-1` when
the manager is empty.

### Functions

```c
eai_status_t eai_fw_rtmgr_init(eai_fw_runtime_manager_t *mgr);
eai_status_t eai_fw_rtmgr_add(eai_fw_runtime_manager_t *mgr, const eai_runtime_ops_t *ops);
eai_status_t eai_fw_rtmgr_load_model(eai_fw_runtime_manager_t *mgr, int index,
                                      const eai_model_manifest_t *manifest,
                                      const char *model_path);
eai_status_t eai_fw_rtmgr_infer(eai_fw_runtime_manager_t *mgr, int index,
                                 const eai_inference_input_t *in,
                                 eai_inference_output_t *out);
eai_status_t eai_fw_rtmgr_select(eai_fw_runtime_manager_t *mgr, int index);
void         eai_fw_rtmgr_shutdown(eai_fw_runtime_manager_t *mgr);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_fw_rtmgr_init` | Zeroes the struct, sets `active_index = -1`. | `EAI_ERR_INVALID` if `mgr` is NULL, else `EAI_OK`. |
| `eai_fw_rtmgr_add` | Calls `eai_runtime_init()` on the next free slot (which zeroes it, stores `ops`, then calls `ops->init` if non-NULL). On success increments `count` and, if this is the first runtime, makes it active (`active_index = 0`). The `ops` pointer is stored, not copied: it must outlive the manager. | `EAI_ERR_INVALID` on NULL args; `EAI_ERR_NOMEM` when 8 runtimes are already registered; otherwise the status of `ops->init` (a failed init does not consume the slot). |
| `eai_fw_rtmgr_load_model` | Forwards to `eai_runtime_load()` for slot `index`. That helper unloads an already loaded model first, calls `ops->load_model`, and on success sets `loaded` and copies the manifest. Does not change `active_index`. | `EAI_ERR_INVALID` if `mgr` is NULL or `index` is out of range, or if `manifest`/`model_path` is NULL; `EAI_ERR_UNSUPPORTED` if `ops->load_model` is NULL; otherwise the backend status. |
| `eai_fw_rtmgr_infer` | A negative `index` means "use `active_index`". Forwards to `eai_runtime_infer()`. | `EAI_ERR_INVALID` if `mgr`, `in` or `out` is NULL or the resolved index is out of range (including an empty manager); `EAI_ERR_RUNTIME` if no model is loaded in that slot; `EAI_ERR_UNSUPPORTED` if `ops->infer` is NULL; otherwise the backend status. |
| `eai_fw_rtmgr_select` | Sets `active_index = index`. Does not check that a model is loaded. | `EAI_ERR_INVALID` if `mgr` is NULL or `index` is out of range, else `EAI_OK`. |
| `eai_fw_rtmgr_shutdown` | For every slot: `eai_runtime_unload()` if loaded (its status is ignored), then `eai_runtime_shutdown()` (calls `ops->shutdown` if non-NULL). Then sets `count = 0`, `active_index = -1`. Safe on NULL. | none |

The adaptive-training operations in the runtime contract (`load_adapter`,
`train_step`, ...) are not wrapped by the runtime manager. Call the
`eai_runtime_*` helpers on `&mgr->runtimes[i]` directly if you need them.

### Notes

- No locking. Concurrent calls on the same manager are not thread-safe as
  observed; the backends' own thread-safety is whatever their `ops` provide.
- There is no "remove runtime" call. To change the set of runtimes, shut the
  manager down and re-add.
- `eai_inference_output_t` is caller-owned and fixed-size (`text[4096]`), so
  inference results do not need freeing.
- Log lines use module tag `fw-rtmgr` via `EAI_LOG_INFO`.

### Example

Adapted from the framework branch of `cli/src/main.c`, which registers the stub
backend from the `eai_min` library (`eai_runtime_stub_ops`, declared in
`min/include/eai_min/runtime.h`). Link with `eai_min` for that symbol, or
substitute your own `eai_runtime_ops_t`.

```c
#include "eai_fw/runtime_manager.h"
#include "eai_min/runtime.h"   /* eai_runtime_stub_ops */

eai_fw_runtime_manager_t rt;
eai_fw_rtmgr_init(&rt);
eai_fw_rtmgr_add(&rt, &eai_runtime_stub_ops);      /* index 0, becomes active */

/* eai_fw_rtmgr_load_model(&rt, 0, &manifest, "model.gguf");  then:      */
/* eai_inference_input_t  in  = { .text = "hello", .text_len = 5 };      */
/* eai_inference_output_t out;                                           */
/* eai_fw_rtmgr_infer(&rt, -1, &in, &out);   -1 = active runtime         */

eai_fw_rtmgr_shutdown(&rt);
```

---

## Update manager

### Constants

| Macro | Value | Meaning |
|---|---|---|
| `EAI_UPDMGR_PATH_MAX` | 256 | Buffer size for partition and staged paths (max 255 chars). |
| `EAI_UPDMGR_HASH_MAX` | 72 | Buffer size for the hash string (max 71 chars). |
| `EAI_UPDMGR_VERSION_MAX` | 32 | Buffer size for version strings (max 31 chars). |
| `EAI_UPDMGR_HISTORY_MAX` | 16 | History entries kept; later applies increment `dropped_history`. |
| `EAI_UPDMGR_CHANGELOG_MAX` | 512 | Size of `eai_update_history_t.changelog` (never written by the code). |

### Enums

- `eai_updmgr_state_t`: `EAI_UPDMGR_IDLE`, `EAI_UPDMGR_CHECKING`,
  `EAI_UPDMGR_DOWNLOADING`, `EAI_UPDMGR_VERIFYING`, `EAI_UPDMGR_STAGING`,
  `EAI_UPDMGR_APPLYING`, `EAI_UPDMGR_REBOOTING`, `EAI_UPDMGR_DONE`,
  `EAI_UPDMGR_FAILED`, `EAI_UPDMGR_ROLLING_BACK`. `REBOOTING` is never entered
  by the implementation. `DOWNLOADING` is only a label: it is set by
  `check_update()` when a new version is recorded, nothing is downloaded.
- `eai_updmgr_type_t`: `EAI_UPDMGR_MODEL`, `EAI_UPDMGR_ADAPTER`,
  `EAI_UPDMGR_FIRMWARE`, `EAI_UPDMGR_RUNTIME`, `EAI_UPDMGR_CONFIG`,
  `EAI_UPDMGR_SYSTEM`. Only appears in `eai_update_history_t.type`, which the
  code never sets (it stays 0, `EAI_UPDMGR_MODEL`).
- `eai_partition_t`: `EAI_PARTITION_A`, `EAI_PARTITION_B`.

### Configuration: `eai_updmgr_config_t`

| Field | Default when `cfg == NULL` | Enforced by the code? |
|---|---|---|
| `ab_partition_enabled` | `true` | Yes: `apply()` swaps active/staging only when true; `rollback()` returns `EAI_ERR_UNSUPPORTED` when false. |
| `auto_rollback` | `true` | No. Stored and logged at init only. |
| `max_consecutive_failures` | `3` | No. Only printed by `report()`; `consecutive_failures` is never incremented. |
| `maintenance_window_start_hour` | `2` | Only by `eai_fw_updmgr_in_maintenance_window()`, which you must call yourself; `apply()` does not check it. |
| `maintenance_window_end_hour` | `5` | As above. |
| `require_signature` | `true` | Yes: `verify()` and `apply()` require a non-empty hash, a registered authenticator and a successful `verify()`. |
| `require_compatibility_check` | `true` | No. Not read anywhere. |

If you pass your own `cfg`, it is copied verbatim; zeroed fields mean `false`/0,
not the defaults above.

### Authenticator callback

```c
typedef bool (*eai_updmgr_verify_fn)(const char *version, const char *hash,
                                     const char *staged_path, void *user_data);
```

Called synchronously from `eai_fw_updmgr_verify()`. `version` and
`staged_path` are always non-NULL; `hash` is NULL when the candidate has no hash
(only possible with `require_signature == false`). Return `true` to accept.
This is where any real signature or digest check must happen: the manager itself
performs no comparison and reads no file. The callback must not re-enter the
manager; if it calls `check_update()`, `stage()` or `set_authenticator()` the
internal `verify_generation` counter changes and `verify()` returns
`EAI_ERR_INVALID` instead of recording acceptance.

### Functions

```c
eai_status_t eai_fw_updmgr_init(eai_fw_update_manager_t *mgr, const eai_updmgr_config_t *cfg);
eai_status_t eai_fw_updmgr_set_authenticator(eai_fw_update_manager_t *mgr,
                                              eai_updmgr_verify_fn fn, void *user_data);
eai_status_t eai_fw_updmgr_set_partitions(eai_fw_update_manager_t *mgr,
                                            const char *path_a, const char *path_b);
eai_status_t eai_fw_updmgr_check_update(eai_fw_update_manager_t *mgr,
                                          const char *version, const char *hash);
eai_status_t eai_fw_updmgr_stage(eai_fw_update_manager_t *mgr, const char *update_path);
eai_status_t eai_fw_updmgr_verify(eai_fw_update_manager_t *mgr);
eai_status_t eai_fw_updmgr_apply(eai_fw_update_manager_t *mgr);
eai_status_t eai_fw_updmgr_rollback(eai_fw_update_manager_t *mgr);
eai_status_t eai_fw_updmgr_confirm_boot(eai_fw_update_manager_t *mgr);
bool         eai_fw_updmgr_in_maintenance_window(const eai_fw_update_manager_t *mgr);
void         eai_fw_updmgr_report(const eai_fw_update_manager_t *mgr);
```

| Function | Behaviour | Errors |
|---|---|---|
| `init` | Zeroes `mgr`; state `IDLE`; active = A, staging = B; copies `cfg` or applies the defaults above. `current_version` starts empty. | `EAI_ERR_INVALID` if `mgr` is NULL. |
| `set_authenticator` | Stores `fn`/`user_data` (NULL `fn` clears it). Clears `verified` and bumps the generation, so a previous acceptance must be re-earned. Does not clear a stored rejection or the `FAILED` state. | `EAI_ERR_INVALID` if `mgr` is NULL. |
| `set_partitions` | Copies both paths into `partition_a_path` / `partition_b_path`. Nothing else reads them. | `EAI_ERR_INVALID` for NULL, empty, or >= 256-char paths. |
| `check_update` | Records a candidate. `hash` may be NULL. Always resets: `verified`, `auth_rejected`, staged path and pending hash. If `version` equals `current_version`, clears the pending version, sets `IDLE` and returns `EAI_OK` ("already up to date"). Otherwise stores version and hash and sets `DOWNLOADING`. Inputs may alias the manager's own buffers. | `EAI_ERR_INVALID` for NULL/empty/>=32-char version, or a non-NULL hash that is empty or >=72 chars. |
| `stage` | Stores the artifact path, clears `verified`, state `STAGING`. Does not touch the file. | `EAI_ERR_INVALID` for NULL/empty/>=256-char path, or no pending version. |
| `verify` | Requires a pending version and a staged path. If `require_signature`: needs a non-empty hash and an authenticator, else `FAILED` + `EAI_ERR_PERMISSION`. If an authenticator is set (required or not) it is called; a `false` return sets `FAILED`, records `auth_rejected` and returns `EAI_ERR_PERMISSION`. With `require_signature == false` and no authenticator, verification passes with no check at all. On success `verified = true`. | `EAI_ERR_INVALID` (no pending/staged, or re-entrancy detected), `EAI_ERR_PERMISSION`. |
| `apply` | Checks, in order: pending version exists; state is not `FAILED`; no stored authenticator rejection; if `require_signature`, hash present and `verified`; staged path present. Then swaps active/staging (A/B mode only), appends a history entry (`success = true`, partition = new active), sets `current_version`, clears pending/staged/verified, resets `consecutive_failures`, state `DONE`. | `EAI_ERR_INVALID` (no pending), `EAI_ERR_PERMISSION` (any other refusal; sets `FAILED`). |
| `rollback` | A/B mode only: swaps active/staging, abandons any pending candidate (version, hash, staged path, `verified`), state `DONE`. Does not restore `current_version` and does not record history. Swaps even if no update was ever applied. | `EAI_ERR_INVALID` (NULL), `EAI_ERR_UNSUPPORTED` (A/B disabled). |
| `confirm_boot` | Resets `consecutive_failures` to 0 and logs. Nothing else. | `EAI_ERR_INVALID` (NULL). |
| `in_maintenance_window` | Compares the current local hour (`localtime()`) with the configured window, end exclusive. Supports windows that wrap past midnight (start > end). If start == end the window is empty. | Returns `false` for NULL. |
| `report` | Prints version, active partition, failure counter, A/B flag and history to `stdout`. | none |

### State flow

```
init -> IDLE
check_update(new)  -> DOWNLOADING      check_update(current) -> IDLE
stage              -> STAGING
verify             -> VERIFYING -> (ok: stays VERIFYING, verified=true | fail: FAILED)
apply              -> APPLYING -> DONE
rollback           -> ROLLING_BACK -> DONE
```

Recovering from `FAILED`: `apply()` refuses while the state is `FAILED`.
`stage()` and `check_update()` both move the state out of `FAILED`. A stored
authenticator rejection (`auth_rejected`) survives `stage()`, `rollback()` and
`set_authenticator()`; only a new `check_update()` or a later successful
`verify()` clears it (see `test_updmgr_retains_rejection_and_requires_staging`).

### Ownership, threading, time

- All strings are copied into fixed buffers; the caller keeps ownership of its
  inputs. `user_data` is stored as-is.
- No locking. `in_maintenance_window()` uses `localtime()`, which is not
  re-entrant on most C libraries. Not thread-safe as observed.
- Timestamps (`last_check_ts`, `applied_ts`) are `time(NULL)` seconds.
- Log module tag: `updmgr`.

### Example

Condensed from `tests/test_framework.c` (`test_updmgr_*`). The authenticator here
only compares strings; a real one should verify a signature over the file at
`staged_path`.

```c
#include "eai_fw/update_manager.h"
#include <string.h>

static bool check_hash(const char *version, const char *hash,
                       const char *staged_path, void *user_data)
{
    (void)version; (void)staged_path;
    const char *expected = (const char *)user_data;
    return hash && expected && strcmp(hash, expected) == 0;
}

eai_fw_update_manager_t mgr;
eai_fw_updmgr_init(&mgr, NULL);                       /* A/B, require_signature */
eai_fw_updmgr_set_authenticator(&mgr, check_hash, (void *)"sha256:aaa");

if (eai_fw_updmgr_check_update(&mgr, "1.1.0", "sha256:aaa") == EAI_OK &&
    eai_fw_updmgr_stage(&mgr, "pkg_1.1.0.bin") == EAI_OK &&
    eai_fw_updmgr_verify(&mgr) == EAI_OK &&
    eai_fw_updmgr_apply(&mgr) == EAI_OK) {
    /* mgr.current_version == "1.1.0", mgr.active_partition == EAI_PARTITION_B */
}
```

### Limitations

- Bookkeeping only: no download, no flash/partition writes, no reboot, no boot
  counter. Integrate with your bootloader yourself.
- `auto_rollback`, `max_consecutive_failures` and `require_compatibility_check`
  are configuration fields with no effect; `consecutive_failures` is never
  incremented, so automatic rollback after N failed boots does not exist.
- History entries never record failures, `type` or `changelog`; only the first
  16 applies are kept (later ones are counted in `dropped_history`, the oldest
  are not evicted).
- `rollback()` swaps the partition flag but leaves `current_version` pointing at
  the rolled-back version.
