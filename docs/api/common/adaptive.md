# common: adaptive data stores (preferences, feedback, training samples)

`common/include/eai/adaptive.h` provides the data structures behind eAI's
"adaptive / personalised" features. There are four parts: a weighted
key/value **preference store** with time decay and save/load to a text file;
a fixed-size ring buffer of **feedback** scores; a ring buffer of
**training samples** (input/target text pairs); and an
**adaptive configuration** struct with defaults. Everything lives in
caller-owned, fixed-size structs. Nothing allocates heap memory, and only the
preference store touches the file system. No training happens in this module:
it only stores data that a runtime's `train_step` hook (see `runtime_contract.h`)
or `framework/src/adaptive.c` could use. The CMake option `EAI_BUILD_ADAPTIVE`
is declared but has no effect (see [Build option](#build-option-eai_build_adaptive)).

## Source files

- `common/include/eai/adaptive.h`
- `common/src/adaptive.c`
- Users in-tree: `common/src/config.c` (`eai_config_t.adaptive`,
  `adaptive.*` config keys), `min/src/agent.c` (`eai_feedback_avg_score`),
  `framework/src/orchestrator.c` (`eai_pref_set`)
- Tests: `tests/test_adaptive.c` (28 cases, including save/load round-trips,
  corrupt-record handling, NaN guards and save-failure safety)

`adaptive.h` is not included by `eai/common.h`, so include it directly. It
has no `extern "C"` guard.

## Limits and memory footprint

| Macro | Value | Applies to |
|---|---:|---|
| `EAI_PREF_MAX_ENTRIES` | 256 | preference store capacity |
| `EAI_PREF_KEY_MAX` | 64 | key buffer (63 chars + NUL) |
| `EAI_PREF_VALUE_MAX` | 512 | value buffer (511 chars + NUL) |
| `EAI_FEEDBACK_MAX` | 512 | feedback ring size |
| `EAI_TRAINING_BUF_MAX` | 256 | training ring size |
| `EAI_TRAINING_TEXT_MAX` | 1024 | each of `input_text` / `target_text` |

The structs are large. On x86_64 MinGW: `eai_preference_store_t` is 153,864
bytes, `eai_feedback_buffer_t` is 143,368 bytes, and `eai_training_buffer_t`
is 528,392 bytes. Give them static or heap storage, not small stacks.

## Preference store

```c
typedef enum { EAI_PREF_STRING, EAI_PREF_INT, EAI_PREF_FLOAT,
               EAI_PREF_BOOL, EAI_PREF_JSON } eai_preference_type_t;

typedef struct {
    char                   key[EAI_PREF_KEY_MAX];
    char                   value[EAI_PREF_VALUE_MAX];
    eai_preference_type_t  type;
    float                  weight;      /* 0.0 - 1.0, higher = more important */
    float                  decay_rate;  /* per-day decay multiplier (0.0 - 1.0) */
    uint64_t               timestamp;   /* Unix timestamp of last update */
} eai_preference_t;

typedef struct {
    eai_preference_t entries[EAI_PREF_MAX_ENTRIES];
    int              count;
    char             storage_path[256];
} eai_preference_store_t;

eai_status_t eai_pref_init(eai_preference_store_t *store, const char *storage_path);
eai_status_t eai_pref_set(eai_preference_store_t *store, const char *key, const char *value,
                           eai_preference_type_t type, float weight);
const char  *eai_pref_get(const eai_preference_store_t *store, const char *key);
float        eai_pref_get_weight(const eai_preference_store_t *store, const char *key);
eai_status_t eai_pref_delete(eai_preference_store_t *store, const char *key);
eai_status_t eai_pref_decay(eai_preference_store_t *store, float elapsed_days);
eai_status_t eai_pref_save(const eai_preference_store_t *store);
eai_status_t eai_pref_load(eai_preference_store_t *store);
void         eai_pref_clear(eai_preference_store_t *store);
int          eai_pref_count(const eai_preference_store_t *store);
```

Values are always stored as strings. `type` is a tag for the caller; the
store never parses or converts the value.

### Behaviour

| Function | Behaviour and errors |
|---|---|
| `eai_pref_init` | Zeroes the store and copies `storage_path` (silently truncated to 255 chars). `storage_path` may be NULL, in which case save and load return `EAI_ERR_INVALID`. `EAI_ERR_INVALID` if `store` is NULL. |
| `eai_pref_set` | Inserts or updates. Returns `EAI_ERR_INVALID` (store unchanged) if: `store` is NULL or `count` is outside `0..256`; `key`/`value` is NULL; `type` is not a valid enumerator; `weight` is NaN, infinite or outside `[0.0, 1.0]`; `strlen(key) >= 64` or `strlen(value) >= 512` (rejected, **not truncated**); `key` contains `'|'`, `'\n'` or `'\r'`; `value` contains `'\n'` or `'\r'`. `'|'` **is** allowed in values, and empty keys and values are accepted. Updating an existing key replaces value, type, weight and timestamp but **keeps** its `decay_rate`. A new key gets `decay_rate = 0.98` and `timestamp = time(NULL)`. |
| (eviction) | When the store holds 256 entries and the key is new, the entry with the lowest weight is overwritten (on ties, the earliest index). This happens even if the new weight is lower than every existing weight. |
| `eai_pref_get` | Pointer to the stored value, or NULL if the key is not found or the arguments are invalid. The pointer goes into the store: a later `set`, `delete`, `decay`, `load` or eviction can change it or make it point to a different entry. |
| `eai_pref_get_weight` | The weight, or `0.0f` if not found or invalid. Not found and weight 0 look the same. |
| `eai_pref_delete` | Removes the entry and shifts later entries down, preserving order. `EAI_ERR_NOT_FOUND` if absent, `EAI_ERR_INVALID` on bad arguments. |
| `eai_pref_decay` | `EAI_ERR_INVALID` if the store is invalid or `elapsed_days` is NaN or infinite; the store is unchanged in that case. `elapsed_days <= 0` is a no-op that returns `EAI_OK`. Otherwise every weight becomes `weight * powf(decay_rate, elapsed_days)`, and entries with a resulting weight below `0.01f` are removed. Order is kept. |
| `eai_pref_clear` | Sets `count = 0`. Entry bytes are not wiped. |
| `eai_pref_count` | `count`, or 0 for an invalid store. |

Decay is never automatic. `eai_adaptive_config_t.preference_decay_days` is
not read by any `eai_pref_*` function; the caller decides when to call
`eai_pref_decay()` and with how many days. As observed, there is also no API
to set an entry's `decay_rate`: it is 0.98 for entries created by
`eai_pref_set()`, or whatever value a loaded file supplied.

### On-disk format

`eai_pref_save()` writes one line per entry, in store order:

```
key|value|type|weight|decay\n
```

written with `fprintf("%s|%s|%d|%.6f|%.6f\n", ...)`. For example:

```
theme|dark|0|0.900000|0.980000
filter|error|warn|4|1.000000|0.980000
```

The second line shows a value containing `'|'`. On load, the key ends at the
**first** `'|'` and the last three `'|'`-separated fields are numeric, so
everything in between is the value. `type` is the integer enum value
(`EAI_PREF_JSON` is 4). Timestamps are **not** saved; every loaded entry gets
`timestamp = time(NULL)` at load time. Weights and decay rates are written
with 6 decimal places, so they round-trip only to that precision.

**Saving (`eai_pref_save`)**

- `EAI_ERR_INVALID` if the store is NULL, `count` is out of range, or
  `storage_path` is empty. Also `EAI_ERR_INVALID` if `"<path>.<pid>.tmp"` does
  not fit in the internal buffer (path length plus 24).
- Writes to `"<storage_path>.<pid>.tmp"` (pid from `getpid()`/`_getpid()`, or
  0 on targets without processes) and then `rename()`s it over
  `storage_path`. A failed write or close removes the temp file and returns
  `EAI_ERR_IO` without touching the existing file.
- On POSIX the rename replaces the file atomically. On Windows the code calls
  `remove(storage_path)` first, because `rename()` cannot replace an existing
  file there. A crash between the two calls can leave no preference file.
- There is no `fsync`, so durability after power loss depends on the OS.
- There is no locking between processes. Two processes saving to the same
  path each write their own temp file, and the last rename wins.

**Loading (`eai_pref_load`)**

- `EAI_ERR_INVALID` if `store` is NULL or `storage_path` is empty.
  `EAI_ERR_IO` if the file cannot be opened.
- The whole file is first read through once. If a read error occurs, it
  returns `EAI_ERR_IO` and leaves the existing entries untouched. Only then
  is `count` reset to 0 and the file parsed, so a successful load
  **replaces** the store's contents.
- Lines are read into a 1024-byte buffer. A line whose content is 1023 bytes
  or longer (not counting the newline) is drained and skipped, not split into
  a second record. Real records are at most about 600 bytes (63-byte key,
  511-byte value and three numbers), so only corrupt lines reach this limit.
- Trailing `\n`/`\r` are stripped, so CRLF files load. A record with any other
  `'\r'` is skipped.
- A record is **skipped** (and the load still returns `EAI_OK`) when: there is
  no `'|'`; there are not three numeric fields after the key; a number fails
  to parse fully (trailing junk, empty field, integer overflow); `type` is not
  0..4; `weight` or `decay` is NaN, infinite, or outside `[0.0, 1.0]`; or the
  key is over 63 bytes or the value over 511 bytes.
- At most 256 records are loaded. Further lines are ignored without an error.
- Duplicate keys in the file are not merged: both records are loaded, and
  `eai_pref_get()` returns the first.
- `EAI_ERR_IO` is also returned for a read error during the second pass or a
  failing `fclose`. A read error during the second pass leaves the store
  partly loaded.

## Feedback buffer

```c
typedef struct {
    uint32_t input_hash;
    uint32_t output_hash;
    float    score;        /* -1.0 (bad) to +1.0 (good) */
    char     context[256];
    uint64_t timestamp;
} eai_feedback_t;

typedef struct {
    eai_feedback_t entries[EAI_FEEDBACK_MAX];
    int            count;
    int            head;    /* ring buffer write position */
} eai_feedback_buffer_t;

eai_status_t eai_feedback_init(eai_feedback_buffer_t *buf);
eai_status_t eai_feedback_record(eai_feedback_buffer_t *buf, float score, const char *context,
                                  uint32_t input_hash, uint32_t output_hash);
int          eai_feedback_get_recent(const eai_feedback_buffer_t *buf, eai_feedback_t *out, int max_count);
float        eai_feedback_avg_score(const eai_feedback_buffer_t *buf, int recent_n);
void         eai_feedback_clear(eai_feedback_buffer_t *buf);
```

- `eai_feedback_record`: `EAI_ERR_INVALID` if the buffer is NULL or corrupt
  (`count` outside `0..512` or `head` outside `0..511`), or if `score` is NaN,
  infinite or outside `[-1.0, 1.0]`. Otherwise it writes at `head`, copies
  `context` (truncated to 255 chars; NULL gives `""`), stamps `time(NULL)`,
  and advances `head`. Once 512 entries exist, the oldest is overwritten.
  `input_hash`/`output_hash` are stored as given; this module does not hash
  anything.
- `eai_feedback_get_recent`: copies up to `max_count` entries, **newest
  first**, into `out` (which must have room for `max_count`). It returns the
  number copied, or 0 on invalid arguments or `max_count <= 0`.
- `eai_feedback_avg_score`: mean score of the newest `min(count, recent_n)`
  entries. Returns `0.0f` when the buffer is empty, invalid or
  `recent_n <= 0`, which cannot be told apart from a true average of 0.
  `min/src/agent.c` uses `eai_feedback_avg_score(agent->feedback, 10)`.
- `eai_feedback_clear`: resets `count` and `head`.

## Training sample buffer

```c
typedef struct {
    char     input_text[EAI_TRAINING_TEXT_MAX];
    char     target_text[EAI_TRAINING_TEXT_MAX];
    float    feedback_score;
    float    weight;
    uint64_t timestamp;
} eai_training_sample_t;

eai_status_t eai_training_buf_init(eai_training_buffer_t *buf);
eai_status_t eai_training_buf_add(eai_training_buffer_t *buf, const char *input,
                                   const char *target, float score);
int          eai_training_buf_get_batch(const eai_training_buffer_t *buf,
                                        eai_training_sample_t *out, int max_count);
void         eai_training_buf_clear(eai_training_buffer_t *buf);
int          eai_training_buf_count(const eai_training_buffer_t *buf);
```

- `eai_training_buf_add`: `EAI_ERR_INVALID` if the buffer is NULL or corrupt,
  `input`/`target` is NULL, or `score` is NaN or infinite. Unlike feedback,
  the score is **not** range-limited (5.0 is accepted). Both texts are
  silently truncated to 1023 chars. `weight` is set to `score` if
  `score > 0`, otherwise `0.1`. The ring holds 256 samples and overwrites the
  oldest.
- `eai_training_buf_get_batch`: copies up to `max_count` samples, newest
  first, and returns the count (0 on invalid input).
- `eai_training_buf_count` / `eai_training_buf_clear`: as named.
- Each `eai_training_sample_t` is about 2 KB. Size `out` arrays with that in
  mind.

## Adaptive configuration

```c
typedef struct {
    bool     enable_learning;
    bool     enable_preferences;
    float    learning_rate;
    int      lora_rank;
    float    preference_decay_days;
    uint32_t max_training_memory_mb;
    bool     train_during_idle;
    uint32_t max_training_steps_per_cycle;
} eai_adaptive_config_t;

eai_status_t eai_adaptive_config_defaults(eai_adaptive_config_t *cfg);
```

| Field | Default |
|---|---|
| `enable_learning` | `true` |
| `enable_preferences` | `true` |
| `learning_rate` | `0.0001f` |
| `lora_rank` | `8` |
| `preference_decay_days` | `30.0f` |
| `max_training_memory_mb` | `512` |
| `train_during_idle` | `true` |
| `max_training_steps_per_cycle` | `100` |

`eai_config_init()` (`config.c`) calls `eai_adaptive_config_defaults()` for
`eai_config_t.adaptive`. The config file loader recognises
`adaptive.enabled` (sets both `enable_learning` and `enable_preferences`),
`adaptive.learning_rate`, `adaptive.lora_rank`,
`adaptive.preference_decay_days`, `adaptive.max_training_memory_mb` and
`adaptive.train_during_idle`. As observed, it has no key for
`max_training_steps_per_cycle`. Values are parsed with `atof`/`atoi` and are
not range-checked. The functions in `adaptive.c` do not read this struct; it
is configuration for higher layers.

## Build option `EAI_BUILD_ADAPTIVE`

The top-level `CMakeLists.txt` declares
`option(EAI_BUILD_ADAPTIVE "Enable adaptive/personalized AI features" ON)`.
As observed, **no CMake file or source file reads it**: `common/CMakeLists.txt`
always compiles `src/adaptive.c` into `eai_common`, and no
`EAI_BUILD_ADAPTIVE` compile definition exists. Setting it to `OFF` changes
nothing in the build.

## Thread safety

None of these structures are locked. Every mutating call (`set`, `delete`,
`decay`, `load`, `record`, `add`, `clear`) needs external synchronisation
against concurrent readers. Pointers returned by `eai_pref_get()` are
invalidated by those calls.

## Example

Based on `tests/test_adaptive.c`:

```c
#include <stdio.h>
#include "eai/adaptive.h"

static eai_preference_store_t prefs;     /* ~150 KB: keep off the stack */
static eai_feedback_buffer_t  feedback;

int demo(void)
{
    eai_pref_init(&prefs, "prefs.dat");
    if (eai_pref_load(&prefs) != EAI_OK) {
        /* first run: file missing -> EAI_ERR_IO, store still empty */
    }

    eai_pref_set(&prefs, "theme", "dark", EAI_PREF_STRING, 0.9f);       /* EAI_OK */
    eai_pref_set(&prefs, "filter", "error|warn", EAI_PREF_STRING, 0.5f);/* '|' ok in value */
    if (eai_pref_set(&prefs, "bad", "a\nb", EAI_PREF_STRING, 0.5f) != EAI_ERR_INVALID)
        return 1;                                                         /* newline rejected */

    eai_pref_decay(&prefs, 1.0f);           /* theme weight -> 0.9 * 0.98 */
    if (eai_pref_save(&prefs) != EAI_OK) return 1;

    eai_feedback_init(&feedback);
    eai_feedback_record(&feedback, 1.0f, "good answer", 0, 0);
    eai_feedback_record(&feedback, -0.5f, NULL, 0, 0);
    printf("avg=%.2f\n", eai_feedback_avg_score(&feedback, 10));        /* 0.25 */
    return 0;
}
```

## Limitations

- The store is a linear-scan array: lookups are O(n) over up to 256 entries.
- There is no per-entry `decay_rate` setter, and decay is never automatic.
- Timestamps are not persisted.
- Corrupt records are skipped silently. The load returns `EAI_OK` and gives
  no count of skipped lines.
- On Windows, save is not atomic (remove followed by rename). There is no
  fsync and no cross-process lock.
- The feedback and training buffers live only in memory; there is no
  save/load for them.
- `EAI_BUILD_ADAPTIVE` has no effect.
- The built-in tools `preference.set`, `preference.get` and `feedback.record`
  (`common/src/tools_builtin.c`) do **not** use these stores. They only log
  and return canned JSON.
