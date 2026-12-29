# eAI runtime API: the on-device inference service

**Status:** Design sketch (Track 1 — tightly-coupled AI).
**Date:** 2026-10-05
**Cross-links:** `eos` `docs/track1/accelerator-hal-profiles.md` (HAL tiers +
`eos_accel_backend_t`), `eosllm` `docs/track1/inference-service.md` (first
implementation), `eIPC` `docs/track1/zero-copy-tensor-ipc.md` (transport),
`eApps` manifest `ai_capabilities` (capability declarations). These are
documents in other repositories and are not part of this checkout.

> **Scope note.** Sections 1–4 and the power-aware selection section describe
> a *proposed* API. None of `eai_load_model`, `eai_alloc_arena`,
> `eai_free_arena`, `eai_infer`, `eai_model_t`, `eai_model_ref_t`,
> `eai_arena_t`, `eai_capability_t` or `eos_tensor_t` exists in this
> repository today, and no Ed25519 envelope verification, arena allocator,
> capability enforcement or tokens-per-watt selector is implemented. Section 0
> describes the inference API that does exist.

## 0. What exists today (eAI 0.2.0)

Inference in this repository is a linked C library, not a service. The
relevant code is:

- `common/include/eai/runtime_contract.h`, `common/src/runtime_contract.c` —
  the backend vtable (`eai_runtime_ops_t`), the runtime instance
  (`eai_runtime_t`) and the `eai_runtime_*()` dispatch functions. Built into
  `eai_common`.
- `min/include/eai_min/runtime.h`, `min/src/runtime.c` — the EAI-Min wrapper
  (`eai_min_runtime_t`) and the built-in `eai_runtime_stub_ops` backend.
  Built into `eai_min`.
- `min/include/eai_min/runtime_llama.h`, `min/src/runtime_llama.c` —
  `eai_runtime_llama_ops`, compiled only with `-DEAI_LLAMA_CPP=ON`, which
  defines `EAI_LLAMA_CPP_ENABLED` and tries `find_package(llama)`
  (`min/CMakeLists.txt`).
- `common/include/eai/eai_api.h`, `common/src/eai_api.c`,
  `platform/src/eai_api_platform.c` — the flat "stable C API" used by the
  Python and C++ bindings.

### 0.1 Runtime contract

A backend is a const `eai_runtime_ops_t`:

