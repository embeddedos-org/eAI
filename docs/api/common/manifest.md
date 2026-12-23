# common: model manifest

A model manifest describes one model: its name, kind, the runtime backend
expected to run it, version, memory footprint, compatible CPU architectures,
an integrity hash, and fine-tuning metadata. `manifest.h` defines the
in-memory struct `eai_model_manifest_t` plus three functions: a loader for a
small line-based `key: value` text file, a validator, and a printer. The
runtime contract copies a manifest into `eai_runtime_t` when a model is
loaded. The loader reads only a handful of the struct's fields from disk.
Inputs, outputs, architectures and training metadata can only be set from C.
It is not a YAML parser.

(This page is about the C model manifest in `common/`. It is unrelated to
`docs/manifest.json`, the documentation index.)

## Source files

- `common/include/eai/manifest.h`
- `common/src/manifest.c`
- Consumers: `common/include/eai/runtime_contract.h` (`eai_runtime_load()`
  takes a manifest; `eai_runtime_t.manifest` holds a copy), `min/`,
  `framework/` runtime wrappers, `models/models.h`
  (`typedef eai_runtime_type_t eai_model_runtime_t;`)
- Tests: `tests/test_common.c` (`test_manifest_bounds`, which covers
  `eai_manifest_validate` and `eai_manifest_print`). As observed, no test
  calls `eai_manifest_load()`, and no code in the repository outside
  `manifest.c` calls it either.

## Data model

```c
#define EAI_MANIFEST_MAX_INPUTS   8
#define EAI_MANIFEST_MAX_OUTPUTS  8
#define EAI_MANIFEST_MAX_ARCH     4

typedef enum { EAI_MODEL_LLM, EAI_MODEL_VISION, EAI_MODEL_ANOMALY,
               EAI_MODEL_CLASSIFICATION, EAI_MODEL_CUSTOM } eai_model_kind_t;

typedef enum { EAI_RUNTIME_LLAMA_CPP, EAI_RUNTIME_ONNX,
               EAI_RUNTIME_TFLITE, EAI_RUNTIME_CUSTOM } eai_runtime_type_t;

typedef enum { EAI_ARCH_ARM64, EAI_ARCH_X86_64,
               EAI_ARCH_RISCV64, EAI_ARCH_ARM32 } eai_arch_t;

typedef struct {
    uint32_t ram_mb;
    uint32_t storage_mb;
} eai_footprint_t;

typedef struct {
    char              name[64];
    eai_model_kind_t  kind;
    eai_runtime_type_t runtime;
    char              version[16];

    const char       *inputs[EAI_MANIFEST_MAX_INPUTS];
    int               input_count;
    const char       *outputs[EAI_MANIFEST_MAX_OUTPUTS];
    int               output_count;

    eai_footprint_t   footprint;

    eai_arch_t        compat_arch[EAI_MANIFEST_MAX_ARCH];
    int               compat_arch_count;

    char              hash[72];  /* sha256:... */

    /* Training metadata (adaptive models) */
    bool              finetune_capable;
    uint32_t          train_ram_mb;
    char              adapter_hash[72];
} eai_model_manifest_t;
```

| Field | Set by `eai_manifest_load()` | Checked by `eai_manifest_validate()` | Notes |
|---|---|---|---|
| `name` | yes (`name:`) | must be non-empty | up to 63 chars |
| `kind` | yes (`kind:`) | must be a valid enumerator | |
| `runtime` | yes (`runtime:`) | must be a valid enumerator | selects the backend in `eai_min_runtime_create()` |
| `version` | yes (`version:`) | must be non-empty | up to 15 chars |
| `inputs[]`, `input_count` | no | `0 <= input_count <= 8` | borrowed `const char *` pointers |
| `outputs[]`, `output_count` | no | `0 <= output_count <= 8` | borrowed pointers |
| `footprint.ram_mb` | yes (`ram_mb:`) | zero only logs a WARN | |
| `footprint.storage_mb` | yes (`storage_mb:`) | no | |
| `compat_arch[]`, `compat_arch_count` | no | `0 <= compat_arch_count <= 4` | array element values are not checked |
| `hash` | yes (`hash:`) | no | up to 71 chars. Stored as text only: nothing in `common/` hashes the model file or compares it with this field |
| `finetune_capable`, `train_ram_mb`, `adapter_hash` | no | no | informational |

`inputs[]`/`outputs[]` hold pointers. Copying a manifest (as
`eai_runtime_load()` does with `memcpy`) copies the pointers but not the
strings they point to.

## File format read by `eai_manifest_load()`

```c
eai_status_t eai_manifest_load(eai_model_manifest_t *m, const char *path);
```

The file is read line by line with `fgets` into a 512-byte buffer. Each line
is matched with `sscanf` against these patterns:

| Key | `sscanf` pattern | Destination | Accepted values |
|---|---|---|---|
| `name` | `"name: %63s"` | `m->name` | first whitespace-delimited token, up to 63 chars |
| `version` | `"version: %15s"` | `m->version` | first token, up to 15 chars |
| `hash` | `"hash: %71s"` | `m->hash` | first token, up to 71 chars |
| `kind` | `"kind: %255s"` | `m->kind` | `llm`, `vision`, `anomaly`, `classification`; **anything else becomes `EAI_MODEL_CUSTOM`** |
| `runtime` | `"runtime: %255s"` | `m->runtime` | `llama.cpp`, `onnx`, `tflite`; **anything else becomes `EAI_RUNTIME_CUSTOM`** |
| `ram_mb` | `" ram_mb: %u"` | `m->footprint.ram_mb` | unsigned decimal |
| `storage_mb` | `" storage_mb: %u"` | `m->footprint.storage_mb` | unsigned decimal |

