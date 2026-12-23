# Language bindings (Python and C++)

eAI ships two Python packages under `bindings/python` - `eai` (core platform,
runtime and accelerator queries) and `eai_bci` (the BCI pipeline) - which call
the C API through `ctypes`, and two header-only C++17 wrappers under
`bindings/cpp` (`eai.hpp`, `eai_bci.hpp`). **The Python packages need a shared
library that the CMake build on master does not produce.** `EAI_BUILD_SHARED`
is declared in the top-level `CMakeLists.txt` but nothing reads it, and every
library target (`eai_common`, `eai_platform`, `eai_accel`, `eai_formats`,
`eai_bci`, ...) is `STATIC`. There is no `eai` or `eai_bci_shared` target.
Until such a library is built by other means, constructing any Python object
that loads the library fails with `OSError` from `ctypes.CDLL`. The C++
headers have no such problem: they compile against the C headers and link
against the static libraries like any C caller.

## Source files

- `bindings/python/pyproject.toml` - project `eai` 3.0.1, scikit-build-core backend, `cmake.source-dir = "../.."`, `cmake.args = ["-DEAI_BUILD_SHARED=ON", "-DEAI_BUILD_ACCEL=ON", "-DEAI_BUILD_FORMATS=ON"]`, extras `numpy`, `dev`
- `bindings/python/setup.py` - setuptools project `eai-bci` 0.2.0, `find_packages()`, extras `numpy`, `plot`
- `bindings/python/eai/__init__.py`, `core.py`, `platform.py`, `accel.py`
- `bindings/python/eai_bci/__init__.py`, `core.py`, `pipeline.py`
- `bindings/cpp/eai.hpp`, `bindings/cpp/eai_bci.hpp`
- C APIs wrapped: `common/include/eai/eai_api.h` (implemented in `common/src/eai_api.c` and `platform/src/eai_api_platform.c`), `bci/include/eai_bci/api.h` (implemented in `bci/src/api.c`), `accel/include/eai/accel.h`
- Tests: `tests/unit/test_unit_bci_pipeline.py` exercises `BciPipeline` with a stubbed `eai_bci.core`; no test loads a real shared library.

Version strings disagree: `pyproject.toml` says 3.0.1, both `__init__.py`
files and `setup.py` say 0.2.0, the C project is 0.2.0, and
`eai_bci_version()` returns `"0.2.0-bci"`.

## The shared-library caveat in detail

| Package | File name looked for | Search order (first existing file wins) | Fallback |
|---|---|---|---|
| `eai` | `eai.dll` (Windows), `libeai.dylib` (macOS), `libeai.so` (other) | `<repo>/build/`, `<repo>/build/common/`, `$EAI_LIB_PATH/` | bare name, resolved by the OS loader (`PATH` / `LD_LIBRARY_PATH` / `DYLD_LIBRARY_PATH`) |
| `eai_bci` | `eai_bci_shared.dll`, `libeai_bci_shared.dylib`, `libeai_bci_shared.so` | `<repo>/build/bci/`, `<repo>/build/`, `$EAI_BCI_LIB_PATH/` | bare name |

`<repo>` is computed as four parents above the module file
(`Path(__file__).parent.parent.parent.parent`), which is the repository root
only when running from a source checkout. An unset `EAI_LIB_PATH` /
`EAI_BCI_LIB_PATH` becomes `Path("")`, i.e. the current directory. Every
class also accepts an explicit `lib_path`.

What exists on master:

- `EAI_BUILD_SHARED` (default `OFF`) has no effect; passing `ON`, as
  `pyproject.toml` does, changes nothing.
- The exported-symbol macros exist (`EAI_API` in `eai_api.h`, which uses
  `__declspec(dllexport)` only if `EAI_BUILD_DLL` is defined, which no CMake
  file defines; `EAI_BCI_EXPORT` in `api.h`), but no target is built as
  `SHARED`/`MODULE`.
- Even if a `libeai` were linked from the existing objects, three functions
  the Python `EAIRuntime` calls - `eai_api_runtime_create`,
  `eai_api_runtime_load_model`, `eai_api_runtime_destroy` - are declared in
  `eai_api.h` but **defined nowhere** in the tree (nor is
  `eai_api_runtime_infer`).
- `pip install bindings/python` would run CMake on the repository root with
  the arguments above; it would produce only static libraries. Packaging
  behaviour was not tested for this document.

## Python package `eai`

`from eai import Platform, EAIPlatform, EAIRuntime, Accelerator, eai_version, eai_status_str`
(`__all__`). `__version__ = "0.2.0"`.

### `eai.core`

