# Accelerator and tensor API (`eai_accel`)

The `accel/` module provides a small tensor type, a description of a compute
graph made of operations over those tensors, and a registry of accelerator
backends that follow an ExecuTorch-style delegate shape (`init`,
`can_handle`, `prepare`, `execute`, `get_info`, `shutdown`). Only the CPU
reference backend executes anything: it implements float32 `MATMUL`, `ADD`,
`MUL`, `RELU`, `SOFTMAX` and `LAYERNORM`. The Vulkan, CoreML/Metal and
Qualcomm QNN backends are stubs that report which ops they would claim but
return `EAI_ERR_NOT_IMPLEMENTED` from `prepare` and `execute`, and the
dispatcher runs every graph on the CPU backend regardless. The design intent
for the delegate HAL is described in
[accelerator-hal-delegate.md](../track1/accelerator-hal-delegate.md) and
[accelerator-hal-ternary-tier.md](../track1/accelerator-hal-ternary-tier.md);
this page documents what the code on master does today.

## Source files

- `accel/include/eai/accel.h` - public header (types, tensor API, backend ops table, registry)
- `accel/src/tensor.c` - `eai_tensor_*`, `eai_dtype_size`
- `accel/src/accel.c` - registry, `eai_accel_dispatch`, `eai_compute_graph_destroy`
- `accel/src/backend_cpu.c` - CPU reference backend (`eai_accel_cpu_ops`)
- `accel/src/backend_vulkan.c` - Vulkan stub (`eai_accel_vulkan_ops`, only with `EAI_ACCEL_VULKAN`)
- `accel/src/backend_coreml.m` - CoreML stub (`eai_accel_coreml_ops`, only with `EAI_ACCEL_COREML` on Apple)
- `accel/src/backend_qnn.c` - QNN stub (`eai_accel_qnn_ops`, only with `EAI_ACCEL_QNN`)
- `accel/CMakeLists.txt` - builds the static library `eai_accel` (links `eai_common`, and `m` on UNIX)
- Tests: `tests/test_accel.c`, `tests/test_tensor.c`, `tests/test_accel_backend.c`

Status codes (`eai_status_t`, `EAI_OK`, `EAI_ERR_*`) come from
`common/include/eai/types.h`, which `accel.h` includes.

## Build options

| CMake option | Default | Effect |
|---|---|---|
| `EAI_BUILD_ACCEL` | `ON` | Adds `accel/` and builds `eai_accel` (tensor.c, accel.c, backend_cpu.c). Also required by the format loaders' tests and by the developer tools. |
| `EAI_ACCEL_VULKAN` | `OFF` | Adds `backend_vulkan.c` and defines `EAI_ACCEL_VULKAN` (PUBLIC). No Vulkan SDK is found or linked. Currently fails to compile with GCC 14 or newer: `backend_vulkan.c` calls `strncpy` without including `<string.h>`, which those compilers treat as an error (observed with GCC 16.2). |
| `EAI_ACCEL_COREML` | `OFF` | Only honoured when `APPLE`: adds `backend_coreml.m`, defines `EAI_ACCEL_COREML`, links `-framework Foundation -framework CoreML`. Ignored on other hosts. |
| `EAI_ACCEL_QNN` | `OFF` | Adds `backend_qnn.c` and defines `EAI_ACCEL_QNN`. No QNN SDK is found or linked. |

There is no `EAI_ACCEL_CUDA` option: `EAI_BACKEND_CUDA` exists in the enum but
no backend source implements it.

## Data types

```c
typedef enum {
    EAI_DTYPE_F32  = 0, EAI_DTYPE_F16  = 1, EAI_DTYPE_BF16 = 2,
    EAI_DTYPE_INT8 = 3, EAI_DTYPE_INT4 = 4, EAI_DTYPE_Q4_0 = 5,
    EAI_DTYPE_Q4_1 = 6, EAI_DTYPE_Q8_0 = 7, EAI_DTYPE_INT32 = 8,
} eai_dtype_t;
```

`size_t eai_dtype_size(eai_dtype_t dtype)` returns the per-element byte size
used for allocation: 4 for `F32`/`INT32`, 2 for `F16`/`BF16`, and 1 for
`INT8`, `INT4`, `Q4_0`, `Q4_1` and `Q8_0`. Unknown values return 0. Note that
the packed and block-quantized types are sized at one byte per element, so a
tensor of those types is over-allocated relative to the real packed layout
(INT4 packs two per byte; GGUF Q4_0/Q8_0 use blocks with scales). Only
`EAI_DTYPE_F32` is accepted by any kernel.