```c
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

Inference I/O is by value, not tensors: `eai_inference_input_t` carries
`const char *text`, `size_t text_len`, `const void *binary`,
`size_t binary_len` (borrowed from the caller); `eai_inference_output_t` is a
caller-owned struct with a fixed `char text[4096]`, `size_t text_len`,
`float confidence`, `uint32_t tokens_used`, `uint32_t latency_ms`. There is no
zero-copy path and no caller-sized output buffer at this layer.

Dispatch functions (`runtime_contract.c`):

| Function | Behaviour and return values |
|---|---|
| `eai_status_t eai_runtime_init(eai_runtime_t *rt, const eai_runtime_ops_t *ops)` | `EAI_ERR_INVALID` if `rt` or `ops` is NULL. Zeroes `*rt`, stores `ops`, then returns `ops->init(rt)` if `init` is set, else `EAI_OK`. |
| `eai_status_t eai_runtime_load(eai_runtime_t *rt, const eai_model_manifest_t *m, const char *path)` | `EAI_ERR_INVALID` on NULL `rt`, `rt->ops`, `m` or `path`; `EAI_ERR_UNSUPPORTED` if `load_model` is NULL. If a model is loaded it is unloaded first (an unload error is returned unchanged). On success sets `loaded` and copies `*m` into `rt->manifest` (the manifest's `inputs`/`outputs` string pointers are copied, not the strings). |
| `eai_status_t eai_runtime_infer(eai_runtime_t *rt, const eai_inference_input_t *in, eai_inference_output_t *out)` | `EAI_ERR_INVALID` on NULL arguments; `EAI_ERR_RUNTIME` if not loaded; `EAI_ERR_UNSUPPORTED` if `infer` is NULL; otherwise the backend status. |
| `eai_status_t eai_runtime_unload(eai_runtime_t *rt)` | `EAI_ERR_INVALID` on NULL `rt`/`rt->ops`; `EAI_OK` if nothing is loaded. If the backend `unload_model` fails, its status is returned and `loaded`/`manifest` are kept; otherwise both are cleared. |
| `void eai_runtime_shutdown(eai_runtime_t *rt)` | Calls `ops->shutdown` if set; safe on NULL. Does not unload first (backends do that themselves, see below). |
| `eai_runtime_load_adapter`, `eai_runtime_train_step` | `EAI_ERR_INVALID` on NULL arguments, `EAI_ERR_RUNTIME` if no model is loaded, `EAI_ERR_UNSUPPORTED` if the op is NULL. |
| `eai_runtime_unload_adapter`, `eai_runtime_save_checkpoint`, `eai_runtime_get_training_state` | `EAI_ERR_INVALID` on NULL arguments, `EAI_ERR_UNSUPPORTED` if the op is NULL; no loaded check. |

No function takes a lock; concurrent use of one `eai_runtime_t` is not
thread-safe as observed. `eai_load_model`-style signature or hash checks do
not happen: `eai_runtime_load` does not read `manifest->hash`.

### 0.2 Backends that ship

**`eai_runtime_stub_ops`** (`min/src/runtime.c`, always built into
`eai_min`):

- `load_model` tries to read `model_path` (non-empty files smaller than 64 MiB) as a
  small "EAIM" dense-network format (magic `EAIM`, version 1, at most 16
  layers, dimensions at most 4096, activations none/ReLU/softmax). If the file
  is missing, too large, or fails to parse, it falls back to *stub mode* and
  still returns `EAI_OK` with the runtime marked loaded.
- `infer` with an EAIM model hashes the prompt bytes into the input vector,
  runs the layers, and writes `class=<argmax> confidence=<value>`. In stub
  mode it writes the fixed text `[stub] inference result for input` with
  `confidence = 0.95`, `tokens_used = 12`. `latency_ms` is always set to 1,
  not measured. It uses two `float[4096]` arrays on the stack (32 KiB).
- No adaptive ops (all five are NULL, so `eai_runtime_*` adapter/training
  calls return `EAI_ERR_UNSUPPORTED`).

**`eai_runtime_llama_ops`** (`min/src/runtime_llama.c`, only with
`EAI_LLAMA_CPP_ENABLED`): wraps llama.cpp with a 2048-token context and 4
threads, greedy (argmax) decoding of at most 256 tokens, `confidence` fixed
at 0.9 and `latency_ms` from `clock()`. `load_adapter` applies a LoRA file;
`unload_adapter` only clears the recorded state (the comment notes a model
reload is required to remove the weights); `train_step` and
`save_checkpoint` return `EAI_ERR_UNSUPPORTED`. It calls llama.cpp functions
(`llama_load_model_from_file`, `llama_batch_add`,
`llama_model_apply_lora_from_file`, ...) whose availability depends on the
llama.cpp version; this path is not built by default and was not built for
this document.

### 0.3 EAI-Min wrapper

```c
eai_status_t eai_min_runtime_create(eai_min_runtime_t *rt, eai_runtime_type_t type);
eai_status_t eai_min_runtime_load(eai_min_runtime_t *rt, const char *model_path,
                                   const eai_model_manifest_t *manifest);
eai_status_t eai_min_runtime_infer(eai_min_runtime_t *rt,
                                    const char *prompt,
                                    char *output, size_t output_size);
void         eai_min_runtime_destroy(eai_min_runtime_t *rt);
```

`eai_min_runtime_create` selects `eai_runtime_llama_ops` for
`EAI_RUNTIME_LLAMA_CPP` when `EAI_LLAMA_CPP_ENABLED` is defined, and
`eai_runtime_stub_ops` for every other case (`EAI_RUNTIME_ONNX`,
`EAI_RUNTIME_TFLITE`, `EAI_RUNTIME_CUSTOM`, or llama.cpp without the build
flag). It sets `max_tokens = 256` and `temperature = 0.7f`; neither field is
read by the shipped backends. `model_path` is borrowed, not copied.
`eai_min_runtime_infer` copies at most `output_size - 1` bytes and always
NUL-terminates; truncation is silent and returns `EAI_OK`.

Minimal use (stub backend; mirrors `tests/test_min.c`):

```c
#include <string.h>
#include "eai_min/runtime.h"