| Name | Description |
|---|---|
| `EAILib(lib_path=None)` | Loads the library with `ctypes.CDLL(lib_path or _find_library())` and sets `argtypes`/`restype` for `eai_version` (returns `c_char_p`) and `eai_api_status_str(int)` only. Other functions are called with ctypes' default conversions. The loaded `CDLL` is the attribute `_lib`. |
| `eai_version(lib_path=None)` | Loads the library and returns `eai_version()` decoded (the C `EAI_VERSION_STRING`). |
| `eai_status_str(status_code)` | Loads the library (a new `EAILib` per call, default path only) and returns `eai_api_status_str(status_code)` decoded. |
| `EAIPlatform(lib=None)` | Holds a 256-byte `ctypes` buffer standing in for `eai_platform_t` (the real struct is four fields: `ops`, `hal`, `ctx`, `initialized`). |
| `EAIPlatform.detect()` | `eai_api_platform_detect(buf)`; raises `RuntimeError` on non-zero status; returns `self`. |
| `EAIPlatform.get_info()` | `eai_api_platform_get_info(buf, out, 256)`; returns the decoded string. The status is ignored, so an unsupported platform yields `""`. |
| `EAIPlatform.get_memory()` | `eai_api_platform_get_memory`; returns `(total_bytes, available_bytes)`; status ignored (zeros on failure). |
| `EAIPlatform.shutdown()` | `eai_api_platform_shutdown(buf)`; also called from `__del__` (errors swallowed). Calling it twice is harmless: the C function returns early once `initialized` is false. |
| `EAIRuntime(lib=None)` | Holds a `c_void_p`. `create()`, `load_model(path)` and `destroy()` call `eai_api_runtime_create`, `eai_api_runtime_load_model` and `eai_api_runtime_destroy`. Because those symbols do not exist, accessing them raises `AttributeError` from ctypes. `__del__` swallows the error. |

### `eai.platform.Platform`

| Member | Description |
|---|---|
| `Platform(lib_path=None)` | Creates an `EAILib` and an `EAIPlatform` and calls `detect()` (raises `RuntimeError` on failure). |
| `Platform.detect(lib_path=None)` | Static; same as the constructor. |
| `info` | Property; `EAIPlatform.get_info()`. |
| `memory` | Property; `(total, available)` in bytes. |
| `total_memory_mb` | Property; `total // (1024*1024)`. |
| `__repr__` | `Platform(<info>)`. `__del__` calls `shutdown()`. |

### `eai.accel.Accelerator`

| Member | Description |
|---|---|
| `Accelerator(lib_path=None)` | Creates an `EAILib`. |
| `count` | Property; `eai_api_accel_count()`. The C implementation (`platform/src/eai_api_platform.c`) **always returns 0**; it does not consult the `eai_accel` registry. |
| `list_backends()` | Calls `eai_api_accel_get_name(i, buf, 64)` for `i < count`; since `count` is 0 it returns `[]`. (The C function is itself a stub returning `EAI_ERR_NOT_IMPLEMENTED` with an empty name.) |
| `__repr__` | `Accelerator(backends=[...])`. |

## Python package `eai_bci`

`from eai_bci import BciLib, BciHandle, BciPipeline`. `__version__ = "0.2.0"`.

### `eai_bci.core.BciLib(lib_path=None)`

Loads the library and declares signatures for every function in
`eai_bci/api.h`: `eai_bci_create`, `eai_bci_start`, `eai_bci_stop`,
`eai_bci_poll`, `eai_bci_get_intent`, `eai_bci_get_signal`,
`eai_bci_get_channel_count`, `eai_bci_get_sample_rate`,
`eai_bci_get_samples_processed`, `eai_bci_destroy`, `eai_bci_version`.
`version()` returns `eai_bci_version()` decoded (`"0.2.0-bci"`).

### `eai_bci.core.BciHandle(lib, device="simulator", decoder="threshold", output="log")`

| Member | C call and behaviour |
|---|---|
| constructor | `eai_bci_create(device, decoder, output)`; `RuntimeError("Failed to create BCI handle")` on NULL. Python always passes a string, so the "no output" mode (`output_name == NULL` in C) is not reachable from Python. |
| `start()` | `eai_bci_start`; `RuntimeError` on non-zero. |
| `stop()` | `eai_bci_stop`; result ignored. |
| `poll()` | `eai_bci_poll` (one pipeline step); returns `True` on 0. |
| `get_intent()` | `eai_bci_get_intent` into a 64-byte buffer; returns `{"label", "confidence", "class_id"}` or `None` on failure. Before the first successful `poll()` the C side returns the zeroed last intent, so this returns `{"label": "", "confidence": 0.0, "class_id": 0}`, not `None`. |
| `get_signal(max_samples=256)` | Allocates `max_samples * channel_count` floats, calls `eai_bci_get_signal(..., max_samples, channels, &got)`, returns `(flat_list, samples, channels)` with samples interleaved per channel (`buf[s*channels + c]`). The C return code is ignored. |
| `channel_count`, `sample_rate`, `samples_processed` | Properties over the corresponding getters. |
| `destroy()` | `eai_bci_destroy` once; also called by `__del__`. |

### `eai_bci.pipeline.BciPipeline(device="simulator", decoder="threshold", output="log", lib_path=None, simulator=False)`

Context manager: `simulator=True` forces `device="simulator"`. Creates a
`BciLib` and `BciHandle`; `__enter__` calls `start()`, `__exit__` calls
`stop()` then `destroy()`. Forwards `poll()`, `get_intent()`,
`get_signal(max_samples=256)`, and the properties `channel_count`,
`sample_rate`, `samples_processed`.

