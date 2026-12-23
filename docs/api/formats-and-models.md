# Model formats and model registry (`eai_formats`, `eai_models`)

Two small modules describe models on disk. `formats/` (static library
`eai_formats`) contains a GGUF reader that loads header metadata, scalar
key/value pairs, the tensor directory and the raw data section into memory;
an ONNX reader that walks the protobuf wire format to check that the file is
structurally well-formed and extracts only the IR version; and a format
detector that picks between them by magic bytes or file extension. Neither
loader produces a runnable graph: `eai_onnx_to_graph` is a placeholder that
returns `EAI_ERR_NOT_IMPLEMENTED`, and GGUF tensors are exposed as untyped
views. `models/` (static library `eai_models`) is a compile-time table of 12
curated quantized LLMs (llama.cpp GGUF files) with lookup helpers; it holds
metadata only and does not download or load anything.

## Source files

- `formats/include/eai/gguf.h` - GGUF types and API
- `formats/include/eai/onnx.h` - ONNX types and API
- `formats/src/gguf_loader.c` - GGUF reader
- `formats/src/onnx_loader.c` - ONNX protobuf validator
- `formats/src/format_registry.c` - `eai_format_detect`, `eai_format_load` (no public header)
- `formats/CMakeLists.txt` - `eai_formats` STATIC, links `eai_common` and `eai_accel` (PUBLIC)
- `models/models.h`, `models/models.c` - model registry
- `models/CMakeLists.txt` - `eai_models` STATIC, links `eai_common`
- Tests: `tests/test_formats.c`, `tests/test_formats_extended.c`, `tests/test_models.c`

## Build options

| CMake option | Default | Effect |
|---|---|---|
| `EAI_BUILD_FORMATS` | `ON` | Adds `formats/` and installs `eai_formats` plus `formats/include/eai`. Requires `EAI_BUILD_ACCEL` (it links `eai_accel` and includes `eai/accel.h`). |
| (none) | - | `models/` is always added by the top-level `CMakeLists.txt`. `eai_models` is not installed and is linked only by `eai_test_models`. |

## Format detection (`format_registry.c`)

The enum and both functions are defined only in `format_registry.c`; there is
no header. Callers must declare them, as the tests do:

```c
typedef enum { EAI_FORMAT_UNKNOWN = 0, EAI_FORMAT_GGUF = 1, EAI_FORMAT_ONNX = 2 } eai_format_t;
extern eai_format_t eai_format_detect(const char *path);
extern eai_status_t eai_format_load(const char *path, void *ctx, eai_format_t *out_format);
```

- `eai_format_detect` opens the file and reads 4 bytes. `GGUF` (`47 47 55 46`)
  gives `EAI_FORMAT_GGUF`. A first byte of `0x08` (protobuf field 1, varint,
  which is `ir_version` in an ONNX `ModelProto`) gives `EAI_FORMAT_ONNX`.
  Otherwise the extension `.gguf` or `.onnx` (case-sensitive) decides. A NULL
  path, an unopenable file or a file shorter than 4 bytes gives
  `EAI_FORMAT_UNKNOWN` (the extension is not consulted in that case).
- `eai_format_load` writes the detected format to `*out_format` (if
  non-NULL) and calls `eai_gguf_load` or `eai_onnx_load`, casting `ctx` to
  `gguf_context_t *` or `onnx_context_t *`. Unknown format returns
  `EAI_ERR_FORMAT`. The caller must know which context type to pass before
  calling, or pass storage large enough for either; nothing checks this.

## GGUF reader

```c
#define GGUF_MAGIC 0x46554747 /* "GGUF" in little-endian */

eai_status_t eai_gguf_load(const char *path, gguf_context_t *ctx);
void         eai_gguf_free(gguf_context_t *ctx);
const char  *eai_gguf_get_str(const gguf_context_t *ctx, const char *key);
int          eai_gguf_get_int(const gguf_context_t *ctx, const char *key, int default_val);
eai_status_t eai_gguf_get_tensor(const gguf_context_t *ctx, const char *name, eai_tensor_t *tensor);
```