Example accepted by the loader:

```yaml
name: tinyllama-1.1b-q4
version: 1.0.0
kind: llm
runtime: llama.cpp
hash: sha256:3f2a...
footprint:
  ram_mb: 900
  storage_mb: 640
```

Parsing rules that follow from the `sscanf` patterns:

- **Column matters.** `name`, `version`, `hash`, `kind` and `runtime` must
  start at column 0, because a literal `n`/`v`/`h`/`k`/`r` in the pattern does
  not skip leading spaces. An indented `  name: x` is silently ignored.
  `ram_mb` and `storage_mb` patterns start with a space, so they may be
  indented (as under `footprint:` above) or not, and they match at any nesting
  level.
- **Values are single tokens.** `name: my model` stores `my`. Quotes are not
  removed: `name: "x"` stores `"x"` including the quotes.
- **Overlong values are truncated** to the field width (63/15/71) without an
  error.
- Whitespace between `:` and the value is optional (`name:x` works).
- Unknown keys, comments (`#`), blank lines and YAML structure are ignored.
  Lists such as `inputs:` are not parsed.
- **Later lines win.** A key that appears twice keeps its last value.
- Unrecognised `kind`/`runtime` strings are mapped to `CUSTOM` without a
  warning, so a typo such as `runtime: onxx` loads as `EAI_RUNTIME_CUSTOM` and
  passes validation.
- A line longer than 511 bytes is split by `fgets`, and the continuation is
  matched as if it were a new line.
- A missing key leaves its field zeroed. Because the enums start at 0, a
  missing `kind` gives `EAI_MODEL_LLM` and a missing `runtime` gives
  `EAI_RUNTIME_LLAMA_CPP`.
- `ram_mb: -5` is accepted by `%u` and wraps to a large unsigned value
  (standard `sscanf` behaviour).

Return values:

| Result | When |
|---|---|
| `EAI_ERR_INVALID` | `m` or `path` is NULL |
| `EAI_ERR_IO` | `fopen` fails (logged at ERROR: `cannot open manifest: <path>`). `*m` is left untouched in this case |
| `EAI_OK` | otherwise. `*m` is zeroed first and then filled. An empty file or one with no recognised keys still returns `EAI_OK` |

On success it logs `loaded manifest: <name> (<version>)` at INFO. The loader
does **not** call `eai_manifest_validate()`. Call it yourself.

## Validation: `eai_manifest_validate()`

```c
eai_status_t eai_manifest_validate(const eai_model_manifest_t *m);
```

Checks run in this order, and the first failure returns `EAI_ERR_INVALID`
with an ERROR log line:

| Check | Log message |
|---|---|
| `m == NULL` | (none) |
| `name[0] == '\0'` | `manifest missing name` |
| `version[0] == '\0'` | `manifest missing version` |
| `kind` outside `0..4` | `manifest invalid kind: <n>` |
| `runtime` outside `0..3` | `manifest invalid runtime: <n>` |
| `input_count` outside `0..8`, `output_count` outside `0..8`, or `compat_arch_count` outside `0..4` | `manifest count out of range` |

If all checks pass and `footprint.ram_mb == 0`, it logs a WARN
(`manifest missing RAM footprint`) and still returns `EAI_OK`.

Not validated: `hash` format or presence, `version` format, the values in
`compat_arch[]`, NULL entries within `inputs[0..input_count-1]`, the
`storage_mb` value, or the training fields. Validation also does not check the
manifest against the host (RAM available, architecture match).

## Printing: `eai_manifest_print()`

```c
void eai_manifest_print(const eai_model_manifest_t *m);
```

Writes a summary to **stdout** (not the log stream): name, kind, runtime,
version, RAM, storage, and `hash` if it is non-empty. Kind and runtime are
shown by their lowercase names (`llm`, `llama.cpp`, ...). An out-of-range
enum prints `unknown` instead of reading past the name table; this is
exercised by `test_manifest_bounds`. Inputs, outputs, architectures and
training fields are not printed. No-op on NULL.

## Example

```c
#include "eai/common.h"

int load_and_check(const char *path, eai_model_manifest_t *out)
{
    eai_status_t s = eai_manifest_load(out, path);
    if (s != EAI_OK) return (int)s;           /* EAI_ERR_IO if the file is missing */

    s = eai_manifest_validate(out);           /* load does not validate */
    if (s != EAI_OK) return (int)s;

    eai_manifest_print(out);
    return 0;
}
```

Building a manifest in code, as `tests/test_common.c` does:

```c
eai_model_manifest_t m;
memset(&m, 0, sizeof(m));
strncpy(m.name, "test-model", sizeof(m.name) - 1);
strncpy(m.version, "1.0.0", sizeof(m.version) - 1);
m.kind = EAI_MODEL_LLM;
m.runtime = EAI_RUNTIME_ONNX;
/* eai_manifest_validate(&m) == EAI_OK (with a WARN, since ram_mb == 0) */
```

## Thread safety

The functions keep no state of their own; they only call the logger and
stdio. Concurrent calls on different manifest structs are as safe as the
logger and `printf` are. See the logging notes in `common/include/eai/log.h`.

## Limitations

- The loader is a line matcher, not a YAML parser. Expect the column,
  single-token and truncation behaviour listed above.
- Only 7 keys are read from disk. Inputs, outputs, architectures and training
  metadata cannot be loaded from a file.
- Unknown `kind`/`runtime` values silently become `CUSTOM`.
- `hash` is stored but never verified against model bytes.
- `eai_manifest_load()` is not called by any code or test in the repository.