Accepted names are those resolved by `bci/src/api.c`: devices `simulator`
(and `openbci` only when built with `EAI_BCI_OPENBCI`; `emotiv` and `muse` are
deliberately not selectable), decoders `threshold` and `snn`, outputs `log` and
`gpio`. An empty string selects the default (simulator / threshold / log). Any
other name makes creation fail. The C facade is declared in
`bci/include/eai_bci/api.h`; the pipeline design is described in
[bci/architecture.md](bci/architecture.md).

```python
from eai_bci import BciPipeline

# Requires a libeai_bci_shared library built outside the current CMake files.
with BciPipeline(simulator=True, lib_path="/path/to/libeai_bci_shared.so") as bci:
    for _ in range(100):
        if bci.poll():
            print(bci.get_intent())
```

## C++ wrappers

Both headers are header-only, need C++17 (`std::optional`, nested namespace
`eai::bci`), and are not installed or wrapped in a CMake target. Add the C
include directories yourself (`common/include`, `platform/include`,
`accel/include` for `eai.hpp`; `bci/include` and `common/include` for
`eai_bci.hpp`) and link the static libraries (`eai_common`, `eai_platform`,
`eai_accel`; or `eai_bci`, which pulls in `eai_common` and `eai_platform`).
The headers these wrappers include (`eai_api.h`, `platform.h`, `accel.h`,
`types.h`, `eai_bci/api.h`) have `extern "C"` guards. The other
`bci/include/eai_bci/*.h` headers do not, so C++ code that includes them
directly must wrap them in `extern "C" { }` itself.

### `bindings/cpp/eai.hpp` (namespace `eai`)

| Member | Description |
|---|---|
| `class Error : std::runtime_error` | `Error(eai_status_t status, const char *context = "")`; message is `"<context>: <eai_status_str(status)>"`; `status()` returns the code. |
| `void check(eai_status_t st, const char *context = "eAI")` | Throws `Error` when `st != EAI_OK`. |
| `class Platform` | Constructor calls `eai_api_platform_detect` and throws on failure; destructor calls `eai_api_platform_shutdown`. Non-copyable; move-constructible (no move assignment). `static Platform detect()`, `std::string info() const` (256-byte buffer, status ignored), `std::pair<uint64_t, uint64_t> memory() const` (status ignored), `const eai_platform_t& native() const`. |
| `std::string version()` | `eai_version()`. |
| `class Tensor` | Wraps `eai_tensor_t`. `Tensor(eai_dtype_t dtype, std::initializer_list<int64_t> shape)` calls `eai_tensor_create` and throws `Error` on failure; destructor calls `eai_tensor_destroy`. Non-copyable; move-constructible. `float* data_f32()`, `void* data()`, `int ndim() const`, `int64_t shape(int dim) const` (no bounds check), `int64_t numel() const`, `native()`. |

`eai.hpp` does not wrap the backend registry or `eai_accel_dispatch`; use
`native()` with the C API in `accel/include/eai/accel.h`.

### `bindings/cpp/eai_bci.hpp` (namespace `eai::bci`)

| Member | Description |
|---|---|
| `struct Intent { std::string label; float confidence; uint32_t class_id; }` | |
| `class Pipeline` | `Pipeline(const std::string& device = "simulator", const std::string& decoder = "threshold", const std::string& output = "log")` calls `eai_bci_create` and throws `std::runtime_error` on NULL. Destructor calls `eai_bci_destroy`. Non-copyable, move-constructible. |
| `start()` / `stop()` / `poll()` | `start` throws on failure; `stop` ignores the result; `poll` returns `true` on success. |
| `std::optional<Intent> get_intent() const` | `std::nullopt` on failure. |
| `int channel_count() const`, `int sample_rate() const`, `uint64_t samples_processed() const` | Getters. |
| `std::vector<float> get_signal(int max_samples = 256) const` | Interleaved samples, resized to `samples_out * channels`; empty on error. Uses 1 channel if the count is not positive. |
| `static std::string version()` | `eai_bci_version()`. |

```cpp
#include "eai_bci.hpp"
#include <iostream>

int main() {
    eai::bci::Pipeline p;            // simulator / threshold / log
    p.start();
    for (int i = 0; i < 10; i++)
        if (p.poll())
            if (auto in = p.get_intent())
                std::cout << in->label << " " << in->confidence << "\n";
    p.stop();
}
```

## Limitations

- No shared library target exists, so neither Python package can load its
  library from a build of this repository; `EAI_BUILD_SHARED` is a no-op.
- `EAIRuntime` calls functions that are not implemented; `Accelerator`
  always reports zero backends.
- `EAIPlatform` passes a fixed 256-byte buffer as `eai_platform_t`; this is
  larger than the struct, so it is safe, but nothing checks it.
- Neither binding layer adds locking; calls on one handle from several threads
  are not safe as observed.
- With `EAI_BCI_RING_SIZE` overridden above 256, `eai_bci_get_signal` copies
  into a fixed 256-sample stack array in `bci/src/api.c`; keep `max_samples`
  at or below 256.
