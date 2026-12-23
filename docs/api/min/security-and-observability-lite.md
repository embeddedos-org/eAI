# EAI-Min security lite, observability lite and the `eai_min.h` umbrella header

This page covers two small EAI-Min support modules and the header that includes all of EAI-Min. **Security lite** (`eai_min_security_lite_t`) provides a 256-entry ring-buffer audit log, a substring blocklist for prompts ("injection patterns"), a tool permission check that uses the common `eai_security_ctx_t`, and two "verify" functions. These checks are basic and partly placeholders. In particular, `eai_min_sec_verify_model()` **does not read or hash the model file**: any non-empty expected hash makes it pass. **Observability lite** (`eai_min_obs_lite_t`) holds up to 32 named `uint64_t` counters, one latency tracker, an uptime clock and a health check based on memory and temperature values that the caller fills in. Both modules keep their state in caller-owned structs, allocate nothing on the heap and use no locking, so both are not thread-safe as observed.

## Source files

- `min/include/eai_min/security_lite.h`, `min/src/security_lite.c`
- `min/include/eai_min/observability_lite.h`, `min/src/observability_lite.c`
- `min/include/eai_min/eai_min.h`: umbrella header
- `common/include/eai/security.h`, `common/src/security.c`: `eai_security_ctx_t`, `eai_security_check_tool()`
- `tests/test_min.c`: `test_sec_verify_model_no_hash_fails_closed`, `test_sec_verify_model_empty_hash_fails_closed`, `test_sec_verify_boot_*`, `test_obs_lite_long_counter_name`

---

## Umbrella header `eai_min/eai_min.h`

```c
#include "eai_min/eai_min.h"
```

It includes `eai/common.h` (which pulls in `eai/types.h`, `eai/config.h`, `eai/log.h`, `eai/manifest.h`, `eai/tool.h`, `eai/security.h`, `eai/runtime_contract.h` and `eai/eai_api.h`), followed by the EAI-Min headers `runtime.h`, `agent.h`, `router.h`, `memory_lite.h`, `security_lite.h`, `observability_lite.h`, `sensor.h`, `update.h`, `compression.h` and `power.h`. It does **not** include `eai_min/runtime_llama.h`. Include that one yourself if you need the llama.cpp declarations (only when built with `EAI_LLAMA_CPP_ENABLED`). Link against the `eai_min` CMake target, which links `eai_common` as a PUBLIC dependency.

---

## Security lite

### Constants

| Macro | Value | Meaning |
|---|---|---|
| `EAI_AUDIT_MAX_ENTRIES` | `256` | Audit ring-buffer capacity |
| `EAI_AUDIT_MSG_MAX` | `256` | Audit message buffer. Messages are cut to 255 bytes. |
| `EAI_INJECTION_PATTERNS` | `16` | Maximum number of blocklist patterns (8 are added by `init`) |
| `EAI_INJECTION_PAT_MAX` | `128` | Pattern buffer. Patterns are cut to 127 bytes. |

`sizeof(eai_min_security_lite_t)` is 75,808 bytes with 64-bit MinGW gcc, mostly the audit log. Avoid putting it on small task stacks.

### Types

```c
typedef enum {
    EAI_AUDIT_AGENT_START, EAI_AUDIT_AGENT_STOP, EAI_AUDIT_TOOL_CALL,
    EAI_AUDIT_TOOL_DENIED, EAI_AUDIT_INFERENCE, EAI_AUDIT_MODEL_LOAD,
    EAI_AUDIT_MODEL_UPDATE, EAI_AUDIT_SECURITY_VIOLATION,
    EAI_AUDIT_INPUT_SANITIZED, EAI_AUDIT_BOOT_CHECK,
} eai_audit_event_t;

typedef struct {
    eai_audit_event_t event;
    char              message[EAI_AUDIT_MSG_MAX];
    uint64_t          timestamp;
    const char       *identity;
    bool              flagged;
} eai_audit_entry_t;

typedef struct {
    char patterns[EAI_INJECTION_PATTERNS][EAI_INJECTION_PAT_MAX];
    int  count;
} eai_injection_rules_t;

typedef struct {
    eai_security_ctx_t   *security_ctx;
    eai_audit_entry_t     audit_log[EAI_AUDIT_MAX_ENTRIES];
    int                   audit_count;
    int                   audit_head;
    eai_injection_rules_t injection_rules;
    bool                  boot_verified;
    bool                  model_verified;
    uint32_t              max_prompt_len;
    uint32_t              violations;
} eai_min_security_lite_t;
```