## Tensors

```c
#define EAI_TENSOR_MAX_DIMS 8

typedef struct {
    eai_dtype_t dtype;
    int         ndim;
    int64_t     shape[EAI_TENSOR_MAX_DIMS];
    int64_t     strides[EAI_TENSOR_MAX_DIMS];   /* in elements, not bytes */
    void       *data;
    size_t      data_size;                       /* bytes addressable from data */
    bool        owns_data;
} eai_tensor_t;
```

| Function | Behaviour |
|---|---|
| `eai_status_t eai_tensor_create(eai_tensor_t *t, eai_dtype_t dtype, const int64_t *shape, int ndim);` | Zeroes `*t`, copies the shape, computes row-major strides and allocates a zero-filled buffer with `calloc`. Sets `owns_data = true`. Returns `EAI_ERR_INVALID` for NULL `t`/`shape`, `ndim` outside `1..8`, any dimension `<= 0`, an element count that overflows `int64_t`, a byte size that overflows `size_t`, or an unknown dtype. Returns `EAI_ERR_NOMEM` if allocation fails. On an error after the initial `memset`, `*t` is left partially filled but owns no memory. |
| `eai_status_t eai_tensor_create_view(eai_tensor_t *t, eai_tensor_t *src, const int64_t *offset, const int64_t *shape, int ndim);` | Makes a non-owning view into `src`. `offset` may be NULL (all zeros). The view reuses `src->strides`, so it is strided (non-contiguous) whenever it is narrower than the source in a non-leading dimension. Rejected with `EAI_ERR_INVALID` when `ndim > src->ndim`, `src->data` is NULL, any `shape[i] <= 0` or `offset[i] < 0`, `offset[i] + shape[i] > src->shape[i]`, or the byte span does not fit in `src->data_size`. `*t` is not touched when the view is refused. On success `data_size` is the span from the view's base to its last addressable element and `owns_data = false`. |
| `void eai_tensor_destroy(eai_tensor_t *t);` | Frees `data` only when `owns_data` is true, then zeroes `*t`. Safe on NULL and on views. |
| `int64_t eai_tensor_numel(const eai_tensor_t *t);` | Product of `shape[0..ndim)`, or 0 for NULL / `ndim <= 0`. No overflow check. |

Ownership: a view must not outlive its source; nothing tracks this. Copying an
owning `eai_tensor_t` by value (as the tests do when building a graph's tensor
array) copies the pointer, so only one of the copies may be destroyed.

## Operations and compute graphs

```c
typedef enum {
    EAI_OP_MATMUL = 0, EAI_OP_CONV2D, EAI_OP_RELU, EAI_OP_SOFTMAX,
    EAI_OP_LAYERNORM, EAI_OP_EMBEDDING, EAI_OP_ATTENTION, EAI_OP_ADD,
    EAI_OP_MUL, EAI_OP_RESHAPE, EAI_OP_TRANSPOSE, EAI_OP_CUSTOM,
} eai_op_type_t;

typedef struct {
    eai_op_type_t type;
    int           input_count;
    int           output_count;
    int          *input_indices;   /* indices into graph->tensors */
    int          *output_indices;
    const eai_kv_t *attrs;          /* not read by any backend */
    int             attr_count;
} eai_op_t;

typedef struct {
    eai_op_t     *ops;
    int           op_count;
    eai_tensor_t *tensors;
    int           tensor_count;
} eai_compute_graph_t;

void eai_compute_graph_destroy(eai_compute_graph_t *graph);
```

`eai_compute_graph_destroy` assumes the graph was heap-built: it calls
`eai_tensor_destroy` on every tensor, `free(graph->tensors)`, frees each op's
`input_indices` and `output_indices`, `free(graph->ops)`, then zeroes the
struct. Do not call it on a graph whose arrays live on the stack (as in the
example below). No graph builder is provided; callers fill the structs
directly.

## Backends

