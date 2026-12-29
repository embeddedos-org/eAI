# common: core types, status codes and the public API facade

The `common/` library (`eai_common`, a static library) is the base every other
eAI module links against. This page covers its three foundation headers:
`types.h` (the `eai_status_t` status codes and a few shared value types),
`common.h` (the umbrella header and the version macros) and `eai_api.h` (the
flat "stable C API" facade with DLL export macros). `eai_api.c` implements only
the version functions and `eai_api_status_str()`. The platform and accelerator
facade functions are implemented in `platform/src/eai_api_platform.c`. The
four runtime facade functions are declared but **not implemented anywhere in
the repository**; see [Facade status](#facade-status).

## Source files

- `common/include/eai/types.h`: `eai_status_t`, `eai_variant_t`, `eai_mode_t`,
  `eai_log_level_t`, `eai_kv_t`, `eai_buffer_t`, and the `eai_status_str()`
  prototype
- `common/include/eai/common.h`: umbrella include and `EAI_VERSION_*` macros
- `common/include/eai/eai_api.h`: the `EAI_API` export macro and the facade
  prototypes
- `common/src/eai_api.c`: version functions and `eai_api_status_str()`
- `common/src/runtime_contract.c`: holds the `eai_status_str()` implementation
  (it is not in `eai_api.c`)
- `platform/src/eai_api_platform.c`: `eai_api_platform_*` and `eai_api_accel_*`
  (part of `eai_platform`, not `eai_common`)
- Tests: `tests/test_eai_api.c`, `tests/test_api_extended.c`,
  `tests/test_status.c`, `tests/test_common.c`

## Including the headers

`eai/common.h` pulls in, in this order: `types.h`, `config.h`, `log.h`,
`manifest.h`, `tool.h`, `security.h`, `runtime_contract.h` and `eai_api.h`. It
does **not** include `adaptive.h`, `tools_builtin.h` or `eipc_listener.h`;
include those yourself when you need them.

Only `types.h`, `eai_api.h` and `manifest.h` wrap their declarations in
`extern "C"`. The other `common/include/eai/` headers (`config.h`, `tool.h`,
`tools_builtin.h`, `security.h`, `log.h`, `runtime_contract.h`, `adaptive.h`,
`eipc_listener.h`) do not, so C++ callers have to wrap the `#include` in
`extern "C" { ... }` themselves.

## Version

`common.h` defines the version as macros:

| Macro | Value |
|---|---|
| `EAI_VERSION_MAJOR` | `0` |
| `EAI_VERSION_MINOR` | `2` |
| `EAI_VERSION_PATCH` | `0` |
| `EAI_VERSION_STRING` | `"0.2.0"` |

The top-level `CMakeLists.txt` declares `project(EAI VERSION 0.2.0)` too. The
two are kept in step by hand; nothing generates one from the other.

The facade exposes the same values at run time:

```c
EAI_API const char *eai_version(void);
EAI_API int         eai_version_major(void);
EAI_API int         eai_version_minor(void);
EAI_API int         eai_version_patch(void);
```

`eai_version()` returns the static string `EAI_VERSION_STRING`. Do not free
it. `tests/test_eai_api.c` checks that it equals `"0.2.0"` and that the
components are 0, 2 and 0.

## Status codes: `eai_status_t`

Almost every eAI function returns `eai_status_t`. `EAI_OK` is zero and every
error is non-zero, so `if (s != EAI_OK)` is the usual check. The values come
from enum order and are not given explicit numbers in the header. The numbers
below follow from that order. Bindings that hard-code the numbers depend on
the order staying the same.

| Value | Enumerator | `eai_status_str()` |
|---:|---|---|
| 0 | `EAI_OK` | `"OK"` |
| 1 | `EAI_ERR_NOMEM` | `"ERR_NOMEM"` |
| 2 | `EAI_ERR_INVALID` | `"ERR_INVALID"` |
| 3 | `EAI_ERR_NOT_FOUND` | `"ERR_NOT_FOUND"` |
| 4 | `EAI_ERR_IO` | `"ERR_IO"` |
| 5 | `EAI_ERR_TIMEOUT` | `"ERR_TIMEOUT"` |
| 6 | `EAI_ERR_PERMISSION` | `"ERR_PERMISSION"` |
| 7 | `EAI_ERR_RUNTIME` | `"ERR_RUNTIME"` |
| 8 | `EAI_ERR_CONNECT` | `"ERR_CONNECT"` |
| 9 | `EAI_ERR_PROTOCOL` | `"ERR_PROTOCOL"` |
| 10 | `EAI_ERR_CONFIG` | `"ERR_CONFIG"` |
| 11 | `EAI_ERR_UNSUPPORTED` | `"ERR_UNSUPPORTED"` |
| 12 | `EAI_ERR_LEARNING` | `"ERR_LEARNING"` |
| 13 | `EAI_ERR_ADAPTER` | `"ERR_ADAPTER"` |
| 14 | `EAI_ERR_STALE_MODEL` | `"ERR_STALE_MODEL"` |
| 15 | `EAI_ERR_RESOURCE_BUDGET` | `"ERR_RESOURCE_BUDGET"` |
| 16 | `EAI_ERR_BCI_SIGNAL` | `"ERR_BCI_SIGNAL"` |
| 17 | `EAI_ERR_BCI_CALIBRATION` | `"ERR_BCI_CALIBRATION"` |
| 18 | `EAI_ERR_BCI_DECODE` | `"ERR_BCI_DECODE"` |
| 19 | `EAI_ERR_PLATFORM` | `"ERR_PLATFORM"` |
| 20 | `EAI_ERR_ACCEL` | `"ERR_ACCEL"` |
| 21 | `EAI_ERR_FORMAT` | `"ERR_FORMAT"` |
| 22 | `EAI_ERR_DELEGATE` | `"ERR_DELEGATE"` |
| 23 | `EAI_ERR_NOT_IMPLEMENTED` | `"ERR_NOT_IMPLEMENTED"` |
| 24 | `EAI_ERR_HW_UNAVAILABLE` | `"ERR_HW_UNAVAILABLE"` |
| 25 | `EAI_ERR_SIGNATURE` | `"ERR_SIGNATURE"` |

The header gives no description for each code. The table above is the whole
contract: what a code means comes from the function that returns it, so check
that function's documentation. In `common/`, the codes you will meet most are
`EAI_ERR_INVALID` (NULL or out-of-range argument), `EAI_ERR_NOMEM` (a
fixed-size table is full; most of `common/` does not allocate memory),
`EAI_ERR_IO` (file open/read/write failure), `EAI_ERR_UNSUPPORTED` (an optional
backend operation is missing) and `EAI_ERR_RUNTIME` (wrong state, for example
inference before a model is loaded).

### Converting to text

```c
const char *eai_status_str(eai_status_t status);          /* types.h   */
EAI_API const char  *eai_api_status_str(eai_status_t status); /* eai_api.h */
```

Both return a pointer to a static string literal. Do not free or modify it.
Any value outside the enum returns `"UNKNOWN"` and never NULL.
`eai_api_status_str()` just calls `eai_status_str()`. It exists so the name is
exported through `EAI_API` for FFI users such as `bindings/python/eai/core.py`.
Both functions keep no state.

## Other shared types (`types.h`)

| Type | Values / fields | Used by |
|---|---|---|
| `eai_variant_t` | `EAI_VARIANT_MIN`, `EAI_VARIANT_FRAMEWORK` | `eai_config_t.variant` (`config.h`) |
| `eai_mode_t` | `EAI_MODE_LOCAL`, `EAI_MODE_CLOUD`, `EAI_MODE_HYBRID` | `eai_config_t.mode` |
| `eai_log_level_t` | `EAI_LVL_TRACE`, `EAI_LVL_DEBUG`, `EAI_LVL_INFO`, `EAI_LVL_WARN`, `EAI_LVL_ERROR`, `EAI_LVL_FATAL` (ascending severity) | `log.h` |
| `eai_kv_t` | `const char *key; const char *value;` | tool arguments (`tool.h`), orchestrator step parameters |
| `eai_buffer_t` | `uint8_t *data; size_t len; size_t cap;` | declared only. Nothing in the repository uses it, and no helper functions exist for it |

`eai_kv_t` holds borrowed pointers. The struct owns neither string, and
whoever builds the array has to keep both alive for as long as the callee
uses them.

## The facade: `eai_api.h`

`eai_api.h` describes itself as a "flat API with opaque handles", meant for
shared-library and FFI use. Every function is marked `EAI_API`.

### `EAI_API` export macro

| Platform | Condition | `EAI_API` expands to |
|---|---|---|
| `_WIN32` | `EAI_BUILD_DLL` defined | `__declspec(dllexport)` |
| `_WIN32` | `EAI_USE_DLL` defined | `__declspec(dllimport)` |
| `_WIN32` | neither | nothing |
| other | always | `__attribute__((visibility("default")))` |

No CMake file in the repository defines `EAI_BUILD_DLL` or `EAI_USE_DLL`. The
top-level option `EAI_BUILD_SHARED` ("Build shared library (libeai.so/dll)",
default `OFF`) is declared in `CMakeLists.txt`, but no target reads it, and
`eai_common` is always built as `STATIC`. As observed, a default build gives
static libraries with no export decoration on Windows.

### Facade functions

```c
/* Platform: implemented in platform/src/eai_api_platform.c */
EAI_API eai_status_t eai_api_platform_detect(struct eai_platform_s *plat);
EAI_API eai_status_t eai_api_platform_get_info(struct eai_platform_s *plat, char *buf, size_t buf_size);
EAI_API eai_status_t eai_api_platform_get_memory(struct eai_platform_s *plat,
                                                   uint64_t *total, uint64_t *available);
EAI_API void         eai_api_platform_shutdown(struct eai_platform_s *plat);

/* Runtime: declared only, no definition exists */
EAI_API eai_status_t eai_api_runtime_create(struct eai_runtime_s **rt);
EAI_API eai_status_t eai_api_runtime_load_model(struct eai_runtime_s *rt, const char *path);
EAI_API eai_status_t eai_api_runtime_infer(struct eai_runtime_s *rt,
                                            const void *input, size_t input_size,
                                            void *output, size_t output_size);
EAI_API void         eai_api_runtime_destroy(struct eai_runtime_s *rt);

/* Accelerator: implemented in platform/src/eai_api_platform.c */
EAI_API int          eai_api_accel_count(void);
EAI_API eai_status_t eai_api_accel_get_name(int index, char *buf, size_t buf_size);
```

`struct eai_platform_s` is `eai_platform_t` from `platform/include/eai/platform.h`.
`struct eai_runtime_s` is `eai_runtime_t` from `eai/runtime_contract.h`. The
facade only forward-declares them. Despite the "opaque handles" wording,
callers allocate `eai_platform_t` themselves (see the example below), so its
layout is part of the ABI.

### Facade status

| Function | Behaviour as implemented |
|---|---|
| `eai_api_platform_detect` | Calls `eai_platform_detect(plat)` and returns its status. |
| `eai_api_platform_get_info` | `EAI_ERR_INVALID` if `plat`/`buf` is NULL or `buf_size == 0`; `EAI_ERR_RUNTIME` if `plat->initialized` is false; otherwise calls `plat->ops->get_device_info`, or else `plat->hal->core->get_device_info`; `EAI_ERR_UNSUPPORTED` if neither exists. |
| `eai_api_platform_get_memory` | `EAI_ERR_INVALID` if `plat` is NULL; `EAI_ERR_RUNTIME` if not initialised; dispatches to `ops->get_memory_info` or `hal->memory->get_memory_info`; `EAI_ERR_UNSUPPORTED` otherwise. It does not check `total`/`available` for NULL itself. |
| `eai_api_platform_shutdown` | Calls `eai_platform_shutdown(plat)`. |
| `eai_api_accel_count` | Always returns `0`. The source comment says "Extended when accel module is linked", but nothing overrides it. |
| `eai_api_accel_get_name` | `EAI_ERR_INVALID` if `buf` is NULL or `buf_size == 0`; otherwise writes `""` to `buf` and returns `EAI_ERR_NOT_IMPLEMENTED` for any `index`. |
| `eai_api_runtime_create`, `_load_model`, `_infer`, `_destroy` | **No definition.** A program that calls them fails to link with "undefined reference". The Python binding (`bindings/python/eai/core.py`) looks them up through ctypes, so that path fails at run time too. To run inference from C, use the runtime contract (`eai_runtime_*` in `runtime_contract.h`) or `eai_min_runtime_*` (`min/include/eai_min/runtime.h`). |

## Thread safety

The version and status-string functions keep no state and return static data,
so they can be called from any thread. The rest of the facade forwards to the
platform layer, which documents its own rules; this page adds nothing to them.

## Example

Taken from `tests/test_eai_api.c`. It links `eai_common` and `eai_platform`:

```c
#include <stdio.h>
#include "eai/common.h"
#include "eai/platform.h"

int main(void)
{
    printf("eAI %s (%d.%d.%d)\n", eai_version(),
           eai_version_major(), eai_version_minor(), eai_version_patch());

    eai_platform_t plat;
    eai_status_t st = eai_api_platform_detect(&plat);
    if (st != EAI_OK) {
        fprintf(stderr, "detect: %s\n", eai_api_status_str(st));
        return 1;
    }

    char info[256] = {0};
    st = eai_api_platform_get_info(&plat, info, sizeof(info));
    printf("info: %s (%s)\n", st == EAI_OK ? info : "-", eai_status_str(st));

    eai_api_platform_shutdown(&plat);
    return 0;
}
```

## Limitations

- The runtime half of the facade is declared but not implemented (see above).
- `eai_api_accel_*` are placeholders: the count is always 0 and the name lookup
  always returns `EAI_ERR_NOT_IMPLEMENTED`.
- `EAI_BUILD_SHARED` has no effect, and the `EAI_BUILD_DLL`/`EAI_USE_DLL`
  macros are never set by the build.
- Status values depend on enum order. Inserting a new code in the middle
  renumbers every code after it.
