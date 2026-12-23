# EAI-Framework: Memory, Observability, Adaptive Engine and the Umbrella Header

This page covers four support pieces of the EAI-Framework library (`eai_framework`):
a fixed-size namespaced key/value store with optional TTL and a text persistence file
(`eai_fw/memory.h`), an in-process metrics and trace-span recorder (`eai_fw/observability.h`),
a thin adaptive-learning wrapper that ties the common preference, feedback and training buffers
to a runtime and the framework policy (`eai_fw/adaptive.h`), and the umbrella header
`eai_fw/eai_framework.h`. A short reference for the federated-learning coordinator
(`eai_fw/federated.h`) is at the end. All of these are synchronous, use no locks, and keep their
state in caller-provided structs (the adaptive engine is the only one that allocates).

## Source files

| File | Content |
|---|---|
| `framework/include/eai_fw/memory.h`, `framework/src/memory.c` | Key/value memory with TTL and `memory.dat` persistence |
| `framework/include/eai_fw/observability.h`, `framework/src/observability.c` | Counters, gauges, trace spans |
| `framework/include/eai_fw/adaptive.h`, `framework/src/adaptive.c` | Framework adaptive engine (`eai_fw_adaptive_*`) |
| `framework/include/eai_fw/federated.h`, `framework/src/federated.c` | Federated round bookkeeping (`eai_fw_fed_*`) |
| `framework/include/eai_fw/eai_framework.h` | Umbrella include |
| `tests/test_framework.c` | Memory, observability and federated tests (named below) |

All are compiled into the `eai_framework` static library when the CMake option
`EAI_BUILD_FRAMEWORK` is `ON` (the default). On Unix the library links `m` privately; on Windows
it links `ws2_32` publicly.

---

## Umbrella header: `eai_fw/eai_framework.h`

Includes, in order: `eai/common.h`, `eai_fw/runtime_manager.h`, `orchestrator.h`, `connector.h`,
`memory.h`, `policy.h`, `observability.h`, `adaptive.h`, `federated.h`, `update_manager.h`,
`secure_boot.h`, `supply_chain.h`, `sensor_fusion.h`, `network_security.h`, `guardrails.h`.

It does **not** include `eai_fw/ekf.h`; include that header directly when you need the EKF.
The umbrella defines nothing of its own.

---

## Memory (`eai_fw/memory.h`)

### Types and limits

```c
#define EAI_FW_MEM_MAX_ENTRIES  1024
#define EAI_FW_MEM_KEY_MAX      128
#define EAI_FW_MEM_VALUE_MAX    2048
#define EAI_FW_MEM_NS_MAX       32

typedef struct {
    char     namespace_name[EAI_FW_MEM_NS_MAX];
    char     key[EAI_FW_MEM_KEY_MAX];
    char     value[EAI_FW_MEM_VALUE_MAX];
    uint64_t timestamp;
    uint32_t ttl_sec;     /* 0 = no expiry */
    bool     persistent;
} eai_fw_mem_entry_t;

typedef struct {
    eai_fw_mem_entry_t entries[EAI_FW_MEM_MAX_ENTRIES];
    int                count;
    const char        *storage_dir;
} eai_fw_memory_t;
```

`eai_fw_memory_t` is about 2.2 MB (1024 entries of ~2.2 KB each). Declare it `static` or allocate
it on the heap; `tests/test_framework.c` keeps it in a global for this reason.

### Functions