```c
typedef enum {
    EAI_BACKEND_CPU = 0, EAI_BACKEND_VULKAN = 1, EAI_BACKEND_COREML = 2,
    EAI_BACKEND_QNN = 3, EAI_BACKEND_CUDA = 4,
} eai_backend_type_t;

typedef struct {
    char               name[64];
    eai_backend_type_t type;
    uint64_t           memory_bytes;
    uint32_t           compute_units;
} eai_accel_backend_info_t;

typedef struct {
    const char        *name;
    eai_backend_type_t type;
    eai_status_t (*init)(eai_accel_backend_t *backend, const eai_kv_t *config, int config_count);
    bool         (*can_handle)(eai_accel_backend_t *backend, const eai_op_t *op);
    eai_status_t (*prepare)(eai_accel_backend_t *backend, const eai_compute_graph_t *graph);
    eai_status_t (*execute)(eai_accel_backend_t *backend, const eai_compute_graph_t *graph);
    eai_status_t (*get_info)(eai_accel_backend_t *backend, eai_accel_backend_info_t *info);
    void         (*shutdown)(eai_accel_backend_t *backend);
} eai_accel_backend_ops_t;

struct eai_accel_backend_s {
    const eai_accel_backend_ops_t *ops;
    void                          *ctx;
    bool                           initialized;
};
```

The ops tables are exported as `const` globals but are **not declared in
`accel.h`** and are **never registered automatically**. Callers declare and
register them themselves, as the tests and tools do:

```c
extern const eai_accel_backend_ops_t eai_accel_cpu_ops;
eai_accel_register(&eai_accel_cpu_ops);
```

| Symbol | `name` | Built when | `can_handle` claims | `prepare` / `execute` | `get_info` name |
|---|---|---|---|---|---|
| `eai_accel_cpu_ops` | `"cpu"` | always | MATMUL, ADD, MUL, RELU, SOFTMAX, LAYERNORM | `prepare` returns `EAI_OK` (no-op); `execute` runs the kernels | `"CPU Reference"`, `compute_units = 1`, `memory_bytes = 0` |
| `eai_accel_vulkan_ops` | `"vulkan"` | `EAI_ACCEL_VULKAN` | MATMUL, CONV2D, ATTENTION | stub: `EAI_ERR_NOT_IMPLEMENTED` | `"Vulkan Compute"` |
| `eai_accel_coreml_ops` | `"coreml"` | `EAI_ACCEL_COREML` and Apple | MATMUL, CONV2D | stub: `EAI_ERR_NOT_IMPLEMENTED` | `"CoreML/Metal"` |
| `eai_accel_qnn_ops` | `"qnn"` | `EAI_ACCEL_QNN` | MATMUL, CONV2D, ATTENTION | stub: `EAI_ERR_NOT_IMPLEMENTED` | `"Qualcomm QNN"` |

The stub `init` functions only log "... initialized (stub)" and return
`EAI_OK`; `shutdown` does nothing. All `get_info` implementations return
`EAI_ERR_INVALID` for a NULL `info`. None of the backends reads the `config`
key/value array or uses `ctx`.

### CPU backend execution rules

`cpu_execute` validates the whole graph before running any kernel, so a
refused graph has none of its tensors written. For every op, in order:

- An op type without a CPU kernel (`CONV2D`, `EMBEDDING`, `ATTENTION`,
  `RESHAPE`, `TRANSPOSE`, `CUSTOM`) fails the whole graph with
  `EAI_ERR_UNSUPPORTED`.
- `input_count` must be at least 2 (MATMUL/ADD/MUL) or 1 (others),
  `output_count >= 1`, and the index arrays non-NULL, else `EAI_ERR_INVALID`.
- Every referenced tensor index must be within `0..tensor_count-1` and have
  non-NULL `data` (`EAI_ERR_INVALID`), and be `EAI_DTYPE_F32`
  (`EAI_ERR_UNSUPPORTED`).
- Each tensor's element count must be positive, fit in an `int`, and fit in
  `data_size / sizeof(float)`; each tensor must be contiguous in row-major
  order (strided views are refused). Failures return `EAI_ERR_INVALID`.
- MATMUL: all three tensors 2-D, `a` is `[M,K]`, `b` is `[K,N]`, output
  exactly `[M,N]`, and the output byte range must not overlap either input.
- ADD / MUL: all three tensors have the same element count (no broadcasting).
- RELU / SOFTMAX / LAYERNORM: input and output element counts match; these may
  run in place.

