# EAI-Min runtime API (`eai_min/runtime.h`, `eai_min/runtime_llama.h`)

`eai_min_runtime_t` is a small wrapper around the generic runtime contract (`eai_runtime_t` / `eai_runtime_ops_t` in `common/include/eai/runtime_contract.h`). It picks a backend vtable, loads a model, and turns a text prompt into a NUL-terminated text reply. Two backends are in the tree. The **stub backend** (`eai_runtime_stub_ops`) is always built. It either runs a small dense (fully connected) network read from an `EAIM` binary file, or, if the file cannot be used, returns a fixed placeholder string. The **llama.cpp backend** (`eai_runtime_llama_ops`) is only compiled when CMake is run with `-DEAI_LLAMA_CPP=ON`. ONNX and TFLite are not implemented: choosing them gives the stub backend.

## Source files

- `min/include/eai_min/runtime.h`: `eai_min_runtime_t`, wrapper functions, `eai_runtime_stub_ops`
- `min/include/eai_min/runtime_llama.h`: `eai_runtime_llama_ops` and three function declarations, only when `EAI_LLAMA_CPP_ENABLED` is defined
- `min/src/runtime.c`: EAIM parser, dense forward pass, stub backend, wrapper
- `min/src/runtime_llama.c`: llama.cpp backend (whole file is inside `#ifdef EAI_LLAMA_CPP_ENABLED`)
- `common/include/eai/runtime_contract.h`, `common/src/runtime_contract.c`: generic `eai_runtime_*` functions the wrapper calls
- `tests/test_min.c`: `test_load_*_falls_back`, `test_min_runtime_infer_bounds_and_null_guards`, `test_min_runtime_reload_and_stub_ops_guards`

## Types

```c
typedef struct {
    eai_runtime_t        base;
    const char          *model_path;
    uint32_t             max_tokens;
    float                temperature;
    bool                 initialized;
} eai_min_runtime_t;
```

- `base` is the generic runtime: `ops` (backend vtable), `ctx` (backend private data), `loaded`, and a copy of the `eai_model_manifest_t`.
- `model_path` is **borrowed**: it points at the caller's string and is not copied.
- `max_tokens` (default 256) and `temperature` (default 0.7) are set by `eai_min_runtime_create` but **no backend reads them**. The llama.cpp backend has its own fixed limit of 256 generated tokens and always picks the highest-scoring token (greedy decoding).

`eai_runtime_type_t` (from `eai/manifest.h`) has the values `EAI_RUNTIME_LLAMA_CPP`, `EAI_RUNTIME_ONNX`, `EAI_RUNTIME_TFLITE` and `EAI_RUNTIME_CUSTOM`.

## Functions

```c
eai_status_t eai_min_runtime_create(eai_min_runtime_t *rt, eai_runtime_type_t type);
eai_status_t eai_min_runtime_load(eai_min_runtime_t *rt, const char *model_path,
                                   const eai_model_manifest_t *manifest);
eai_status_t eai_min_runtime_infer(eai_min_runtime_t *rt,
                                    const char *prompt,
                                    char *output, size_t output_size);
void         eai_min_runtime_destroy(eai_min_runtime_t *rt);

extern const eai_runtime_ops_t eai_runtime_stub_ops;
#ifdef EAI_LLAMA_CPP_ENABLED
extern const eai_runtime_ops_t eai_runtime_llama_ops;
#endif
```

### `eai_min_runtime_create`

Zeroes `*rt`, chooses a backend, calls `eai_runtime_init(&rt->base, ops)` (which calls `ops->init`), then sets `max_tokens = 256`, `temperature = 0.7f`, `initialized = true`.

| `type` | Backend used |
|---|---|
| `EAI_RUNTIME_LLAMA_CPP` | `eai_runtime_llama_ops` if built with `EAI_LLAMA_CPP_ENABLED`, otherwise `eai_runtime_stub_ops` |
| `EAI_RUNTIME_ONNX` | `eai_runtime_stub_ops` (logged as "using stub") |
| `EAI_RUNTIME_TFLITE` | `eai_runtime_stub_ops` (logged as "using stub") |
| `EAI_RUNTIME_CUSTOM` or any other value | `eai_runtime_stub_ops` |