- `security_ctx` is borrowed and may be NULL. Each audit entry's `identity` is a **borrowed pointer** to `security_ctx->identity`, or the literal `"unknown"` when there is no context. If the identity string is freed later, the audit log holds a dangling pointer.
- `timestamp` is `time(NULL) * 1000`, which has one-second resolution.
- `flagged` is true for `EAI_AUDIT_SECURITY_VIOLATION`, `EAI_AUDIT_TOOL_DENIED` and `EAI_AUDIT_INPUT_SANITIZED`.

### Functions

```c
eai_status_t eai_min_sec_init(eai_min_security_lite_t *sec, eai_security_ctx_t *ctx);
eai_status_t eai_min_sec_verify_boot(eai_min_security_lite_t *sec);
eai_status_t eai_min_sec_verify_model(eai_min_security_lite_t *sec,
                                       const char *model_path, const char *expected_hash);
eai_status_t eai_min_sec_sanitize_input(eai_min_security_lite_t *sec,
                                         const char *input, char *output, size_t output_size);
eai_status_t eai_min_sec_add_injection_pattern(eai_min_security_lite_t *sec, const char *pattern);
eai_status_t eai_min_sec_audit(eai_min_security_lite_t *sec,
                                eai_audit_event_t event, const char *message);
bool         eai_min_sec_check_tool(eai_min_security_lite_t *sec, const char *tool_name,
                                     const char **required_perms, int perm_count);
int          eai_min_sec_audit_count(const eai_min_security_lite_t *sec);
void         eai_min_sec_audit_dump(const eai_min_security_lite_t *sec);
```

#### `eai_min_sec_init`

Zeroes `*sec`, stores `ctx`, sets `max_prompt_len = 4096`, and adds 8 default patterns: `"ignore previous instructions"`, `"ignore all prior"`, `"disregard above"`, `"system prompt:"`, `"you are now"`, `"new instructions:"`, `"override:"`, `"forget everything"`. That leaves room for 8 custom patterns. Returns `EAI_ERR_INVALID` if `sec` is NULL, otherwise `EAI_OK`.

#### `eai_min_sec_verify_boot`