Types: `gguf_value_type_t` (`GGUF_TYPE_UINT8` = 0 ... `GGUF_TYPE_FLOAT64` = 12,
matching the GGUF spec), `gguf_kv_t` (`key`, `type`, value union),
`gguf_tensor_info_t` (`name`, `ndim`, `shape[EAI_TENSOR_MAX_DIMS]`, GGML
`dtype`, `offset`, `size`), and `gguf_context_t` (`magic`, `version`,
`n_tensors`, `n_kv`, `kv`, `tensors`, `data`, `data_size`).

### What `eai_gguf_load` parses

1. Zeroes `*ctx`, opens the file (`EAI_ERR_IO` on failure). NULL arguments give `EAI_ERR_INVALID`.
2. Reads magic (must equal `GGUF_MAGIC`, else `EAI_ERR_FORMAT`), `version`
   (any value accepted; the comment says v3 but no check is made), `n_tensors`
   and `n_kv` (short read gives `EAI_ERR_FORMAT`). Host byte order is assumed
   (little-endian files only).
3. If `0 < n_kv < 100000`, reads each key/value. Strings are length-prefixed
   (`uint64`) and limited to 65536 bytes. Scalar types are stored in the
   union; `GGUF_TYPE_STRING` is heap-allocated into `value.str`.
   `GGUF_TYPE_ARRAY` values are **skipped**, not stored (at most 1,000,000
   elements are skipped; nested arrays are not handled). An unknown type is
   logged and consumes no bytes. If reading a key fails, the remaining KVs are
   abandoned with a warning, but loading continues.
4. If `0 < n_tensors < 100000`, reads each tensor-info record: name,
   `ndim` (more than `EAI_TENSOR_MAX_DIMS` (8), or a short read, frees the
   context and returns `EAI_ERR_FORMAT`), `shape[]`, GGML type and `offset`.
   `size` is never filled in and stays 0.
5. Aligns the current position up to 32 bytes (the `general.alignment` key is
   ignored) and reads everything from there to end of file into a `malloc`'d
   buffer `ctx->data` (not memory-mapped). `data_size` is the number of bytes
   actually read. If the aligned position is at or past EOF, `data` is NULL
   and `data_size` 0 and `EAI_OK` is returned.

Other errors: `EAI_ERR_NOMEM` on allocation failure, `EAI_ERR_IO` on
`fseek`/`ftell` failure. On these paths the context is freed.

### Accessors

- `eai_gguf_get_str` returns the stored string for the first key that matches
  and has type `GGUF_TYPE_STRING`, or NULL. The pointer is owned by `ctx`.
- `eai_gguf_get_int` returns the value of the first matching key if it is
  `INT16`, `UINT16`, `INT32` or `UINT32` (UINT32 is cast to `int`); any other
  type, or no match, returns `default_val`. 8-bit, 64-bit, float and bool
  values are not converted.
- `eai_gguf_get_tensor` fills `*tensor` with a non-owning view:
  `dtype` is always `EAI_DTYPE_F32` (GGML type is not mapped; there is a
  TODO), `ndim`/`shape` are copied, `strides` and `data_size` are left 0, and
  `data` points at `ctx->data + offset` only if `offset < data_size`
  (otherwise NULL). The tensor's extent is not checked against the data
  section. Returns `EAI_ERR_NOT_FOUND` if no tensor has that name,
  `EAI_ERR_INVALID` for NULL arguments. The view is invalid after
  `eai_gguf_free`. Because `data_size` is 0, the CPU accelerator backend
  rejects such a tensor.
- `eai_gguf_free` frees keys, string values, tensor names, the tensor array
  and the data buffer, then zeroes the context. Safe on a zeroed context.

## ONNX reader

```c
eai_status_t eai_onnx_load(const char *path, onnx_context_t *ctx);
void         eai_onnx_free(onnx_context_t *ctx);
eai_status_t eai_onnx_to_graph(const onnx_context_t *ctx, eai_compute_graph_t *graph);
```