Returns `EAI_ERR_INVALID` if `rt` is NULL, the status of `ops->init()` if that fails (in which case `initialized` stays false), or `EAI_OK`.

### `eai_min_runtime_load`

Returns `EAI_ERR_INVALID` if `rt` is NULL or not initialized. Otherwise calls `eai_runtime_load(&rt->base, manifest, model_path)`, which:

- returns `EAI_ERR_INVALID` if `manifest` or `model_path` is NULL, and `EAI_ERR_UNSUPPORTED` if the backend has no `load_model`;
- unloads any model already loaded first, and returns the unload error if that fails;
- calls `ops->load_model`, and on success sets `base.loaded = true` and copies `*manifest` by value.

After it returns, `rt->model_path` is set to `model_path` on `EAI_OK`. It is set to NULL if the call failed and the runtime is left unloaded. It is left as it was if the old model could not be unloaded.

**Stub backend: load almost always succeeds.** When the file is missing, empty, 64 MiB or larger, cannot be read in full, or is not a valid EAIM file, the stub logs this and goes into *placeholder mode* (`ctx = NULL`, `loaded = true`) and returns `EAI_OK`. A `EAI_OK` from load therefore does not mean that model weights were loaded. To check, look at `rt->base.ctx != NULL` (stub backend only), or run an inference and look at the reply format. The only stub load failures are NULL arguments (`EAI_ERR_INVALID`). An out-of-memory error inside the parser also falls back to placeholder mode.

### `eai_min_runtime_infer`

1. Returns `EAI_ERR_INVALID` if `rt`, `prompt` or `output` is NULL or `output_size == 0`. `output` is not touched in this case.
2. Returns `EAI_ERR_RUNTIME` if the runtime is not initialized or no model is loaded. `output` is not touched.
3. Builds an `eai_inference_input_t` with `text = prompt` and `text_len = strlen(prompt)`, and calls `eai_runtime_infer()`. If the backend fails, it writes `output[0] = '\0'` and returns the backend status.
4. On success, copies `min(out.text_len, 4095, output_size - 1)` bytes and adds a NUL terminator. If the reply is cut short, this happens silently and the call still returns `EAI_OK`.

The `eai_inference_output_t` (with a 4096-byte `text` field) sits on the stack inside this function. Confidence, token count and latency are thrown away: this wrapper only returns text. To get those values, call `eai_runtime_infer(&rt->base, &in, &out)` yourself.

### `eai_min_runtime_destroy`

Safe to call with NULL. If a model is loaded, calls `eai_runtime_unload()`, then `eai_runtime_shutdown()`, then sets `model_path = NULL` and `initialized = false`. The struct itself belongs to the caller and is not freed.

## Stub backend (`eai_runtime_stub_ops`)

`.name = "stub"`. It provides `init`, `load_model`, `infer`, `unload_model` and `shutdown`. The adaptive operations (`load_adapter`, `train_step`, and the others) are NULL, so the generic `eai_runtime_*` adaptive calls return `EAI_ERR_UNSUPPORTED` for this backend.

- **load_model**: if `rt->ctx` or `rt->loaded` is set, it frees the previous model first, so calling `eai_runtime_stub_ops.load_model` directly does not leak. It then opens the file in binary mode and reads the whole file into a heap buffer (only files with size > 0 and < 64 MiB). It parses the buffer as EAIM (see below) and frees the buffer. If parsing succeeds, the parsed `eaim_model_t` is stored in `rt->ctx`. If anything fails, it uses placeholder mode as described above.
- **infer**, dense model loaded:
  - The prompt is turned into an input vector of `input_dim` floats, zero-filled: `input[i] = (unsigned char)text[i] / 255.0f` for `i < min(text_len, input_dim)`. Bytes after `input_dim` are **ignored**. There is no hashing or folding, even though a source comment calls it hashing, and there is no tokenisation.
  - The vector goes through every layer (see "Forward pass").
  - The result is the argmax over `output_dim`. Reply text: `class=<index> confidence=<value %.4f>`. `confidence` is the raw output value at that index (a probability only if the last layer uses softmax). `tokens_used = text_len`, `latency_ms = 1` (fixed value, not measured).
  - Two `float[4096]` arrays (32 KiB in total) are placed on the stack for the input and output vectors.
