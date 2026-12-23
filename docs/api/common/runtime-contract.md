# common: runtime contract (backend ops table and dispatch)

The runtime contract is the C interface between eAI and an inference backend.
A backend supplies a static table of function pointers, `eai_runtime_ops_t`
(init, load, infer, unload, shutdown, plus optional adapter and training
hooks). An `eai_runtime_t` instance binds one ops table to a backend-private
`ctx` pointer, a `loaded` flag and a copy of the model manifest. The
`eai_runtime_*` functions in `runtime_contract.c` check arguments and state,
then forward the call to the ops table. They hold no global registry: each
caller picks an ops table and passes it to `eai_runtime_init()`. Two backends
ship in-tree (`stub` and, when built, `llama.cpp`). The higher-level
`eai_min_runtime_*` and `eai_fw_rtmgr_*` APIs are built on this contract.

For the planned Track 1 service-level API (`eai_load_model`, arenas,
capability-scoped `eai_infer`), see
[docs/track1/runtime-api.md](../../track1/runtime-api.md). That document is
a design sketch. This page describes only the C contract that exists in
`common/` today.

## Source files

- `common/include/eai/runtime_contract.h`: types and prototypes
- `common/src/runtime_contract.c`: dispatch wrappers (this file also holds
  `eai_status_str()`)
- Backends: `min/src/runtime.c` (`eai_runtime_stub_ops`),
  `min/src/runtime_llama.c` (`eai_runtime_llama_ops`, only built with
  `-DEAI_LLAMA_CPP=ON`)
- Users: `min/src/runtime.c` (`eai_min_runtime_*`),
  `framework/src/runtime_manager.c` (`eai_fw_rtmgr_*`),
  `framework/src/adaptive.c` (calls `ops->train_step` directly)
- Tests: `tests/test_min.c` (the spy-ops reload/unload contract test in
  `test_min_runtime_infer_bounds_and_null_guards`, plus scripted ops)

## I/O types

```c
typedef struct {
    const char *text;
    size_t      text_len;
    const void *binary;
    size_t      binary_len;
} eai_inference_input_t;

typedef struct {
    char     text[4096];
    size_t   text_len;
    float    confidence;
    uint32_t tokens_used;
    uint32_t latency_ms;
} eai_inference_output_t;

typedef struct {
    const char *input_text;
    const char *target_text;
    float       learning_rate;
    int         lora_rank;
} eai_training_input_t;

typedef struct {
    float    loss;
    uint32_t tokens_processed;
    uint32_t step_number;
    uint32_t latency_ms;
    uint32_t memory_used_mb;
} eai_training_output_t;

typedef struct {
    uint32_t total_steps;
    float    current_loss;
    bool     adapter_loaded;
    char     adapter_path[256];
    uint32_t memory_used_mb;
} eai_training_state_t;
```

- Input buffers are borrowed for the duration of the call. `text` need not be
  NUL-terminated if `text_len` is right, but that depends on the backend.
- Output text is limited to the inline 4096-byte `text` buffer. The contract
  does not say whether `text` is NUL-terminated or how `text_len` relates to
  it; that is up to each backend. The stub backend NUL-terminates and keeps
  `text_len <= 4095`.

## The ops table

```c
typedef struct eai_runtime_s eai_runtime_t;

typedef struct {
    const char *name;
    eai_status_t (*init)(eai_runtime_t *rt);
    eai_status_t (*load_model)(eai_runtime_t *rt, const eai_model_manifest_t *manifest, const char *model_path);
    eai_status_t (*infer)(eai_runtime_t *rt, const eai_inference_input_t *in, eai_inference_output_t *out);
    eai_status_t (*unload_model)(eai_runtime_t *rt);
    void         (*shutdown)(eai_runtime_t *rt);

    /* Adaptive training ops (nullable — NULL means not supported) */
    eai_status_t (*load_adapter)(eai_runtime_t *rt, const char *adapter_path);
    eai_status_t (*unload_adapter)(eai_runtime_t *rt);
    eai_status_t (*train_step)(eai_runtime_t *rt, const eai_training_input_t *in, eai_training_output_t *out);
    eai_status_t (*save_checkpoint)(eai_runtime_t *rt, const char *path);
    eai_status_t (*get_training_state)(eai_runtime_t *rt, eai_training_state_t *state);
} eai_runtime_ops_t;

struct eai_runtime_s {
    const eai_runtime_ops_t *ops;
    void                    *ctx;
    bool                     loaded;
    eai_model_manifest_t     manifest;
};
```

Every slot may be NULL. The wrappers treat a NULL slot as follows:

| Slot | NULL means |
|---|---|
| `init` | `eai_runtime_init()` succeeds without calling anything |
| `load_model` | `eai_runtime_load()` returns `EAI_ERR_UNSUPPORTED` |
| `infer` | `eai_runtime_infer()` returns `EAI_ERR_UNSUPPORTED` |
| `unload_model` | `eai_runtime_unload()` just clears `loaded` and `manifest` |
| `shutdown` | `eai_runtime_shutdown()` does nothing |
| adapter/training slots | the matching wrapper returns `EAI_ERR_UNSUPPORTED` |