int demo(void)
{
    eai_min_runtime_t rt;
    eai_model_manifest_t manifest;
    char out[256];

    memset(&manifest, 0, sizeof(manifest));
    strncpy(manifest.name, "demo", sizeof(manifest.name) - 1);

    if (eai_min_runtime_create(&rt, EAI_RUNTIME_CUSTOM) != EAI_OK) return -1;
    if (eai_min_runtime_load(&rt, "model.eaim", &manifest) == EAI_OK) {
        eai_min_runtime_infer(&rt, "hello", out, sizeof(out));
    }
    eai_min_runtime_destroy(&rt);
    return 0;
}
```

### 0.4 Flat C API (`eai_api.h`)

`eai_api.h` declares, with `EAI_API` visibility:

- `eai_version()`, `eai_version_major()`, `eai_version_minor()`,
  `eai_version_patch()` — return `EAI_VERSION_*` from `eai/common.h`
  (currently `"0.2.0"`).
- `eai_api_platform_detect`, `eai_api_platform_get_info`,
  `eai_api_platform_get_memory`, `eai_api_platform_shutdown` — implemented in
  `platform/src/eai_api_platform.c`.
- `eai_api_accel_count()` (always returns 0) and `eai_api_accel_get_name()`
  (always `EAI_ERR_NOT_IMPLEMENTED`), also in `eai_api_platform.c`.
- `eai_api_status_str()` — forwards to `eai_status_str()`.
- `eai_api_runtime_create`, `eai_api_runtime_load_model`,
  `eai_api_runtime_infer`, `eai_api_runtime_destroy` — **declared but not
  defined anywhere in the repository.** Linking code that calls them fails;
  `bindings/python/eai/core.py` (`EAIRuntime`) calls three of them.

### 0.5 Gap to the proposed API

| Proposed (sections 1–3) | Today |
|---|---|
| `eai_load_model(const eai_model_ref_t *)` with envelope verification | `eai_runtime_load()` / `eai_min_runtime_load()` with a path and an `eai_model_manifest_t`; no signature or hash check |
| `eai_alloc_arena` / `eai_free_arena`, no malloc on the hot path | No arena. The stub backend `malloc`s at load time and uses 32 KiB of stack per inference; the llama.cpp backend `malloc`s a token buffer per inference |
| `int eai_infer(model, cap, const eos_tensor_t *in, eos_tensor_t *out)` | `eai_status_t eai_runtime_infer(rt, const eai_inference_input_t *, eai_inference_output_t *)`; text/binary in, fixed 4096-byte text out. Note the proposal returns `int`, whereas every existing entry point returns `eai_status_t` |
| `eai_capability_t` enforcement | None in the runtime path |
| Vendor backends via `eos_accel_backend_t` | Backends are `eai_runtime_ops_t` vtables; accelerator code is in the separate `accel/` module and is not wired into the runtime contract |

## 1. Shape: a service, not a library

Today eAI is a library you link (section 0). Track 1 proposes promoting
inference to an **eos service** (future home: `eos/services/ai/`), exposing a
vendor-neutral API.
Vendor backends (CMSIS-NN, ESP-NN, ExecuTorch-style delegates) register
against the HAL's `eos_accel_backend_t`; applications never touch a backend
directly. The service owns model loading, arena allocation, dispatch, and
capability enforcement.

Proposed signatures (not implemented; see the scope note):

```c
/* Load + verify (Ed25519 envelope, #162) + parse. */
eai_model_t *eai_load_model(const eai_model_ref_t *ref);

/* Arena contract for the 520 KB-SRAM world: the caller sizes the arena,
   the service never mallocs on the hot path. */
eai_arena_t *eai_alloc_arena(size_t bytes);
void         eai_free_arena(eai_arena_t *arena);