```c
eai_status_t eai_fw_mem_init(eai_fw_memory_t *mem, const char *storage_dir);
eai_status_t eai_fw_mem_set(eai_fw_memory_t *mem, const char *ns, const char *key,
                             const char *value, uint32_t ttl_sec);
const char  *eai_fw_mem_get(const eai_fw_memory_t *mem, const char *ns, const char *key);
eai_status_t eai_fw_mem_delete(eai_fw_memory_t *mem, const char *ns, const char *key);
int          eai_fw_mem_gc(eai_fw_memory_t *mem);
eai_status_t eai_fw_mem_save(const eai_fw_memory_t *mem);
eai_status_t eai_fw_mem_load(eai_fw_memory_t *mem);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_fw_mem_init` | Zeroes the store and keeps the `storage_dir` pointer (borrowed, may be NULL for memory-only use). | `EAI_OK`; `EAI_ERR_INVALID` if `mem` is NULL |
| `eai_fw_mem_set` | Validates, then updates the entry with the same `(ns, key)` or appends a new one. Sets `timestamp = time(NULL)`, `ttl_sec`, and `persistent = (ttl_sec == 0)`. When the store is full it first runs `eai_fw_mem_gc`. | `EAI_OK`; `EAI_ERR_INVALID` for bad input; `EAI_ERR_NOMEM` if full and GC freed nothing |
| `eai_fw_mem_get` | Linear search. Returns a pointer **into the store** (valid until the entry is updated, deleted or moved by delete/GC). | value, or NULL if missing/expired/NULL args |
| `eai_fw_mem_delete` | Removes the entry and shifts later entries down (`memmove`). | `EAI_OK`; `EAI_ERR_NOT_FOUND`; `EAI_ERR_INVALID` on NULL |
| `eai_fw_mem_gc` | Removes every entry whose TTL has expired. | number removed (0 for NULL) |
| `eai_fw_mem_save` | Writes all `persistent` entries to `<storage_dir>/memory.dat`, overwriting it. | `EAI_OK`; `EAI_ERR_INVALID` if `storage_dir` is NULL; `EAI_ERR_IO` if the file cannot be opened |
| `eai_fw_mem_load` | Reads `<storage_dir>/memory.dat` and calls `eai_fw_mem_set(..., ttl_sec = 0)` for each line, **merging** into the current contents. | `EAI_OK`; `EAI_ERR_IO` if it cannot be opened; `EAI_ERR_FORMAT` if any line was rejected (valid lines are still loaded); `EAI_ERR_INVALID` if `storage_dir` is NULL |

### Validation rules (`eai_fw_mem_set`)

From the header comment and code (`memory.c` lines 24-42), checked by
`test_fw_mem_long_namespace_and_key`, `test_fw_mem_value_bounds_and_nul_terminated` and
`test_fw_mem_delimiters_and_roundtrip`:

| Field | Length | Forbidden characters |
|---|---|---|
| `ns` | 1 .. 31 | `|`, `\n`, `\r` |
| `key` | 1 .. 127 | `|`, `\n`, `\r` |
| `value` | 0 .. 2047 | `\n`, `\r` (`|` is allowed) |

Oversized input is rejected, never truncated.

### TTL semantics

- `ttl_sec == 0`: never expires and is marked persistent (saved by `eai_fw_mem_save`).
- `ttl_sec > 0`: expires when `time(NULL) - timestamp > ttl_sec` (one-second resolution, strict
  `>`). Not persistent. Expired entries are hidden by `eai_fw_mem_get` but stay in the array
  (counted in `count`) until `eai_fw_mem_gc` runs, either explicitly or when a new key is added to
  a full store.
- Updating an entry re-evaluates persistence: `set(..., 60)` then `set(..., 0)` makes it
  persistent, the reverse makes it non-persistent
  (`test_fw_mem_update_to_no_ttl_is_saved`, `test_fw_mem_update_to_ttl_is_not_saved`).

### File format

`memory.dat` is one record per line: `ns|key|value\n`. The value is everything after the second
`|`, so values may contain `|`. On load: blank lines (`\n` or `\r\n`) are skipped; a trailing
`\r` is stripped (CRLF files load); lines longer than the internal buffer
(`NS_MAX + KEY_MAX + VALUE_MAX + 4` bytes), lines missing a separator, with an empty ns or key,
or rejected by `eai_fw_mem_set` (for example because the store is full) are counted and cause
`EAI_ERR_FORMAT` (`test_fw_mem_load_reports_rejected`). The path is built with
`snprintf(path, 512, "%s/memory.dat", storage_dir)`; a longer directory is silently truncated.
`eai_fw_mem_save` writes directly to the target (not atomic) and does not check `fprintf`/`fclose`
errors.

### Example (adapted from `tests/test_framework.c`)