`name` is used only in log lines (`eai_fw_rtmgr_add`, `eai_fw_rtmgr_select`)
and may be NULL. The framework manager passes it to a `%s` format without a
NULL check, though, so set it.

### Backend responsibilities

- `ctx` belongs to the backend. Allocate it in `init` or `load_model` and free
  it in `unload_model`/`shutdown`. `eai_runtime_init()` zeroes the whole
  struct, `ctx` included, before calling `init`.
- The wrapper sets `rt->loaded = true` and copies the manifest after a
  successful `load_model`, and clears both after a successful `unload_model`.
  Backends may also set `loaded` themselves (the stub does), which is
  harmless.
- `manifest` is copied by value with `memcpy`. Pointer fields inside it
  (`inputs[]`, `outputs[]`) are copied as pointers.

## Dispatch functions

```c
eai_status_t eai_runtime_init(eai_runtime_t *rt, const eai_runtime_ops_t *ops);
eai_status_t eai_runtime_load(eai_runtime_t *rt, const eai_model_manifest_t *m, const char *path);
eai_status_t eai_runtime_infer(eai_runtime_t *rt, const eai_inference_input_t *in, eai_inference_output_t *out);
eai_status_t eai_runtime_unload(eai_runtime_t *rt);
void         eai_runtime_shutdown(eai_runtime_t *rt);

eai_status_t eai_runtime_load_adapter(eai_runtime_t *rt, const char *adapter_path);
eai_status_t eai_runtime_unload_adapter(eai_runtime_t *rt);
eai_status_t eai_runtime_train_step(eai_runtime_t *rt, const eai_training_input_t *in, eai_training_output_t *out);
eai_status_t eai_runtime_save_checkpoint(eai_runtime_t *rt, const char *path);
eai_status_t eai_runtime_get_training_state(eai_runtime_t *rt, eai_training_state_t *state);
```

| Function | NULL args → `EAI_ERR_INVALID` | Requires `loaded` (`EAI_ERR_RUNTIME` if not) | Then |
|---|---|---|---|
| `eai_runtime_init` | `rt`, `ops` | no | `memset(rt, 0)`, set `ops`, return `ops->init(rt)` (or `EAI_OK`) |
| `eai_runtime_load` | `rt`, `rt->ops`, `m`, `path` | no | NULL `load_model` → `EAI_ERR_UNSUPPORTED`. If already loaded, calls `eai_runtime_unload()` first and returns its error if that fails, leaving the old model loaded. Then `load_model`. On `EAI_OK` it sets `loaded`, copies `*m`, and logs `model loaded: <name>` |
| `eai_runtime_infer` | `rt`, `rt->ops`, `in`, `out` | **yes** | NULL `infer` → `EAI_ERR_UNSUPPORTED`; else returns `infer(rt, in, out)` |
| `eai_runtime_unload` | `rt`, `rt->ops` | no (not loaded → `EAI_OK`, no backend call) | Calls `unload_model`. On failure returns that status with `loaded` and `manifest` **left intact** so a retry is possible. On success clears both |
| `eai_runtime_shutdown` | (returns silently) | no | calls `ops->shutdown` if set. It does **not** unload or clear `loaded`/`ctx`; call `eai_runtime_unload()` first, as `eai_min_runtime_destroy()` and `eai_fw_rtmgr_shutdown()` do |
| `eai_runtime_load_adapter` | `rt`, `rt->ops`, `adapter_path` | **yes** | NULL slot → `EAI_ERR_UNSUPPORTED`; logs `adapter loaded: <path>` on success |
| `eai_runtime_unload_adapter` | `rt`, `rt->ops` | no | NULL slot → `EAI_ERR_UNSUPPORTED` |
| `eai_runtime_train_step` | `rt`, `rt->ops`, `in`, `out` | **yes** | NULL slot → `EAI_ERR_UNSUPPORTED` |
| `eai_runtime_save_checkpoint` | `rt`, `rt->ops`, `path` | no | NULL slot → `EAI_ERR_UNSUPPORTED`; logs `checkpoint saved: <path>` on success |
| `eai_runtime_get_training_state` | `rt`, `rt->ops`, `state` | no | NULL slot → `EAI_ERR_UNSUPPORTED` |

The reload and failed-unload behaviour of `eai_runtime_load()`/`eai_runtime_unload()`
is exercised with spy ops in `tests/test_min.c`.

If `init` fails, `eai_runtime_init()` returns its status but leaves `rt->ops`
set. As observed, nothing stops a caller from going on to use that half-set-up
runtime.

`framework/src/adaptive.c` calls `runtime->ops->train_step` directly rather
than through `eai_runtime_train_step()`, so the `loaded` check is skipped on
that path.