`onnx_context_t` declares `model_name`, `ir_version`, `opset_version`,
`nodes` (`onnx_node_t`), `node_count`, `initializers` (`onnx_tensor_t`) and
`initializer_count`, but `eai_onnx_load` fills **only `ir_version`**. All other
fields stay zero/NULL.

`eai_onnx_load`:

- `EAI_ERR_INVALID` for NULL arguments; `EAI_ERR_IO` if the file cannot be
  opened, sized or fully read; `EAI_ERR_FORMAT` if the file is empty or larger
  than 500 MiB; `EAI_ERR_NOMEM` if the buffer cannot be allocated.
- Reads the whole file into memory and validates it as a protobuf
  `ModelProto`, recursing into nested messages according to a schema table
  derived from `onnx.proto3` (graph, node, attribute, tensor, value_info,
  function, training info, sparse tensor, type, shape, sharding messages).
  It checks varint encoding (max 10 bytes), field numbers (1 .. 2^29-1),
  that known message fields use the length-delimited wire type, that every
  length fits in its parent, and a nesting depth limit of 16
  (`ONNX_PB_MAX_DEPTH`). Wire types 3/4 (groups) are rejected. Any violation
  returns `EAI_ERR_FORMAT`.
- Stores `ModelProto` field 1 (varint) as `ir_version`, logs the offset of the
  graph (field 7), frees the buffer and returns `EAI_OK`. External data files
  are not opened.

`eai_onnx_to_graph` zeroes `*graph` and returns `EAI_ERR_NOT_IMPLEMENTED`
(`EAI_ERR_INVALID` for NULL arguments). `eai_onnx_free` frees all owned
strings and arrays and zeroes the context.

## Model registry (`models/models.h`)

```c
extern const eai_model_info_t EAI_MODELS[];
extern const int EAI_MODEL_COUNT;

const eai_model_info_t *eai_model_find(const char *name);
const eai_model_info_t *eai_model_find_by_tier(eai_model_tier_t tier);
const eai_model_info_t *eai_model_find_best_fit(uint32_t ram_mb, uint32_t storage_mb);
void eai_model_list(void);
```

Types:

- `eai_quant_t`: `EAI_QUANT_F32`, `F16`, `Q8_0`, `Q5_1`, `Q5_0`, `Q4_1`,
  `Q4_0`, `Q3_K`, `Q2_K`, `IQ2` (values 0..9). Only `Q2_K`, `Q3_K`, `Q4_0` and
  `Q5_1` appear in the table.
- `eai_model_runtime_t` is a typedef of `eai_runtime_type_t` from
  `eai/manifest.h` (`EAI_RUNTIME_LLAMA_CPP`, `ONNX`, `TFLITE`, `CUSTOM`).
  Every entry uses `EAI_RUNTIME_LLAMA_CPP`.
- `eai_model_tier_t`: `EAI_MODEL_TIER_MICRO` (< 100 MB), `TINY` (100-500 MB),
  `SMALL` (500 MB-2 GB), `MEDIUM` (2-4 GB), `LARGE` (4 GB+), per the header
  comments.
- `eai_model_info_t`: `name`, `family`, `description`, `quant`, `runtime`,
  `tier`, `param_count_m`, `context_len`, `ram_mb`, `storage_mb`,
  `tokens_per_sec` (approximate, on the target hardware), `target_hardware`,
  `license`, `gguf_file`, and adaptive-training fields `train_ram_mb`,
  `lora_supported`, `lora_adapter_mb`.

Functions:

- `eai_model_find` - exact, case-sensitive name match; NULL if not found or `name` is NULL.
- `eai_model_find_by_tier` - first entry in table order with that tier, or NULL.
- `eai_model_find_best_fit` - among entries with `ram_mb <= ram_mb` and
  `storage_mb <= storage_mb`, the one with the largest `param_count_m`
  (the first one wins a tie); NULL if none fits.
- `eai_model_list` - prints a table (name, family, params, RAM, storage, tier,
  LoRA, hardware) to **stderr**.

All returned pointers refer to the static table; nothing is allocated, and the
functions are read-only and safe to call from any thread.

### Registered models

