# eAI Porting Guide

> How to add a new platform adapter to the eAI platform layer (`eai_platform`), using either the composed HAL sub-vtables or the legacy flat vtable.

---

## Overview

The platform layer (`platform/`, built as the static library `eai_platform`) offers two ways to describe a platform. Both are declared in `platform/include/eai/platform.h` and stored in the same `eai_platform_t` instance:

1. **Composed HAL** (`eai_platform_hal_t`): a struct of pointers to per-domain sub-vtables (core, memory, GPIO, threads, filesystem, network, timer, accelerator). `core` and `memory` are required; the rest may be `NULL`. You initialise it with `eai_platform_init_hal()`.
2. **Legacy flat vtable** (`eai_platform_ops_t`): one struct with `init`, `get_device_info`, `read_gpio`, `write_gpio`, `get_memory_info`, `get_cpu_temp` and `shutdown`. You initialise it with `eai_platform_init()`. `eai_platform_detect()` only ever selects a legacy adapter (see [Platform detection](#platform-detection)).

Important current limits (read these before porting):

- The repository ships HAL sub-vtable **instances** (for example `eai_hal_linux_core_ops`), but **no `eai_platform_hal_t` instance** and no header that declares the HAL instances. Callers declare them `extern` themselves, as `tests/test_hal_core.c` does, and build their own `eai_platform_hal_t`.
- `platform/CMakeLists.txt` compiles HAL sources only for two host families: `WIN32` (the `hal/windows/` files) and `UNIX` (the `hal/linux/` core, memory and GPIO files plus the `hal/posix/` files). The `hal/macos/`, `hal/android/`, `hal/ios/`, `hal/zephyr/`, `hal/freertos/`, `hal/baremetal/` and `hal/container/` sources exist in the tree but are **not added to any CMake target**.
- Of the `EAI_PLATFORM_*` CMake options, only `EAI_PLATFORM_EOS` changes what `eai_platform` builds. The others are set or auto-detected in the root `CMakeLists.txt` and printed in the configure summary, but nothing in `platform/CMakeLists.txt` reads them, and they are not passed to the compiler as definitions (see [CMake options](#cmake-options)).

## Source files

- `platform/include/eai/platform.h` — `eai_platform_t`, `eai_platform_ops_t`, `eai_platform_hal_t`, core API, `eai_hal_has_*()` macros, legacy ops externs.
- `platform/include/eai/hal_core.h`, `hal_memory.h`, `hal_gpio.h`, `hal_thread.h`, `hal_fs.h`, `hal_net.h`, `hal_timer.h`, `hal_accel.h` — the sub-vtable types.
- `platform/src/platform.c` — `eai_platform_init()`, `eai_platform_init_hal()`, `eai_platform_detect()`, `eai_platform_shutdown()`.
- `platform/src/platform_linux.c`, `platform_windows.c`, `platform_container.c`, `platform_eos.c` — legacy flat adapters.
- `platform/src/eai_api_platform.c` — `eai_api_platform_*()` wrappers that route to the legacy ops first, then to the HAL.
- `platform/src/hal/<os>/*.c` — HAL sub-vtable implementations.
- `platform/CMakeLists.txt` — which of the above are compiled.

## HAL Sub-Vtables

| Sub-vtable | Header | Required by `eai_platform_init_hal()`? | Members |
|---|---|---|---|
| `eai_hal_core_ops_t` | `hal_core.h` | **Yes** | `init`, `shutdown`, `get_device_info`, `get_os_name`, `get_cpu_temp`, `get_cpu_count` |
| `eai_hal_memory_ops_t` | `hal_memory.h` | **Yes** | `get_memory_info`, `alloc_aligned`, `free_aligned`, `get_heap_stats` |
| `eai_hal_gpio_ops_t` | `hal_gpio.h` | No | `configure`, `read`, `write`, `set_interrupt`, `get_capabilities` |
| `eai_hal_thread_ops_t` | `hal_thread.h` | No | `thread_create`, `thread_join`, `mutex_create/lock/unlock/destroy`, `semaphore_create/wait/post/destroy` |
| `eai_hal_fs_ops_t` | `hal_fs.h` | No | `file_open`, `file_read`, `file_write`, `file_close`, `file_size`, `file_exists`, `dir_create` |
| `eai_hal_net_ops_t` | `hal_net.h` | No | `socket_create`, `connect`, `send`, `recv`, `close`, `dns_resolve` |
| `eai_hal_timer_ops_t` | `hal_timer.h` | No | `get_time_ms`, `get_time_us`, `sleep_ms`, `sleep_us` |
| `eai_hal_accel_ops_t` | `hal_accel.h` | No | `enumerate_devices`, `get_capabilities`, `get_info` |

`eai_platform_init_hal()` returns `EAI_ERR_INVALID` if `plat` or `hal` is `NULL`, or if `hal->core` or `hal->memory` is `NULL`. It does **not** check individual function pointers, except that `core->init` is called only when non-`NULL`. If `core->init` fails its status is returned and `plat->initialized` stays `false`.

Exact signatures of the two required sub-vtables (from `hal_core.h` and `hal_memory.h`):

```c
typedef struct {
    eai_status_t (*init)(struct eai_platform_s *plat);
    void         (*shutdown)(struct eai_platform_s *plat);
    eai_status_t (*get_device_info)(struct eai_platform_s *plat, char *buf, size_t buf_size);
    eai_status_t (*get_os_name)(struct eai_platform_s *plat, char *buf, size_t buf_size);
    eai_status_t (*get_cpu_temp)(struct eai_platform_s *plat, float *temp_c);
    int          (*get_cpu_count)(struct eai_platform_s *plat);
} eai_hal_core_ops_t;

typedef struct {
    eai_status_t (*get_memory_info)(struct eai_platform_s *plat, uint64_t *total, uint64_t *available);
    void        *(*alloc_aligned)(size_t size, size_t alignment);
    void         (*free_aligned)(void *ptr);
    eai_status_t (*get_heap_stats)(struct eai_platform_s *plat, eai_heap_stats_t *stats);
} eai_hal_memory_ops_t;
```

Use `EAI_ERR_NOT_IMPLEMENTED` or `EAI_ERR_UNSUPPORTED` (both in `common/include/eai/types.h`) for operations the platform cannot provide; the existing adapters use both (for example Linux `get_heap_stats` and GPIO `set_interrupt` return `EAI_ERR_NOT_IMPLEMENTED`, the container core's `get_cpu_temp` returns `EAI_ERR_UNSUPPORTED`).

## Step-by-Step: Adding a New HAL Platform

### 1. Create the source directory

```
platform/src/hal/myplatform/
├── core_myplatform.c
├── memory_myplatform.c
└── (other sub-modules as needed)
```

### 2. Implement the core ops (required)

```c
// platform/src/hal/myplatform/core_myplatform.c
#include "eai/platform.h"
#include "eai/log.h"
#include <stdio.h>

#if defined(EAI_PLATFORM_MYPLATFORM)

static eai_status_t myplat_init(eai_platform_t *plat) {
    (void)plat;
    return EAI_OK;
}

static void myplat_shutdown(eai_platform_t *plat) {
    (void)plat;
}

static eai_status_t myplat_get_device_info(eai_platform_t *plat, char *buf, size_t buf_size) {
    (void)plat;
    snprintf(buf, buf_size, "MyPlatform v1.0");
    return EAI_OK;
}

static eai_status_t myplat_get_os_name(eai_platform_t *plat, char *buf, size_t buf_size) {
    (void)plat;
    snprintf(buf, buf_size, "MyPlatform");
    return EAI_OK;
}

static eai_status_t myplat_get_cpu_temp(eai_platform_t *plat, float *temp_c) {
    (void)plat; (void)temp_c;
    return EAI_ERR_NOT_IMPLEMENTED;
}

static int myplat_get_cpu_count(eai_platform_t *plat) {
    (void)plat;
    return 1;
}

const eai_hal_core_ops_t eai_hal_myplatform_core_ops = {
    .init            = myplat_init,
    .shutdown        = myplat_shutdown,
    .get_device_info = myplat_get_device_info,
    .get_os_name     = myplat_get_os_name,
    .get_cpu_temp    = myplat_get_cpu_temp,
    .get_cpu_count   = myplat_get_cpu_count,
};

#endif
```

This mirrors `platform/src/hal/baremetal/core_baremetal.c` and `platform/src/hal/zephyr/core_zephyr.c`. Note the `#if defined(EAI_PLATFORM_MYPLATFORM)` guard only takes effect if your CMake code defines that macro (step 6); the CMake option of the same name does not define it by itself.

### 3. Implement memory ops (required)

`eai_platform_init_hal()` only requires the `memory` pointer to be non-`NULL`, but fill every member: `eai_api_platform_get_memory()` calls `get_memory_info`, and callers of `alloc_aligned` expect a matching `free_aligned`. See `platform/src/hal/linux/memory_linux.c` (`posix_memalign` / `free`; `get_heap_stats` zeroes the struct and returns `EAI_ERR_NOT_IMPLEMENTED`) or `platform/src/hal/windows/memory_windows.c`.

### 4. Implement optional sub-modules

Only implement what your platform supports, and leave the rest `NULL` in the `eai_platform_hal_t`. Callers are expected to test with the `eai_hal_has_gpio()`, `eai_hal_has_thread()`, `eai_hal_has_fs()`, `eai_hal_has_net()`, `eai_hal_has_timer()` and `eai_hal_has_accel()` macros from `platform.h` before using a sub-vtable. Typical choices:

- **MCUs**: `core` + `memory` + `gpio` + `timer`
- **Desktop/Server**: `core` + `memory` + `thread` + `fs` + `net` + `timer`
- **Mobile**: `core` + `memory` + `thread` + `fs` + `timer`

No in-tree platform implements `eai_hal_accel_ops_t`; accelerator support currently lives in the separate `accel/` module.

### 5. Compose the HAL and initialise it

There is no registry: you build an `eai_platform_hal_t` and pass it to `eai_platform_init_hal()`. The HAL instances are not declared in any public header, so declare the ones you use `extern`:

```c
#include "eai/platform.h"

extern const eai_hal_core_ops_t   eai_hal_myplatform_core_ops;
extern const eai_hal_memory_ops_t eai_hal_myplatform_memory_ops;
extern const eai_hal_gpio_ops_t   eai_hal_myplatform_gpio_ops;
extern const eai_hal_timer_ops_t  eai_hal_myplatform_timer_ops;

static const eai_platform_hal_t myplatform_hal = {
    .name   = "myplatform",
    .core   = &eai_hal_myplatform_core_ops,
    .memory = &eai_hal_myplatform_memory_ops,
    .gpio   = &eai_hal_myplatform_gpio_ops,  /* or NULL */
    .thread = NULL,                          /* not supported */
    .fs     = NULL,
    .net    = NULL,
    .timer  = &eai_hal_myplatform_timer_ops,
    .accel  = NULL,
};

eai_platform_t plat;
eai_status_t st = eai_platform_init_hal(&plat, &myplatform_hal);
/* ... */
eai_platform_shutdown(&plat);   /* calls core->shutdown when non-NULL */
```

`eai_platform_init_hal()` zeroes `plat`, sets `plat->hal`, leaves `plat->ops` `NULL` and `plat->ctx` `NULL`. The `eai_platform_hal_t` must outlive `plat` because only the pointer is stored. A working example is `test_hal_platform_init_hal()` in `tests/test_hal_core.c`.

`eai_platform_shutdown()` does nothing unless `plat->initialized` is true. It calls `ops->shutdown` if a legacy vtable is set, otherwise `hal->core->shutdown`, and then clears `initialized`.

### 6. Update CMakeLists.txt

Add an option and your sources to `platform/CMakeLists.txt`, and define the macro your sources test. The existing `EAI_PLATFORM_EOS` block is the pattern to copy:

```cmake
if(EAI_PLATFORM_EOS)
    target_sources(eai_platform PRIVATE src/platform_eos.c)
    target_compile_definitions(eai_platform PUBLIC EAI_PLATFORM_EOS_ENABLED)
endif()
```

For a new HAL platform:

```cmake
if(EAI_PLATFORM_MYPLATFORM)
    target_sources(eai_platform PRIVATE
        src/hal/myplatform/core_myplatform.c
        src/hal/myplatform/memory_myplatform.c
    )
    target_compile_definitions(eai_platform PUBLIC EAI_PLATFORM_MYPLATFORM)
endif()
```

Declare `option(EAI_PLATFORM_MYPLATFORM ...)` next to the other `EAI_PLATFORM_*` options in the root `CMakeLists.txt`. Be aware that `platform/CMakeLists.txt` also unconditionally adds the Windows HAL files under `if(WIN32)` and the Linux/POSIX HAL files under `elseif(UNIX)`; on a cross target where `UNIX` is true those files are compiled too, so guard your sources so that duplicate symbols cannot occur.

### 7. Add platform detection (optional)

`eai_platform_detect()` in `platform/src/platform.c` selects a **legacy** `eai_platform_ops_t` and calls `eai_platform_init()`; it never builds a HAL platform. If your port provides a legacy adapter too, add a branch there. See [Platform detection](#platform-detection) for the current order.

### 8. Add tests

Add `tests/test_myplatform.c` and register it in `tests/CMakeLists.txt` (link `eai_common` and `eai_platform`, as `eai_test_hal_core` does). Gate platform-specific code with `#ifdef`, as `tests/test_hal_core.c` and `tests/test_hal_subsystems.c` do.

## Adding a Legacy Flat Adapter

The legacy path is still used by `eai_platform_detect()`, the CLI and `eai_api_platform_*()`. To add one:

1. Create `platform/src/platform_myos.c` implementing every member of `eai_platform_ops_t`:

   ```c
   typedef struct {
       const char *name;
       eai_status_t (*init)(eai_platform_t *plat);
       eai_status_t (*get_device_info)(eai_platform_t *plat, char *buf, size_t buf_size);
       eai_status_t (*read_gpio)(eai_platform_t *plat, int pin, int *value);
       eai_status_t (*write_gpio)(eai_platform_t *plat, int pin, int value);
       eai_status_t (*get_memory_info)(eai_platform_t *plat, uint64_t *total, uint64_t *available);
       eai_status_t (*get_cpu_temp)(eai_platform_t *plat, float *temp_c);
       void         (*shutdown)(eai_platform_t *plat);
   } eai_platform_ops_t;
   ```

   `init` must be non-`NULL`: `eai_platform_init()` calls `ops->init(plat)` without a `NULL` check (it only checks `plat` and `ops`).
2. Export `const eai_platform_ops_t eai_platform_myos_ops` and add an `extern` for it in `platform.h` next to `eai_platform_linux_ops`, `eai_platform_windows_ops`, `eai_platform_container_ops` and `eai_platform_eos_ops`.
3. Add the source to `platform/CMakeLists.txt` (step 6 above).

## Platform detection

`eai_platform_detect()` chooses, by preprocessor checks in this order:

| Condition | Legacy ops used |
|---|---|
| `_WIN32` | `eai_platform_windows_ops` |
| `__APPLE__` | `eai_platform_linux_ops` (no macOS adapter yet; GPIO returns `EAI_ERR_UNSUPPORTED`) |
| `__ANDROID__` | `eai_platform_linux_ops` |
| `EAI_PLATFORM_EOS_ENABLED` | `eai_platform_eos_ops` |
| otherwise, `eai_platform_is_container()` true | `eai_platform_container_ops` |
| otherwise | `eai_platform_linux_ops` |

`eai_platform_is_container()` (non-Windows only) returns true if `/.dockerenv` or `/run/.containerenv` exists, or if `/proc/1/cgroup` mentions `docker`, `kubepods`, `lxc` or `containerd`.

The EoS adapter (`platform_eos.c`) uses the EoS SDK only when `EOS_SDK_AVAILABLE` is defined; no CMake file in this repository defines it. Without it the adapter is a stub: GPIO and CPU temperature return `EAI_ERR_NOT_IMPLEMENTED`, and `get_memory_info` reports fixed values (256 MiB total, 128 MiB available).

## CMake options

From the root `CMakeLists.txt` and `platform/CMakeLists.txt`:

| Option | Default | Effect on `eai_platform` today |
|---|---|---|
| `EAI_PLATFORM_EOS` | OFF | Adds `src/platform_eos.c` and defines `EAI_PLATFORM_EOS_ENABLED` (PUBLIC) |
| `EAI_PLATFORM_LINUX` | ON | None beyond the configure summary (forced OFF on WIN32, APPLE, ANDROID, Generic) |
| `EAI_PLATFORM_WINDOWS` | OFF | None beyond the configure summary (forced ON when `WIN32`) |
| `EAI_PLATFORM_CONTAINER` | OFF | None beyond the configure summary; the container legacy adapter is always compiled |
| `EAI_PLATFORM_MACOS` | OFF | Forced ON when `APPLE` (also enables the OBJC language); no sources added |
| `EAI_PLATFORM_ANDROID` | OFF | Forced ON when `ANDROID`; no sources added |
| `EAI_PLATFORM_IOS` | OFF | Not read anywhere |
| `EAI_PLATFORM_ZEPHYR` | OFF | Not read anywhere; `core_zephyr.c` tests a macro of this name, but nothing defines it |
| `EAI_PLATFORM_FREERTOS` | OFF | Same as Zephyr (`core_freertos.c`) |
| `EAI_PLATFORM_BAREMETAL` | OFF | Forced ON (and `EAI_BUILD_CLI` OFF) when `CMAKE_SYSTEM_NAME` is `Generic`; no sources added, no macro defined |
| `EAI_HAL_THREAD` | ON | On `UNIX`, adds `hal/posix/thread_posix.c` and links `pthread` (except Android) |
| `EAI_HAL_FS` | ON | On `UNIX`, adds `hal/posix/fs_posix.c` |
| `EAI_HAL_NET` | ON | On `UNIX`, adds `hal/posix/net_posix.c` |

`EAI_HAL_THREAD`, `EAI_HAL_FS` and `EAI_HAL_NET` have no effect on Windows, where all six `hal/windows/` files are always compiled (and `ws2_32` and `ntdll` are linked).

## Existing Platform Adapters

Legacy flat adapters (always compiled, except EoS):

| Adapter | File | Notes |
|---|---|---|
| `eai_platform_linux_ops` | `platform_linux.c` | sysfs GPIO, `sysinfo()`, thermal zone 0; Apple build uses `sysctl`/Mach and returns `EAI_ERR_UNSUPPORTED` for GPIO. On Windows only a stub with `.name = "linux-unavailable"` and no functions exists. |
| `eai_platform_windows_ops` | `platform_windows.c` | Stub with `.name` only on non-Windows builds. |
| `eai_platform_container_ops` | `platform_container.c` | Non-Windows; stub on Windows. |
| `eai_platform_eos_ops` | `platform_eos.c` | Only with `EAI_PLATFORM_EOS=ON`; stub unless `EOS_SDK_AVAILABLE`. |

HAL sub-vtable instances present in `platform/src/hal/`:

| Directory | Instances defined | Compiled by CMake? |
|---|---|---|
| `hal/linux/` | `eai_hal_linux_core_ops`, `eai_hal_linux_memory_ops`, `eai_hal_linux_gpio_ops` (GPIO under `__linux__` only; `set_interrupt` returns `EAI_ERR_NOT_IMPLEMENTED`) | Yes, when `UNIX` (also used on macOS/Android builds) |
| `hal/posix/` | `eai_hal_posix_thread_ops`, `eai_hal_posix_fs_ops`, `eai_hal_posix_net_ops`, `eai_hal_posix_timer_ops` | Yes, when `UNIX` (thread/fs/net subject to `EAI_HAL_*`) |
| `hal/windows/` | `eai_hal_windows_core_ops`, `_memory_ops`, `_thread_ops`, `_fs_ops`, `_net_ops`, `_timer_ops` | Yes, when `WIN32` |
| `hal/macos/` | `eai_hal_macos_core_ops`, `eai_hal_macos_memory_ops` | No |
| `hal/android/` | `eai_hal_android_core_ops`, `eai_hal_android_memory_ops` | No |
| `hal/ios/` | `eai_hal_ios_core_ops` (`core_ios.m`) | No |
| `hal/container/` | `eai_hal_container_core_ops` | No |
| `hal/zephyr/` | `eai_hal_zephyr_core_ops` (`get_cpu_temp` returns `EAI_ERR_NOT_IMPLEMENTED`) | No |
| `hal/freertos/` | `eai_hal_freertos_core_ops` | No |
| `hal/baremetal/` | `eai_hal_baremetal_core_ops` (`get_cpu_temp` returns `EAI_ERR_NOT_IMPLEMENTED`) | No |

The macOS, Android, iOS, container, Zephyr, FreeRTOS and bare-metal files have to be added to a CMake target (and, for Zephyr, FreeRTOS and bare-metal, their guard macro defined) before they can be used. None of them provides a memory sub-vtable except macOS and Android, so a Zephyr, FreeRTOS, iOS, container or bare-metal HAL cannot pass `eai_platform_init_hal()` until a memory sub-vtable is written for it.

## Reusing POSIX Code

For a POSIX-compatible platform you can reuse the shared implementations in `hal/posix/`:

- `thread_posix.c` — pthreads (on Apple, semaphores use a different code path)
- `fs_posix.c` — POSIX file I/O
- `net_posix.c` — BSD sockets
- `timer_posix.c` — `clock_gettime` / `nanosleep`

On `UNIX` builds these are already added by `platform/CMakeLists.txt` (subject to `EAI_HAL_THREAD`, `EAI_HAL_FS`, `EAI_HAL_NET`), so reference the `eai_hal_posix_*_ops` instances from your `eai_platform_hal_t` instead of writing platform-specific versions. Each file is compiled only when `_WIN32` is not defined.