## Backends available in-tree

There is no global registration mechanism. A backend is an exported
`const eai_runtime_ops_t` that callers pass by address.

| Ops table | Declared in | Built when | Slots implemented | Behaviour |
|---|---|---|---|---|
| `eai_runtime_stub_ops` (`name = "stub"`) | `min/include/eai_min/runtime.h` | always (part of `eai_min`) | `init`, `load_model`, `infer`, `unload_model`, `shutdown` (no adapter/training slots) | `load_model` tries to read `model_path` as an EAIM binary model (under 64 MB). If parsing succeeds, `infer` hashes the prompt bytes into a float vector, runs the dense model and returns `class=<i> confidence=<v>`. If the file is missing or does not parse, it still returns `EAI_OK` in **stub mode**, and `infer` returns the fixed text `[stub] inference result for input` with `confidence` 0.95 and `tokens_used` 12. |
| `eai_runtime_llama_ops` (`name = "llama.cpp"`) | `min/include/eai_min/runtime_llama.h` (and `runtime.h`) | `-DEAI_LLAMA_CPP=ON`, which compiles `min/src/runtime_llama.c` and defines `EAI_LLAMA_CPP_ENABLED` | all 11 | Wraps llama.cpp. `load_adapter` applies a LoRA file. `unload_adapter` only clears the flag (the source notes that a model reload is required). `train_step` and `save_checkpoint` log a warning and return `EAI_ERR_UNSUPPORTED`. `get_training_state` reports adapter status only. |

How `eai_min_runtime_create(rt, type)` picks a table from the manifest's
`eai_runtime_type_t`:

| `type` | Ops used |
|---|---|
| `EAI_RUNTIME_LLAMA_CPP` | `eai_runtime_llama_ops` if `EAI_LLAMA_CPP_ENABLED`, else `eai_runtime_stub_ops` |
| `EAI_RUNTIME_ONNX` | `eai_runtime_stub_ops` (logged as "using stub") |
| `EAI_RUNTIME_TFLITE` | `eai_runtime_stub_ops` (logged as "using stub") |
| anything else | `eai_runtime_stub_ops` |

As observed, ONNX and TFLite have no real backend in `min/`. The CLI's
framework mode registers only `eai_runtime_stub_ops` with the runtime manager
(`cli/src/main.c`).

## Example: a minimal backend

```c
#include <string.h>
#include "eai/runtime_contract.h"

static eai_status_t echo_load(eai_runtime_t *rt, const eai_model_manifest_t *m,
                              const char *path)
{
    (void)rt; (void)m; (void)path;
    return EAI_OK;                  /* wrapper sets rt->loaded and copies *m */
}

static eai_status_t echo_infer(eai_runtime_t *rt, const eai_inference_input_t *in,
                               eai_inference_output_t *out)
{
    (void)rt;
    size_t n = in->text_len < sizeof(out->text) - 1 ? in->text_len
                                                    : sizeof(out->text) - 1;
    memcpy(out->text, in->text, n);
    out->text[n] = '\0';
    out->text_len = n;
    out->confidence = 1.0f;
    return EAI_OK;
}

static const eai_runtime_ops_t echo_ops = {
    .name = "echo", .load_model = echo_load, .infer = echo_infer,
};

int run_echo(void)
{
    eai_runtime_t rt;
    eai_model_manifest_t m;
    memset(&m, 0, sizeof(m));
    strncpy(m.name, "echo-model", sizeof(m.name) - 1);

    if (eai_runtime_init(&rt, &echo_ops) != EAI_OK) return 1;
    if (eai_runtime_load(&rt, &m, "unused") != EAI_OK) return 1;

    eai_inference_input_t in = { .text = "hello", .text_len = 5 };
    eai_inference_output_t out;
    memset(&out, 0, sizeof(out));
    eai_status_t s = eai_runtime_infer(&rt, &in, &out);   /* out.text == "hello" */

    eai_runtime_unload(&rt);
    eai_runtime_shutdown(&rt);
    return s == EAI_OK ? 0 : 1;
}
```

## Thread safety

The wrappers take no locks and change `rt->loaded`/`rt->manifest`. Do not call
them on the same `eai_runtime_t` from more than one thread at once. Different
instances share no state in `common/`; backends may have global state of their
own.

## Limitations

- No backend registry or discovery: callers have to know which ops table to
  use.
- `eai_runtime_shutdown()` does not unload.
- Output is capped at 4096 bytes per inference, with no streaming.
- `binary`/`binary_len` input is declared, but the stub backend ignores it.
- The adapter and training hooks have no working implementation in-tree:
  llama.cpp returns `EAI_ERR_UNSUPPORTED` for training, and the stub leaves
  those slots NULL.
- `runtime_contract.h` has no `extern "C"` guard.
- The flat facade functions `eai_api_runtime_*` in `eai_api.h` are not built
  on this contract; they are declared but not implemented. Use the functions
  on this page instead.