```c
#include "eai_fw/memory.h"

static eai_fw_memory_t mem;   /* ~2.2 MB */

void remember(const char *dir)
{
    eai_fw_mem_init(&mem, dir);
    eai_fw_mem_set(&mem, "agent", "goal", "final", 0);     /* persistent */
    eai_fw_mem_set(&mem, "agent", "session", "abc", 60);   /* expires after 60 s, not saved */
    eai_fw_mem_save(&mem);                                 /* writes dir/memory.dat */

    eai_fw_mem_init(&mem, dir);
    if (eai_fw_mem_load(&mem) == EAI_OK) {
        const char *goal = eai_fw_mem_get(&mem, "agent", "goal");    /* "final" */
        const char *sess = eai_fw_mem_get(&mem, "agent", "session"); /* NULL */
        (void)goal; (void)sess;
    }
}
```

---

## Observability (`eai_fw/observability.h`)

### Types and limits

```c
#define EAI_OBS_MAX_METRICS   128
#define EAI_OBS_METRIC_NAME   64
#define EAI_OBS_MAX_SPANS     256
#define EAI_OBS_SPAN_NAME     64

typedef enum {
    EAI_METRIC_COUNTER,
    EAI_METRIC_GAUGE,
    EAI_METRIC_HISTOGRAM,
} eai_metric_type_t;

typedef struct {
    char              name[EAI_OBS_METRIC_NAME];
    eai_metric_type_t type;
    double            value;
    uint64_t          timestamp;
    const char       *labels;
} eai_metric_t;

typedef struct {
    char     name[EAI_OBS_SPAN_NAME];
    uint64_t start_us;
    uint64_t end_us;
    bool     active;
    const char *parent;
} eai_trace_span_t;

typedef struct {
    eai_metric_t     metrics[EAI_OBS_MAX_METRICS];
    int              metric_count;
    eai_trace_span_t spans[EAI_OBS_MAX_SPANS];
    int              span_count;
    bool             enabled;
    const char      *export_endpoint;
} eai_fw_observability_t;
```

`labels`, `export_endpoint` and `EAI_METRIC_HISTOGRAM` are declared but never set or read by the
implementation: there is no export, no labels and no histogram.

### Functions

```c
eai_status_t eai_fw_obs_init(eai_fw_observability_t *obs, bool enabled);
eai_status_t eai_fw_obs_counter_inc(eai_fw_observability_t *obs, const char *name, double val);
eai_status_t eai_fw_obs_gauge_set(eai_fw_observability_t *obs, const char *name, double val);
eai_status_t eai_fw_obs_span_start(eai_fw_observability_t *obs, const char *name, const char *parent);
eai_status_t eai_fw_obs_span_end(eai_fw_observability_t *obs, const char *name);
void         eai_fw_obs_dump_metrics(const eai_fw_observability_t *obs);
void         eai_fw_obs_dump_spans(const eai_fw_observability_t *obs);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_fw_obs_init` | Zeroes the struct and sets `enabled`. | `EAI_OK`; `EAI_ERR_INVALID` on NULL |
| `eai_fw_obs_counter_inc` | Finds or creates the metric named `name` and adds `val` (any double, negative included). Updates `timestamp = time(NULL)`. | `EAI_OK`; `EAI_ERR_NOMEM` when 128 metrics exist; `EAI_ERR_INVALID` if NULL **or disabled** |
| `eai_fw_obs_gauge_set` | Same lookup, sets `value = val`. | same |
| `eai_fw_obs_span_start` | Appends a new span with `start_us` = now. `parent` is stored as a borrowed pointer, not linked to another span. | `EAI_OK`; `EAI_ERR_NOMEM` when 256 spans have been started; `EAI_ERR_INVALID` if NULL or disabled |
| `eai_fw_obs_span_end` | Closes the most recently started *active* span with that name and logs its duration at DEBUG level. | `EAI_OK`; `EAI_ERR_NOT_FOUND`; `EAI_ERR_INVALID` if NULL or disabled |
| `eai_fw_obs_dump_metrics` / `eai_fw_obs_dump_spans` | Print to `stdout`. Spans print duration (0 while active), `(active)`/`(done)` and the parent string. | nothing |