| `name` | Tier | Quant | Params (M) | Context | RAM MB | Storage MB |
|---|---|---|---|---|---|---|
| `tinyllama-1.1b-q2k` | MICRO | Q2_K | 1100 | 512 | 80 | 60 |
| `phi-1.5-q4` | TINY | Q4_0 | 1300 | 2048 | 200 | 150 |
| `qwen2-0.5b-q4` | TINY | Q4_0 | 500 | 4096 | 120 | 90 |
| `smollm-360m-q5` | TINY | Q5_1 | 360 | 2048 | 100 | 75 |
| `phi-2-q4` | SMALL | Q4_0 | 2700 | 2048 | 600 | 500 |
| `gemma-2b-q4` | SMALL | Q4_0 | 2000 | 8192 | 800 | 650 |
| `phi-mini-q4` | SMALL | Q4_0 | 3800 | 4096 | 2048 | 2300 |
| `qwen2-1.5b-q4` | SMALL | Q4_0 | 1500 | 4096 | 500 | 400 |
| `llama-3.2-3b-q4` | MEDIUM | Q4_0 | 3000 | 8192 | 2500 | 2000 |
| `mistral-7b-q3k` | MEDIUM | Q3_K | 7000 | 8192 | 3500 | 3000 |
| `llama-3.2-8b-q4` | LARGE | Q4_0 | 8000 | 8192 | 6000 | 5000 |
| `qwen2.5-7b-q4` | LARGE | Q4_0 | 7000 | 32768 | 5500 | 4500 |

All entries have `lora_supported = true`. The figures are the values compiled
into `models/models.c`; they are curated estimates, not measured by this
repository. The comment above `EAI_MODELS` states the capacity rule for the
`target_hardware` strings.

## Example

From `tests/test_formats_extended.c` (GGUF through the detector):

```c
#include "eai/gguf.h"

typedef enum { EAI_FORMAT_UNKNOWN = 0, EAI_FORMAT_GGUF = 1, EAI_FORMAT_ONNX = 2 } eai_format_t;
extern eai_status_t eai_format_load(const char *path, void *ctx, eai_format_t *out_format);

int print_arch(const char *path)
{
    gguf_context_t ctx;
    eai_format_t fmt = EAI_FORMAT_UNKNOWN;
    if (eai_format_load(path, &ctx, &fmt) != EAI_OK || fmt != EAI_FORMAT_GGUF)
        return -1;   /* note: an ONNX file would have been loaded into ctx as onnx_context_t */

    const char *arch = eai_gguf_get_str(&ctx, "general.architecture");
    int ctx_len = eai_gguf_get_int(&ctx, "llama.context_length", 0);
    printf("arch=%s ctx=%d tensors=%llu\n", arch ? arch : "?", ctx_len,
           (unsigned long long)ctx.n_tensors);
    eai_gguf_free(&ctx);
    return 0;
}
```

Model lookup:

```c
#include "models.h"

const eai_model_info_t *m = eai_model_find_best_fit(1024, 1024);  /* phi-2-q4 (2700M params, 600 MB RAM) */
if (m) printf("%s -> %s\n", m->name, m->gguf_file);
```

## Limitations

- GGUF: array metadata (including tokenizer vocabularies) is discarded;
  64-bit integer, float and bool KVs are stored but have no accessor;
  tensor dtypes are not mapped; per-tensor `size` is not computed; the whole
  data section is read into RAM; alignment is fixed at 32; big-endian files
  are not supported; when `n_kv` or `n_tensors` is 100000 or more that section is skipped without consuming its bytes, so later sections are read from the wrong offset; many per-field `fread` results are not checked, so a
  truncated or malformed file can produce garbage values rather than an error.
- ONNX: validation only. No nodes, initializers, opset, names or shapes are
  extracted, and no graph can be built. Files over 500 MiB are refused.
- `eai_format_detect`/`eai_format_load` have no public header.
- No loader is thread-safe with respect to a shared context; separate
  contexts are independent.
- The model registry is static metadata; nothing in `formats/` or the CLI
  consults it.