/* Run one inference. Capability argument scopes peripheral access
   (see §3). */
int eai_infer(eai_model_t *m, const eai_capability_t *cap,
              const eos_tensor_t *in, eos_tensor_t *out);
```

As proposed, `eai_load_model` would refuse unsigned or capability-exceeding
models before any byte of weights is mapped, and `eai_infer` would take input/output tensors the caller
owns — zero-copy where the transport (eIPC) already mapped them.

## 2. The Zephyr question, answered

Zephyr's pattern for on-device ML is an **ExecuTorch-module**: a
vendor-neutral core with pluggable NPU modules, rather than a bespoke kernel
inference service. Adopt that shape here, for five reasons:

1. **Backend churn is real.** CMSIS-NN, ESP-NN, vendor delegates, and AIE-class
   runners have incompatible lifecycles; a module boundary absorbs that.
2. **The HAL already draws the seam.** `eos_accel_backend_t` (dispatch +
   scratch-sizing + quantization descriptor) is exactly the module interface.
3. **Testability.** Modules can be validated against EoSim's fault-injection
   harness without booting the service.
4. **Footprint.** A `tiny`-only product links one module, not the service's
   full backend set.
5. **Precedent.** Copying the ecosystem's converged shape beats inventing a
   fourth one; eos's differentiation is the trust story (§3), not the
   module loader.

So: vendor-neutral service core + pluggable backend modules + HAL-typed
module interface. Not a bespoke kernel service.

## 3. Capability-scoped inference

The `eai_capability_t` argument declares what the model may touch —
`{ .camera = true, .mic = false, .npu = true }`. Declarations originate in
the app manifest (`eApps` `ai_capabilities`: `needs_camera`, `needs_mic`,
`needs_npu`, `model_ref` content-hash, `max_power_mw`) and are enforced two
ways:

- **Load time:** the service checks the envelope's capability claims against
  the manifest; mismatch → refuse.
- **Hardware:** TrustZone secure-peripheral attribution (camera secure, mic
  non-secure; inference service in the secure partition). The envelope
  claims map onto SAU/MPU regions, so an overreaching model cannot address
  the peripheral at all. See the eos HAL doc §4 for the full pattern.

## 4. What eosllm implements (M1)

`eosllm` becomes the first inference-service implementation against this API
(see `eosllm` `docs/track1/inference-service.md`): its loader becomes
`eai_load_model`, its allocator adopts the arena contract, and its current
module set maps onto backend modules. Gaps for M1 (enumerated in the eosllm
doc): envelope verification in the loader, arena allocator, capability
plumbing from manifest to `eai_infer`.

---

## Power-aware model selection: tokens-per-watt (2026-10-07)

The power-aware selection path scores candidate models in
**tokens-per-watt**, not TOPS. (Context: the Dimensity 9600 dual-NPU split
reports +55% tokens/watt for the efficiency tier — tokens-per-watt is the
metric that makes the always-on tier selectable; see the eos
accelerator-HAL profiles note, same date.)

### Reference targets: Alif StartKit SK-E1C and SK-B1

The first reference demo targets for power-aware selection are named
explicitly so selection behavior can be validated on real hardware:

- **Alif StartKit SK-E1C** — Cortex-M55 + Ethos-U55, 2 MB SRAM, Arducam
  header, dual PDM mics, onboard Segger J-Link. Cheap, debugger-included
  tinyML target; the Ethos-U55 is the selection path's first real
  accelerator backend.
- **Alif StartKit SK-B1** — same platform, adds BLE 5.3 + 802.15.4 radios.
  Use it for the always-on sensing demo: sensing on the efficiency path,
  radios exercised against the low-power selection profile.

Both are debugger-included and cheap enough to hand to contributors — the
reference demo should run on hardware a community member can actually buy.

### Always-on tier: separate selection path

Efficiency-NPU-class workloads (always-on sensing, keyword invocation,
scheduling) get a **separate low-power selection path**, not a downclocked
variant of the performance path. The selector maintains two ranked candidate
lists — performance and always-on — because a model that wins in TOPS can
lose in tokens-per-watt, and the power state, not the peak score, decides
which list is consulted.