Behaviour details:

- When `enabled` is false every recording call returns `EAI_ERR_INVALID` (not `EAI_OK`), so check
  `obs.enabled` before treating that as a programming error.
- Names longer than 63 characters are stored truncated, and lookup compares only the first 63
  characters, so repeated calls with the same long name hit the same entry
  (`test_observability_long_metric_name`, `test_observability_long_span_name`). Two different long
  names sharing their first 63 characters are merged. Short names that are prefixes of each other
  (`"req"`, `"requests"`) stay distinct (`test_observability_short_names_stay_distinct`).
- A metric's type is fixed when it is created; calling `counter_inc` on a gauge name (or the
  reverse) silently operates on the existing entry.
- Spans are never recycled: after 256 `span_start` calls the instance refuses new spans until
  `eai_fw_obs_init` is called again.
- Time source: `QueryPerformanceCounter` on Windows (monotonic), `gettimeofday` elsewhere (wall
  clock, can jump).

### Example (from `test_observability_counters`)

```c
eai_fw_observability_t obs;
eai_fw_obs_init(&obs, true);
eai_fw_obs_counter_inc(&obs, "events", 1.0);
eai_fw_obs_counter_inc(&obs, "events", 1.0);
eai_fw_obs_counter_inc(&obs, "events", 1.0);   /* obs.metrics[0].value == 3.0 */

eai_fw_obs_span_start(&obs, "infer", NULL);
/* ... work ... */
eai_fw_obs_span_end(&obs, "infer");
eai_fw_obs_dump_spans(&obs);
```

`eai_fw_observability_t` is about 36 KB; avoid placing it on small task stacks.

---

## Adaptive engine (`eai_fw/adaptive.h`)

The framework adaptive engine wraps the common adaptive module (`eai/adaptive.h`: preference
store, feedback ring buffer, training buffer, `eai_adaptive_config_t`) and drives on-device
training through the runtime's optional `train_step` op, subject to the framework policy.

### Type

```c
typedef struct {
    eai_preference_store_t *prefs;
    eai_feedback_buffer_t  *feedback;
    eai_training_buffer_t  *training;
    eai_runtime_t          *runtime;
    eai_fw_policy_t        *policy;
    eai_adaptive_config_t   config;
    uint32_t                cycles_run;
    float                   last_loss;
} eai_fw_adaptive_t;
```

### Functions

```c
eai_status_t eai_fw_adaptive_init(eai_fw_adaptive_t *adaptive,
                                   eai_runtime_t *runtime,
                                   eai_fw_policy_t *policy);
void         eai_fw_adaptive_shutdown(eai_fw_adaptive_t *adaptive);

bool         eai_fw_adaptive_should_train(const eai_fw_adaptive_t *adaptive,
                                           uint32_t available_ram_mb,
                                           float cpu_temp_c);
eai_status_t eai_fw_adaptive_run_training_cycle(eai_fw_adaptive_t *adaptive);
eai_status_t eai_fw_adaptive_update_preferences(eai_fw_adaptive_t *adaptive, float elapsed_days);
eai_status_t eai_fw_adaptive_record_feedback(eai_fw_adaptive_t *adaptive,
                                              float score, const char *context,
                                              const char *input, const char *output);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_fw_adaptive_init` | Zeroes the struct, stores `runtime` and `policy` (borrowed, both may be NULL), `calloc`s the preference store, feedback buffer and training buffer, initialises them (`eai_pref_init(prefs, NULL)`: no storage file) and loads `eai_adaptive_config_defaults()` into `config`. | `EAI_OK`; `EAI_ERR_INVALID` on NULL; `EAI_ERR_NOMEM` (buffers freed) |