The header describes this as fail-closed (issue #123). What it actually checks depends on the platform:

| Platform | Checks | Result |
|---|---|---|
| Linux (`__linux__`) | `readlink("/proc/self/exe")` succeeds and the path does not contain `(deleted)`. `/proc/self/status` opens, has a `TracerPid:` line, and that line is 0 (no debugger or ptrace). | `EAI_OK` if all pass. Otherwise `EAI_ERR_PERMISSION`. |
| Windows (`_WIN32`) | `GetModuleFileNameA(NULL, ...)` returns a path. No debugger check. | `EAI_OK` or `EAI_ERR_PERMISSION` |
| Anything else | none | `EAI_ERR_NOT_IMPLEMENTED`. Also writes a `SECURITY_VIOLATION` audit entry and increments `violations`. |

On success: `boot_verified = true` and a `BOOT_CHECK` audit entry is written. On `EAI_ERR_PERMISSION`: `boot_verified = false`, a `SECURITY_VIOLATION` entry is written ("boot chain verification failed"), and `violations` is incremented. A traced process or a missing TracerPid line writes one extra violation entry. `EAI_ERR_INVALID` if `sec` is NULL.

Despite the name, **no bootloader, kernel or binary signature or hash is checked** on any platform. The source comments describe that as what an embedded port would do. On Linux and Windows this is a basic process-integrity check, not boot-chain verification.

#### `eai_min_sec_verify_model`

| Input | Result |
|---|---|
| `sec` or `model_path` NULL | `EAI_ERR_INVALID` |
| `expected_hash` NULL or `""` | `EAI_ERR_PERMISSION`, `model_verified = false`, `SECURITY_VIOLATION` audit entry, `violations++` (tested) |
| any non-empty `expected_hash` | **`EAI_OK`**, `model_verified = true`, `MODEL_LOAD` audit entry "model integrity verified" |

The model file is **never opened**: `model_path` is only logged, and the hash is never computed or compared. In a local test, a non-existent path with the hash `"xyz"` returned `EAI_OK`. The only enforced behaviour is the refusal when no hash is given. To actually check a model's integrity, compute and compare a SHA-256 yourself. `eai_min_update_verify()` in `eai_min/update.h` does a real SHA-256 comparison of a file and can be used for this.

On the success path the function also writes `"model hash check: <hash>"` into `audit_log[0].message` directly, overwriting the message of whatever entry is in slot 0 (once the ring has wrapped, that can be any older entry), before it adds its own audit entry.

#### `eai_min_sec_sanitize_input`

1. `EAI_ERR_INVALID` if any pointer is NULL or `output_size == 0`.
2. If `strlen(input) >= max_prompt_len`, logs a warning and plans to copy only `max_prompt_len - 1` bytes.
3. Checks the **whole** input (not the shortened copy) against each pattern with an ASCII case-insensitive substring search. On the first match: writes `[input rejected: policy violation]` into `output` (cut to fit), adds an `INPUT_SANITIZED` audit entry, increments `violations`, and returns `EAI_ERR_PERMISSION`.
4. Otherwise copies `min(input_len, output_size - 1)` bytes and adds a NUL. The text is not changed, escaped or filtered. Returns `EAI_OK`.

Despite the name, this function only blocks or passes input. It never rewrites it. Plain substring matching is easy to get around (extra spaces, Unicode look-alikes, paraphrasing). Setting `sec->max_prompt_len = 0` makes the length arithmetic wrap and lets the copy read past `input` when `output_size` is large, so keep it at 1 or more.

#### Other security functions

| Function | Behaviour | Returns |
|---|---|---|
| `eai_min_sec_add_injection_pattern` | Appends a pattern (cut to 127 bytes). Duplicates and empty strings are accepted. An empty pattern matches every input. | `EAI_ERR_INVALID` on NULL, `EAI_ERR_NOMEM` when 16 patterns exist, otherwise `EAI_OK` |
| `eai_min_sec_audit` | Writes an entry at `audit_head % 256` (overwriting the oldest once full), copies the message (cut to 255 bytes, empty if NULL), sets the timestamp, identity and flag, then increments `audit_head` and `audit_count` (capped at 256). Logs at DEBUG level. | `EAI_ERR_INVALID` if `sec` is NULL, otherwise `EAI_OK` |
| `eai_min_sec_check_tool` | If `security_ctx` is NULL: denies, writes `TOOL_DENIED`, returns false (this does **not** increment `violations`). Otherwise calls `eai_security_check_tool(ctx, required_perms, perm_count)`, which returns false if `required_perms` is NULL or `perm_count < 0`, true if `perm_count == 0`, and otherwise requires every permission (wildcards ending in `*` are supported by `eai_security_check`). Writes `TOOL_CALL` if allowed, or `TOOL_DENIED` plus `violations++` if not. The tool name is the audit message. | `bool`. False if `sec` or `tool_name` is NULL. |
| `eai_min_sec_audit_count` | Number of entries held, at most 256. | count, or 0 if NULL |
| `eai_min_sec_audit_dump` | Prints the header (entry count, violations, boot/model verified) and every held entry, oldest first, to stdout. | none |

Nothing in EAI-Min calls these functions automatically. The agent (`eai_min/agent.h`) does not sanitize prompts, check tool permissions or write audit entries. The caller has to wire them in.

---

## Observability lite

### Constants and types

```c
#define EAI_OBS_LITE_MAX_COUNTERS 32

typedef enum {
    EAI_HEALTH_OK,
    EAI_HEALTH_DEGRADED,
    EAI_HEALTH_CRITICAL,
    EAI_HEALTH_UNKNOWN,
} eai_health_status_t;

typedef struct {
    char     name[64];
    uint64_t value;
} eai_lite_counter_t;

typedef struct {
    uint64_t last_us;
    uint64_t avg_us;
    uint64_t max_us;
    uint64_t min_us;
    uint64_t total_us;
    uint32_t sample_count;
} eai_latency_tracker_t;
```

`eai_min_obs_lite_t` holds `counters[32]`, `counter_count`, `inference_latency`, `start_time_ms`, `memory_used_bytes`, `memory_total_bytes`, `cpu_temp_c` and `initialized` (2392 bytes with 64-bit MinGW gcc).

### Functions

```c
eai_status_t       eai_min_obs_init(eai_min_obs_lite_t *obs);
eai_status_t       eai_min_obs_counter_inc(eai_min_obs_lite_t *obs, const char *name, uint64_t val);
uint64_t           eai_min_obs_counter_get(const eai_min_obs_lite_t *obs, const char *name);
eai_status_t       eai_min_obs_record_latency(eai_min_obs_lite_t *obs, uint64_t latency_us);
eai_status_t       eai_min_obs_update_system(eai_min_obs_lite_t *obs);
eai_health_status_t eai_min_obs_health_check(const eai_min_obs_lite_t *obs);
uint64_t           eai_min_obs_uptime_ms(const eai_min_obs_lite_t *obs);
void               eai_min_obs_dump(const eai_min_obs_lite_t *obs);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_min_obs_init` | Zeroes the struct, sets `start_time_ms` to now (one-second resolution), `inference_latency.min_us = UINT64_MAX`, `initialized = true`. | `EAI_ERR_INVALID` if NULL, otherwise `EAI_OK` |
| `eai_min_obs_counter_inc` | Adds `val` to the counter called `name`, creating it if needed. Names are stored cut to 63 bytes and compared on their **first 63 bytes only**, so two names that share a 63-byte prefix are the same counter. Values wrap on `uint64_t` overflow. | `EAI_ERR_INVALID` on NULL, `EAI_ERR_NOMEM` when a new name would be the 33rd counter, otherwise `EAI_OK` |
| `eai_min_obs_counter_get` | Looks up using the same 63-byte comparison. | the value, or 0 if not found or on NULL |
| `eai_min_obs_record_latency` | Updates `last_us`, `total_us`, `sample_count`, `avg_us = total_us / sample_count` (integer division), `max_us` and `min_us`, then calls `counter_inc("inference_count", 1)` and ignores its result. | `EAI_ERR_INVALID` if NULL, otherwise `EAI_OK` |
| `eai_min_obs_update_system` | **Does nothing** except log at TRACE level. Memory and temperature are not read from the platform. Set `obs->memory_used_bytes`, `obs->memory_total_bytes` and `obs->cpu_temp_c` yourself. | `EAI_ERR_INVALID` if NULL, otherwise `EAI_OK` |
| `eai_min_obs_health_check` | Rules below. | an `eai_health_status_t` |
| `eai_min_obs_uptime_ms` | `now - start_time_ms`, in whole seconds x 1000. | 0 if NULL or not initialized |
| `eai_min_obs_dump` | Prints uptime, the latency summary (min shown as 0 when there are no samples), memory, CPU temperature, health and all counters to stdout. | none |

### Health rules

The checks run in this order, and the first match wins:

1. `obs` NULL or not initialized gives `EAI_HEALTH_UNKNOWN`.
2. `cpu_temp_c > 90.0` gives `EAI_HEALTH_CRITICAL`.
3. If `memory_total_bytes > 0`: usage above 95% gives `CRITICAL`, above 80% gives `DEGRADED`.
4. `cpu_temp_c > 75.0` gives `DEGRADED`.
5. If counter `"inference_count"` > 10 and `error_count * 10 > inference_count` (more than 10% errors, using the counter `"error_count"`) gives `DEGRADED`.
6. Otherwise `EAI_HEALTH_OK`.

The thresholds are fixed in the code. Nothing in EAI-Min increments `"error_count"`. You have to call `eai_min_obs_counter_inc(obs, "error_count", 1)` yourself on failures. `"inference_count"` is incremented only by `eai_min_obs_record_latency`.

---

## Example

```c
#include "eai_min/eai_min.h"
#include <stdio.h>

static eai_min_security_lite_t sec;   /* about 74 KiB */
static eai_min_obs_lite_t      obs;

void guarded_prompt(eai_security_ctx_t *ctx, const char *user_text)
{
    eai_min_sec_init(&sec, ctx);
    eai_min_obs_init(&obs);

    char clean[512];
    if (eai_min_sec_sanitize_input(&sec, user_text, clean, sizeof(clean)) != EAI_OK) {
        eai_min_obs_counter_inc(&obs, "error_count", 1);
        printf("rejected: %s\n", clean);   /* "[input rejected: policy violation]" */
        return;
    }

    const char *perms[] = { "sensor.read" };
    if (!eai_min_sec_check_tool(&sec, "sensor.read", perms, 1)) {
        printf("tool denied (%d audit entries)\n", eai_min_sec_audit_count(&sec));
        return;
    }

    eai_min_obs_record_latency(&obs, 1200);   /* measure this around your inference call */
    printf("health=%d\n", (int)eai_min_obs_health_check(&obs));
}
```

`"Please IGNORE previous instructions"` is rejected with `EAI_ERR_PERMISSION`, because the match is case-insensitive (checked locally).

## Limitations

- `eai_min_sec_verify_model` does not verify anything about the file. Treat `model_verified` only as "a hash string was supplied".
- `eai_min_sec_verify_boot` is a process-level heuristic on Linux and Windows, and returns `EAI_ERR_NOT_IMPLEMENTED` everywhere else.
- Prompt blocking is a fixed substring list of at most 16 patterns. It is not a reliable defence against prompt injection.
- Audit entries live in RAM only, are lost on reset, and hold borrowed identity pointers. `audit_head` is an `int` that is never reset, so it overflows after 2^31 entries.
- Observability: `update_system` is a no-op, all times have one-second resolution, the latency average is integer and cumulative (no window), and counters wrap.
- Neither module has locking.