Kernel semantics: MATMUL is a naive triple loop; SOFTMAX and LAYERNORM operate
over the **whole tensor as one flat vector** (not per row); LAYERNORM uses
`eps = 1e-5`, no gamma/beta (the op's `attrs` are ignored). Ops execute
sequentially in array order, so later ops can consume earlier outputs.

## Registry and dispatch

```c
#define EAI_MAX_ACCEL_BACKENDS 8

eai_status_t eai_accel_register(const eai_accel_backend_ops_t *ops);
const eai_accel_backend_ops_t *eai_accel_find(const char *name);
const eai_accel_backend_ops_t *eai_accel_find_by_type(eai_backend_type_t type);
int          eai_accel_list(const eai_accel_backend_ops_t **out, int max);
eai_status_t eai_accel_dispatch(eai_compute_graph_t *graph);
void eai_accel_reset(void);   /* for testing only */
```

- `eai_accel_register` stores the pointer (the table must outlive the
  registry). Returns `EAI_ERR_INVALID` for NULL `ops`, NULL `ops->name` or a
  duplicate name, and `EAI_ERR_NOMEM` when 8 backends are already registered.
  Function pointers are not validated.
- `eai_accel_find` matches by exact name (NULL returns NULL);
  `eai_accel_find_by_type` returns the first registered backend of that type.
- `eai_accel_list` copies up to `max` pointers into `out` and returns the
  count. `out` is not NULL-checked.
- `eai_accel_reset` forgets all registrations.
- `eai_accel_dispatch` returns `EAI_ERR_INVALID` for a NULL graph, NULL `ops`
  or `op_count <= 0`, and `EAI_ERR_DELEGATE` if no `EAI_BACKEND_CPU` backend is
  registered. Otherwise it calls the CPU backend's `init`, asks each non-CPU
  backend's `can_handle` about each op (the answer is discarded), then runs
  the **entire graph** with the CPU backend's `execute`, calls `shutdown`, and
  returns the `execute` status. Non-CPU backends are never initialized,
  prepared or executed, and `prepare` is never called on any backend.

So selecting a backend is not possible through `eai_accel_dispatch` today. A
caller that wants a specific backend can look it up with `eai_accel_find` and
drive its ops table directly; for the stubs that ends in
`EAI_ERR_NOT_IMPLEMENTED`.

Thread safety: the registry is a static array with no locking. Register
backends from one thread before dispatching; concurrent `register`/`reset`
and `dispatch` are not safe as observed.

## Example

Adapted from `tests/test_accel.c` (`test_cpu_matmul`):

```c
#include "eai/accel.h"

extern const eai_accel_backend_ops_t eai_accel_cpu_ops;

int run_matmul(void)
{
    eai_accel_register(&eai_accel_cpu_ops);   /* EAI_ERR_INVALID if already registered */

    int64_t shape[] = {2, 2};
    eai_tensor_t tensors[3];
    for (int i = 0; i < 3; i++)
        if (eai_tensor_create(&tensors[i], EAI_DTYPE_F32, shape, 2) != EAI_OK) return -1;

    float *a = tensors[0].data, *b = tensors[1].data;
    a[0] = 1; a[1] = 2; a[2] = 3; a[3] = 4;
    b[0] = 5; b[1] = 6; b[2] = 7; b[3] = 8;

    int in_idx[] = {0, 1}, out_idx[] = {2};
    eai_op_t op = { .type = EAI_OP_MATMUL, .input_count = 2, .output_count = 1,
                    .input_indices = in_idx, .output_indices = out_idx };
    eai_compute_graph_t graph = { .ops = &op, .op_count = 1,
                                  .tensors = tensors, .tensor_count = 3 };

    eai_status_t st = eai_accel_dispatch(&graph);   /* c = [19,22;43,50] */

    for (int i = 0; i < 3; i++) eai_tensor_destroy(&tensors[i]);
    return st == EAI_OK ? 0 : -1;
}
```

## Limitations

- Only the CPU backend computes, and only in float32 with contiguous tensors.
- `EAI_ACCEL_VULKAN=ON` does not build with GCC 14+ (missing `<string.h>`).
- The Vulkan, CoreML and QNN backends are stubs; enabling their CMake options
  compiles them but links no vendor SDK and adds no runtime path that uses them.
- `EAI_BACKEND_CUDA` has no implementation.
- No broadcasting, no per-row softmax/layernorm, no op attributes.
- Quantized and packed dtypes can be allocated but not computed on.
- The registry is global and unsynchronized.

## Related documents

- [accelerator-hal-delegate.md](../track1/accelerator-hal-delegate.md) - proposed delegate HAL design
- [accelerator-hal-ternary-tier.md](../track1/accelerator-hal-ternary-tier.md) - proposed ternary tier
- `formats/include/eai/gguf.h` and `formats/include/eai/onnx.h` - loaders that declare functions producing `eai_tensor_t` views and (not yet implemented) `eai_compute_graph_t`