| `eai_fw_adaptive_shutdown` | Frees the three buffers and sets the pointers to NULL. Safe to call twice. Does not touch runtime or policy. | nothing |
| `eai_fw_adaptive_should_train` | `true` only if: `config.enable_learning`; policy is NULL or `policy->allow_on_device_learning`; `available_ram_mb >= config.max_training_memory_mb` (default 512); `cpu_temp_c <= 80.0` (hard-coded); the training buffer has at least one sample. | `bool` |
| `eai_fw_adaptive_run_training_cycle` | See below. Does **not** call `should_train` itself. | `EAI_OK` (also when there are no samples); `EAI_ERR_INVALID` if `adaptive` or `runtime` is NULL; `EAI_ERR_UNSUPPORTED` if the runtime has no `train_step`; `EAI_ERR_NOMEM` |
| `eai_fw_adaptive_update_preferences` | `eai_pref_decay(prefs, elapsed_days)`. | status of `eai_pref_decay`; `EAI_ERR_INVALID` if no store |
| `eai_fw_adaptive_record_feedback` | Records `score`/`context` in the feedback buffer (input/output hashes stored as 0). If `score > 0.5` and both `input` and `output` are non-NULL, also adds `(input, output, score)` as a training sample. | `EAI_OK`; `EAI_ERR_INVALID` if `score` is not finite or outside [-1, 1]; error from `eai_training_buf_add` if the sample is rejected |

Training cycle (`adaptive.c` lines 80-135):

1. `max_steps` = `config.max_training_steps_per_cycle`, replaced by
   `policy->max_training_steps_per_cycle` whenever a policy is attached (even if that is 0).
2. Batch size = min(`max_steps`, samples in buffer, 32).
3. `eai_training_buf_get_batch()` copies the **newest** samples; it does not remove them, so the
   same samples are trained again on the next cycle unless new ones arrive or the buffer is cleared.
4. For each sample, `runtime->ops->train_step()` with `learning_rate` and `lora_rank` from
   `config`. Stops at the first failing step (logged as a warning; the cycle still returns `EAI_OK`).
5. `last_loss` = loss of the last successful step; `cycles_run++`.

The policy knobs `user_data_retention_days` and `allow_adapter_updates` are not consulted.
The orchestrator's `EAI_STEP_LEARN`, `EAI_STEP_FEEDBACK` and `EAI_STEP_PREFERENCE` steps call
into this engine when `orchestrator.adaptive` points at an `eai_fw_adaptive_t`.

There is no framework-level test of `eai_fw_adaptive_*`; `tests/test_adaptive.c` covers the common
buffers it builds on.

### Example

```c
#include "eai_fw/adaptive.h"

eai_status_t learn_once(eai_runtime_t *rt, eai_fw_policy_t *pol)
{
    eai_fw_adaptive_t ad;
    eai_status_t st = eai_fw_adaptive_init(&ad, rt, pol);
    if (st != EAI_OK) return st;

    eai_fw_adaptive_record_feedback(&ad, 0.9f, "chat", "hello", "Hi! How can I help?");

    if (eai_fw_adaptive_should_train(&ad, 1024 /* MB free */, 55.0f /* deg C */))
        st = eai_fw_adaptive_run_training_cycle(&ad);   /* EAI_ERR_UNSUPPORTED without train_step */

    eai_fw_adaptive_shutdown(&ad);
    return st;
}
```

---

## Federated learning API (`eai_fw/federated.h`)

Background on why federated training matters for eAI is in
[docs/track1/federated-learning-edge.md](../../track1/federated-learning-edge.md); that page does
not describe this API. What `federated.c` actually implements is round bookkeeping for a
coordinator: participant registration, round start, collecting per-device `(loss, samples)`
reports, and a sample-weighted average of the reported losses. **No model weights are exchanged
or averaged**, and the stored `runtime` pointer is not used by any function.

```c
eai_status_t eai_fw_fed_init(eai_fw_federated_t *fed, eai_fed_role_t role,
                              const eai_fed_config_t *config);
eai_status_t eai_fw_fed_set_runtime(eai_fw_federated_t *fed, eai_runtime_t *rt);
eai_status_t eai_fw_fed_add_participant(eai_fw_federated_t *fed, const char *device_id);
eai_status_t eai_fw_fed_remove_participant(eai_fw_federated_t *fed, const char *device_id);
eai_status_t eai_fw_fed_start_round(eai_fw_federated_t *fed);
eai_status_t eai_fw_fed_submit_update(eai_fw_federated_t *fed, const char *device_id,
                                       float loss, uint32_t samples);
eai_status_t eai_fw_fed_aggregate(eai_fw_federated_t *fed);
eai_status_t eai_fw_fed_apply_privacy(eai_fw_federated_t *fed, float *weights, int count);
bool         eai_fw_fed_round_complete(const eai_fw_federated_t *fed);
bool         eai_fw_fed_training_complete(const eai_fw_federated_t *fed);
void         eai_fw_fed_report(const eai_fw_federated_t *fed);
```