- **infer**, placeholder mode: reply `[stub] inference result for input`, `confidence = 0.95`, `tokens_used = 12`, `latency_ms = 1`. The prompt is ignored.
- **unload_model**: frees the layers, the scratch buffers and the model struct, then clears `ctx` and `loaded`. Always returns `EAI_OK`.
- **shutdown**: unloads if a model is loaded.

## EAIM dense-layer model file format

This is exactly what `eaim_model_load()` in `min/src/runtime.c` accepts. All integers are unsigned 32-bit little-endian. All weights are IEEE-754 float32 little-endian. There is no padding or alignment.

### Header (32 bytes)

| Offset | Size | Field | Rule checked by the parser |
|---|---|---|---|
| 0 | 4 | magic | Bytes `E` `A` `I` `M` (read as LE u32 `0x4D494145`) |
| 4 | 4 | version | Must be `1` |
| 8 | 4 | num_layers | `1..16` |
| 12 | 4 | input_dim | `1..4096` |
| 16 | 4 | output_dim | `1..4096` |
| 20 | 4 | total_params | Not read |
| 24 | 8 | reserved | Not read |

### Layer descriptors (`num_layers` x 16 bytes, starting at offset 32)

| Offset | Field | Rule |
|---|---|---|
| +0 | rows | `1..4096`. Output size of the layer. |
| +4 | cols | `1..4096`. Must equal `input_dim` for layer 0, and the previous layer's `rows` for later layers. |
| +8 | bias_count | Must equal `rows` |
| +12 | activation | `0` = none, `1` = ReLU, `2` = softmax. **Not validated**: any other value is accepted and treated as none. |

The last layer's `rows` must equal `output_dim`.

### Weight data (right after the descriptors)

For each layer in order: `rows * cols` float32 weights in row-major order (row `r` holds the weights that produce output `r`), then `rows` float32 biases. The parser checks that each layer's data fits in the file. Bytes after the last layer are ignored. The minimum file size is `32 + 16*num_layers + 4*sum(rows*cols + rows)`.

Any rule violation makes `eaim_model_load` return `EAI_ERR_INVALID` (or `EAI_ERR_NOMEM` if an allocation fails). The stub then logs `binary parse failed, falling back to stub` and goes into placeholder mode.

### Forward pass

For each layer: `out[r] = bias[r] + sum_c W[r][c] * in[c]`, then the activation. Softmax subtracts the maximum before calling `expf` and divides by the sum, skipping the division if the sum is 0. Two scratch buffers sized to the largest dimension are swapped between layers. All math is plain scalar float32 with no SIMD and no quantised types.

### Building a test file

A single identity layer, 2 inputs to 2 outputs, with bias `{0, 0.5}`:

```python
import struct
hdr  = b"EAIM" + struct.pack("<IIIII", 1, 1, 2, 2, 0) + b"\0" * 8
desc = struct.pack("<IIII", 2, 2, 2, 0)            # rows, cols, bias_count, act=none
data = struct.pack("<6f", 1, 0, 0, 1, 0.0, 0.5)    # W row-major, then bias
open("identity.eaim", "wb").write(hdr + desc + data)
```

Running this with the prompt `"\x10\x01"` gives the input `[16/255, 1/255]`, and the reply is `class=1 confidence=0.5039` (checked with a local build, see the PR notes).

## llama.cpp backend (`runtime_llama.h`, `runtime_llama.c`)

How to build it:

```sh
cmake -S . -B build -DEAI_LLAMA_CPP=ON -Dllama_DIR=/path/to/llama.cpp/lib/cmake/llama
```

`EAI_LLAMA_CPP` (default `OFF`, top-level `CMakeLists.txt`) adds `min/src/runtime_llama.c` to `eai_min` and defines `EAI_LLAMA_CPP_ENABLED` as a PUBLIC compile definition. CMake then runs `find_package(llama QUIET)` and links `llama` if it is found. If it is not found, CMake prints a warning and goes on, and the build then fails at compile or link time because `llama.h` and the llama symbols are missing.