| Function | Key behaviour |
|---|---|
| `eai_fw_fed_init` | Copies `config`, or with NULL uses: `learning_rate` 0.001, `local_epochs` 5, `min_participants` 2, `max_rounds` 100, `target_loss` 0.01, privacy `epsilon` 1.0, `delta` 1e-5, disabled. Sets `privacy_budget = 10 * epsilon`, `global_loss = 1.0`. |
| `eai_fw_fed_add_participant` | Up to `EAI_FED_MAX_PARTICIPANTS` (32); IDs truncated to 63 chars. Duplicate ID: `EAI_ERR_INVALID`. Full: `EAI_ERR_NOMEM`. |
| `eai_fw_fed_remove_participant` | Marks inactive; the slot is never freed. `EAI_ERR_NOT_FOUND` if unknown. |
| `eai_fw_fed_start_round` | `EAI_ERR_INVALID` if active participants < `min_participants`; else `current_round++`, clears `submitted` for active participants, state `EAI_FED_TRAINING`. |
| `eai_fw_fed_submit_update` | Stores loss and sample count for an active participant (not gated on round state). `EAI_ERR_NOT_FOUND` otherwise. |
| `eai_fw_fed_aggregate` | `global_loss = sum(loss*samples) / sum(samples)` over active, submitted participants (`test_fed_aggregate_skips_removed_participant`). No submissions or zero samples: state `EAI_FED_ERROR`, `EAI_ERR_INVALID`. With privacy enabled adds `epsilon` to `cumulative_epsilon`. State `EAI_FED_COMPLETE`. |
| `eai_fw_fed_apply_privacy` | If privacy is enabled and budget remains, adds Box-Muller Gaussian noise with scale `1/epsilon` to each of `count` floats, using `rand()` (not a cryptographic RNG; `delta` is not used). `EAI_ERR_RESOURCE_BUDGET` when `cumulative_epsilon >= privacy_budget`. Returns `EAI_OK` untouched if privacy is disabled. |
| `eai_fw_fed_round_complete` | `true` when every active participant has submitted. |
| `eai_fw_fed_training_complete` | `true` when `current_round >= max_rounds`, `global_loss <= target_loss`, or (privacy enabled) the budget is spent. |
| `eai_fw_fed_report` | Prints state and a participant table to `stdout`. |

States `EAI_FED_PLANNING` and `EAI_FED_COLLECTING` are declared but never entered; the
participant role is stored but does not change behaviour. There is no networking: transport
between devices is up to the caller.

---

## Threading and ownership summary

| Module | Allocation | Borrowed pointers | Locking |
|---|---|---|---|
| Memory | none (caller struct, ~2.2 MB) | `storage_dir`; `get` returns pointer into store | none |
| Observability | none (~36 KB struct) | span `parent` | none |
| Adaptive | 3 `calloc` buffers, freed by `shutdown` | `runtime`, `policy` | none |
| Federated | none | `runtime` (unused) | none |

None of these modules is thread-safe as observed; serialise access per instance.

## Limitations

- Memory lookups are linear over up to 1024 entries; delete and GC shift the array.
- Memory persistence is a plain text file written in place, without fsync or atomic rename.
- Observability has no export path, histogram or labels despite the declared fields; on Windows
  `get_time_us` computes `counter * 1000000 / freq`, which can overflow 64 bits after long uptimes
  on high-frequency counters.
- The adaptive engine retrains on the same newest (at most 32) samples every cycle and uses a
  hard-coded 80 C temperature gate.
- Federated learning tracks losses only; no weights are aggregated.