Behaviour (`eai_runtime_llama_ops`, `.name = "llama.cpp"`):

| Op | Behaviour |
|---|---|
| `init` | Calls `llama_backend_init()` and allocates a context with `n_ctx = 2048` and `n_threads = 4` (fixed values, not configurable). |
| `load_model` | `llama_load_model_from_file(model_path, defaults)` (`EAI_ERR_IO` on failure), then `llama_new_context_with_model` (`EAI_ERR_RUNTIME` on failure). The manifest is ignored apart from the generic copy in `eai_runtime_load`. |
| `infer` | Tokenises the prompt (with BOS added), decodes it in one batch, then generates up to 256 tokens with greedy argmax over the logits, stopping at an end-of-generation token. Pieces that would overflow `out->text` are dropped (no error). Sets `tokens_used`, `confidence = 0.9` (fixed value), and `latency_ms` from `clock()` (processor time, not wall-clock time). Clears the KV cache afterwards, so no conversation state is kept between calls. `llama_decode` return values are not checked. |
| `unload_model` | Frees the context and model. Always returns `EAI_OK`. |
| `shutdown` | Unloads, frees the context, calls `llama_backend_free()`. |
| `load_adapter` | `llama_model_apply_lora_from_file(model, path, 1.0, NULL, 0)`. Returns `EAI_ERR_ADAPTER` on failure. |
| `unload_adapter` | Only clears the "adapter loaded" flag and path. The adapter weights stay applied to the model. Reload the model to remove them. |
| `train_step`, `save_checkpoint` | Return `EAI_ERR_UNSUPPORTED`. |
| `get_training_state` | Reports `adapter_loaded` and `adapter_path`. Other fields are zero. |

`runtime_llama.h` also declares `eai_llama_load_model()`, `eai_llama_infer()` and `eai_llama_unload()`, but **no source file defines them**. Calling them gives an undefined-symbol link error. Use the ops table through `eai_min_runtime_*` instead.

The backend calls llama.cpp functions from older releases (`llama_load_model_from_file`, `llama_new_context_with_model`, `llama_batch_add`, `llama_model_apply_lora_from_file`, `llama_kv_cache_clear`, and `llama_tokenize`/`llama_token_to_piece` taking a model). Some of these have been renamed or removed in newer llama.cpp, and `llama_batch_add` comes from llama.cpp's `common` helpers rather than `llama.h`. This backend was not built for this document, so which llama.cpp versions it works with is not known.

## Example

```c
#include "eai_min/runtime.h"
#include <stdio.h>
#include <string.h>

int main(void)
{
    eai_min_runtime_t rt;
    if (eai_min_runtime_create(&rt, EAI_RUNTIME_CUSTOM) != EAI_OK) return 1;

    eai_model_manifest_t man;
    memset(&man, 0, sizeof(man));
    strcpy(man.name, "identity");

    /* EAI_OK even if the file is missing: check base.ctx to see which mode is active */
    eai_status_t s = eai_min_runtime_load(&rt, "identity.eaim", &man);
    printf("load=%d dense=%s\n", (int)s, rt.base.ctx ? "yes" : "no (placeholder)");

    char out[128];
    s = eai_min_runtime_infer(&rt, "\x10\x01", out, sizeof(out));
    printf("infer=%d reply=%s\n", (int)s, out);

    eai_min_runtime_destroy(&rt);
    return 0;
}
```

## Limitations

- Not thread-safe as observed: there is no locking, and the dense model's scratch buffers are shared state in `ctx`, so two threads must not run inference on the same runtime at once.
- The stub "dense model" path is a classifier demo. It does not tokenise and does not generate text.
- A successful load can mean placeholder mode. Code that must have real weights has to check `rt.base.ctx` (stub) or check the reply.
- `max_tokens` and `temperature` in `eai_min_runtime_t` have no effect.
- The stub infer path needs about 32 KiB of stack, plus about 4 KiB in `eai_min_runtime_infer`.
- Files of 64 MiB or larger are never parsed by the stub. They silently go to placeholder mode.
