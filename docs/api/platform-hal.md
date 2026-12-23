# Platform and HAL API Reference

The platform layer (`eai_platform` library, headers in
`platform/include/eai/`) gives eAI a uniform view of the host or device:
device and OS identification, memory, GPIO, threads, files, sockets, timers
and accelerators. It has two models that share one instance type,
`eai_platform_t`. The **legacy flat vtable** (`eai_platform_ops_t`) is what
`eai_platform_detect()` and the CLI use today. The **composed HAL**
(`eai_platform_hal_t`) is a set of per-domain sub-vtables
(`eai_hal_*_ops_t`) that you assemble yourself from backend ops tables and
pass to `eai_platform_init_hal()`. This page is the reference for every type,
function and macro in `platform.h` and `hal_*.h`. It also lists which backend
implements which sub-vtable, what each returns, which sources the build
actually compiles, and the gaps per OS. For how to write and register a new
backend, see [porting-guide.md](../porting-guide.md). This page does not
repeat it.

## Source files

- `platform/include/eai/platform.h`: instance type, legacy vtable, composed HAL, core API, `eai_hal_has_*` macros
- `platform/include/eai/hal_core.h`, `hal_memory.h`, `hal_gpio.h`, `hal_thread.h`, `hal_fs.h`, `hal_net.h`, `hal_timer.h`, `hal_accel.h`: sub-vtables
- `platform/src/platform.c`: `eai_platform_init`, `eai_platform_init_hal`, `eai_platform_detect`, `eai_platform_shutdown`
- `platform/src/platform_linux.c`, `platform_windows.c`, `platform_container.c`, `platform_eos.c`: legacy ops tables
- `platform/src/eai_api_platform.c`: `eai_api_platform_*` and `eai_api_accel_*` wrappers (declared in `common/include/eai/eai_api.h`)
- `platform/src/hal/<backend>/*.c`: HAL ops tables (`linux`, `posix`, `windows`, `macos`, `android`, `ios`, `zephyr`, `freertos`, `baremetal`, `container`)
- `platform/CMakeLists.txt`: which HAL sources are compiled; `EAI_HAL_THREAD`, `EAI_HAL_FS`, `EAI_HAL_NET`
- Tests: `tests/test_platform.c`, `tests/test_platform_hal.c`, `tests/test_hal_core.c`, `tests/test_hal_subsystems.c`, `tests/test_api_extended.c`

## Instance and vtable types (platform.h)

```c
typedef struct eai_platform_s eai_platform_t;

struct eai_platform_s {
    const eai_platform_ops_t *ops;          /* Legacy flat vtable */
    const eai_platform_hal_t *hal;          /* New composed HAL (NULL if using legacy) */
    void                     *ctx;          /* Platform-specific context */
    bool                      initialized;
};
```

An instance uses either `ops` or `hal`, never both: each init function
zeroes the struct and sets one of them. `ctx` is zeroed by init and not used
by any shipped backend. The caller owns the `eai_platform_t` storage. The
ops/HAL tables it points to must outlive it (all shipped tables are `const`
globals).

### Legacy flat vtable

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

extern const eai_platform_ops_t eai_platform_linux_ops;
extern const eai_platform_ops_t eai_platform_windows_ops;
extern const eai_platform_ops_t eai_platform_container_ops;
extern const eai_platform_ops_t eai_platform_eos_ops;
```

### Composed HAL

```c
typedef struct {
    const char                   *name;
    const eai_hal_core_ops_t     *core;     /* Required */
    const eai_hal_memory_ops_t   *memory;   /* Required */
    const eai_hal_gpio_ops_t     *gpio;     /* Nullable — desktops/containers omit */
    const eai_hal_thread_ops_t   *thread;   /* Nullable — bare-metal single-threaded omit */
    const eai_hal_fs_ops_t       *fs;       /* Nullable — MCUs without filesystem omit */
    const eai_hal_net_ops_t      *net;      /* Nullable — MCUs without networking omit */
    const eai_hal_timer_ops_t    *timer;    /* Nullable — but typically available */
    const eai_hal_accel_ops_t    *accel;    /* Nullable — platforms without GPU/NPU omit */
} eai_platform_hal_t;
```

The repository ships **no ready-made `eai_platform_hal_t`**. The backend ops
tables (`eai_hal_linux_core_ops`, `eai_hal_posix_fs_ops`, ...) are global
`const` objects, but **no public header declares them**. Declare the ones you
use with `extern`, as the tests do.

## Core API

| Function | Behaviour |
|---|---|
| `eai_status_t eai_platform_init(eai_platform_t *plat, const eai_platform_ops_t *ops);` | `EAI_ERR_INVALID` if either pointer is NULL. Zeroes `plat`, sets `plat->ops = ops`, calls `ops->init(plat)` (no NULL check on `init`), sets `initialized = true` on `EAI_OK`, and returns `init`'s status. |
| `eai_status_t eai_platform_init_hal(eai_platform_t *plat, const eai_platform_hal_t *hal);` | `EAI_ERR_INVALID` if `plat` or `hal` is NULL, or if `hal->core` or `hal->memory` is NULL. Zeroes `plat`, sets `plat->hal = hal`, calls `hal->core->init(plat)` if non-NULL. On failure it returns that status with `initialized == false`. Otherwise sets `initialized = true` and returns `EAI_OK`. Other sub-vtables and their function pointers are not checked. |
| `eai_status_t eai_platform_detect(eai_platform_t *plat);` | `EAI_ERR_INVALID` for NULL. Picks a **legacy** ops table at compile time and calls `eai_platform_init()`. `_WIN32` → `eai_platform_windows_ops`. `__APPLE__` → `eai_platform_linux_ops`. `__ANDROID__` → `eai_platform_linux_ops`. `EAI_PLATFORM_EOS_ENABLED` → `eai_platform_eos_ops`. Otherwise `eai_platform_container_ops` if `eai_platform_is_container()` is true, else `eai_platform_linux_ops`. Never selects a composed HAL. |
| `void eai_platform_shutdown(eai_platform_t *plat);` | No-op if `plat` is NULL or not initialized. Calls `ops->shutdown` if set, else `hal->core->shutdown` if set, then clears `initialized`. Safe to call twice. |
| `bool eai_platform_is_container(void);` | Declared only when `!defined(_WIN32)`. True if `/.dockerenv` or `/run/.containerenv` exists, or if `/proc/1/cgroup` contains `docker`, `kubepods`, `lxc` or `containerd`. |

Convenience macros (they test pointers only, not individual function
pointers, and are always false for a legacy instance):

```c
#define eai_hal_has_gpio(plat)   ((plat)->hal && (plat)->hal->gpio)
#define eai_hal_has_thread(plat) ((plat)->hal && (plat)->hal->thread)
#define eai_hal_has_fs(plat)     ((plat)->hal && (plat)->hal->fs)
#define eai_hal_has_net(plat)    ((plat)->hal && (plat)->hal->net)
#define eai_hal_has_timer(plat)  ((plat)->hal && (plat)->hal->timer)
#define eai_hal_has_accel(plat)  ((plat)->hal && (plat)->hal->accel)
```

There is no `eai_hal_has_core` or `eai_hal_has_memory`, because both are
required by `eai_platform_init_hal()`.

### eai_api wrappers (common/include/eai/eai_api.h)

| Function | Behaviour |
|---|---|
| `eai_status_t eai_api_platform_detect(struct eai_platform_s *plat);` | Calls `eai_platform_detect()`. |
| `eai_status_t eai_api_platform_get_info(struct eai_platform_s *plat, char *buf, size_t buf_size);` | `EAI_ERR_INVALID` for NULL `plat`/`buf` or `buf_size == 0`. `EAI_ERR_RUNTIME` if not initialized. Uses `ops->get_device_info`, else `hal->core->get_device_info`, else returns `EAI_ERR_UNSUPPORTED`. |
| `eai_status_t eai_api_platform_get_memory(struct eai_platform_s *plat, uint64_t *total, uint64_t *available);` | `EAI_ERR_INVALID` for NULL `plat`, `EAI_ERR_RUNTIME` if not initialized. Uses `ops->get_memory_info`, else `hal->memory->get_memory_info`, else `EAI_ERR_UNSUPPORTED`. `total`/`available` are passed through unchecked. |
| `void eai_api_platform_shutdown(struct eai_platform_s *plat);` | Calls `eai_platform_shutdown()`. |
| `int eai_api_accel_count(void);` | Always returns 0. |
| `eai_status_t eai_api_accel_get_name(int index, char *buf, size_t buf_size);` | `EAI_ERR_INVALID` for NULL `buf` or size 0. Otherwise writes `""` and returns `EAI_ERR_NOT_IMPLEMENTED`. |

## Legacy backends

| Table | Defined when | `name` | Device info | GPIO read/write | Memory | CPU temp |
|---|---|---|---|---|---|---|
| `eai_platform_linux_ops` | not `_WIN32` | `"linux"` | `PRETTY_NAME` from `/etc/os-release`, else `"Linux (unknown)"` / `"Linux"` | `/sys/class/gpio/gpio<pin>/value` (pin must already be exported), `EAI_ERR_IO` on failure; `EAI_ERR_UNSUPPORTED` on macOS | Linux: `sysinfo()` `totalram` / `freeram`. macOS: `hw.memsize` / free+inactive pages | `/sys/class/thermal/thermal_zone0/temp` / 1000, `EAI_ERR_IO` if absent |
| `eai_platform_windows_ops` | `_WIN32` | `"windows"` | `"Windows <major>.<minor> (Build <n>)"` via `RtlGetVersion` | `EAI_ERR_UNSUPPORTED` | `GlobalMemoryStatusEx` total / available physical | `EAI_ERR_UNSUPPORTED` |
| `eai_platform_container_ops` | not `_WIN32` | `"container"` | `"Container (Docker)"`, `"(Podman/OCI)"` or `"(unknown)"` | `EAI_ERR_UNSUPPORTED` | cgroup v2 `memory.max` / `memory.current`, then cgroup v1 `memory.limit_in_bytes` / `usage_in_bytes`, then `sysinfo()`, else zeros and `EAI_ERR_IO` | `EAI_ERR_UNSUPPORTED` |
| `eai_platform_eos_ops` | CMake `EAI_PLATFORM_EOS=ON` (defines `EAI_PLATFORM_EOS_ENABLED`) | `"eos"` | with `EOS_SDK_AVAILABLE`: EoS SDK calls; otherwise stub `"EoS Device (embedded, stub)"` | stub: `EAI_ERR_NOT_IMPLEMENTED` (read sets `*value = 0`) | stub: fixed 256 MiB total / 128 MiB available | stub: `*temp_c = 0`, `EAI_ERR_NOT_IMPLEMENTED` |

On the "wrong" OS, `linux`, `windows` and `container` tables still exist but
contain only a name (`"linux-unavailable"`, `"windows-unavailable"`,
`"container-unavailable"`) and NULL function pointers. Passing one to
`eai_platform_init()` dereferences the NULL `init`. `eai_platform_eos_ops` is
declared in the header unconditionally but defined only when
`EAI_PLATFORM_EOS` is ON. No CMake file defines `EOS_SDK_AVAILABLE`, so the
SDK path needs a manual `-DEOS_SDK_AVAILABLE` plus the EoS SDK headers
`eos/system.h`, `eos/gpio.h`, `eos/memory.h`, `eos/thermal.h`.

## HAL sub-vtables

Unless stated otherwise, the shipped implementations do **not** NULL-check
pointer arguments, and none take locks. Calls on distinct handles are
independent, but sharing a handle (file, socket) across threads needs
external locking (not documented by the code; observed absence of locking).

### hal_core.h: `eai_hal_core_ops_t` (required)

```c
typedef struct {
    eai_status_t (*init)(struct eai_platform_s *plat);
    void         (*shutdown)(struct eai_platform_s *plat);
    eai_status_t (*get_device_info)(struct eai_platform_s *plat, char *buf, size_t buf_size);
    eai_status_t (*get_os_name)(struct eai_platform_s *plat, char *buf, size_t buf_size);
    eai_status_t (*get_cpu_temp)(struct eai_platform_s *plat, float *temp_c);
    int          (*get_cpu_count)(struct eai_platform_s *plat);
} eai_hal_core_ops_t;
```

`init`/`shutdown` only log in every shipped backend. String getters use
`snprintf(buf, buf_size, ...)`, so output is truncated and NUL-terminated
when `buf_size > 0`. `get_cpu_count` never returns less than 1.

| Backend table | `get_device_info` | `get_os_name` | `get_cpu_temp` | `get_cpu_count` |
|---|---|---|---|---|
| `eai_hal_linux_core_ops` (Linux and macOS) | as legacy linux | `"Linux"` (also on macOS) | thermal zone 0, `EAI_ERR_IO` if absent | `sysconf(_SC_NPROCESSORS_ONLN)` |
| `eai_hal_windows_core_ops` | as legacy windows | `"Windows"` | `EAI_ERR_UNSUPPORTED` | `GetSystemInfo().dwNumberOfProcessors` |
| `eai_hal_macos_core_ops` | `"macOS <kern.osrelease> (<hw.model>)"` | `"macOS"` | `EAI_ERR_NOT_IMPLEMENTED` | `hw.ncpu` |
| `eai_hal_android_core_ops` | `"Android <ro.build.version.release> (<ro.product.model>)"` | `"Android"` | thermal zone 0 | `sysconf` |
| `eai_hal_ios_core_ops` (`core_ios.m`) | `"iOS <systemVersion> (<model>)"` via UIKit | `"iOS"` | `EAI_ERR_UNSUPPORTED` | `hw.ncpu` |
| `eai_hal_container_core_ops` | `"Container (Docker \| Podman/OCI \| unknown)"` | `"Linux (container)"` | `EAI_ERR_UNSUPPORTED` | `sysconf` |
| `eai_hal_zephyr_core_ops` | `"Zephyr RTOS " STRINGIFY(BUILD_VERSION)` | `"Zephyr"` | `EAI_ERR_NOT_IMPLEMENTED` | 1 |
| `eai_hal_freertos_core_ops` | `"FreeRTOS v" tskKERNEL_VERSION_NUMBER` | `"FreeRTOS"` | `EAI_ERR_NOT_IMPLEMENTED` | 1 |
| `eai_hal_baremetal_core_ops` | `"Bare-metal MCU"` | `"bare-metal"` | `EAI_ERR_NOT_IMPLEMENTED` | 1 |

Only the first two are compiled by the CMake build. See
[What the build compiles](#what-the-build-compiles).

### hal_memory.h: `eai_hal_memory_ops_t` (required)

```c
typedef struct {
    uint64_t total;
    uint64_t available;
    uint64_t heap_used;
    uint64_t heap_peak;
} eai_heap_stats_t;

typedef struct {
    eai_status_t (*get_memory_info)(struct eai_platform_s *plat, uint64_t *total, uint64_t *available);
    void        *(*alloc_aligned)(size_t size, size_t alignment);
    void         (*free_aligned)(void *ptr);
    eai_status_t (*get_heap_stats)(struct eai_platform_s *plat, eai_heap_stats_t *stats);
} eai_hal_memory_ops_t;
```

| Backend table | `get_memory_info` (NULL `total`/`available` allowed) | `alloc_aligned` / `free_aligned` | `get_heap_stats` |
|---|---|---|---|
| `eai_hal_linux_memory_ops` | Linux: `sysinfo()` `totalram`, `freeram` (free, not "available", memory). macOS: `hw.memsize`, free+inactive pages. `EAI_ERR_IO` on failure. | `posix_memalign` / `free`. Returns NULL if `alignment` is not a power of two multiple of `sizeof(void *)`. | zeroes `*stats`, returns `EAI_ERR_NOT_IMPLEMENTED` (`EAI_ERR_INVALID` for NULL) |
| `eai_hal_windows_memory_ops` | `GlobalMemoryStatusEx` `ullTotalPhys`, `ullAvailPhys` | `_aligned_malloc` / `_aligned_free`. Memory must be released with `free_aligned`, never `free()`. | same as Linux |
| `eai_hal_macos_memory_ops` | as above, but writes 0 and still returns `EAI_OK` if a query fails | `posix_memalign` / `free` | same |
| `eai_hal_android_memory_ops` | `MemTotal` / `MemAvailable` from `/proc/meminfo`, `EAI_ERR_IO` if unreadable | `posix_memalign` / `free` | same |

No backend implements heap statistics.

### hal_gpio.h: `eai_hal_gpio_ops_t` (optional)

```c
typedef enum { EAI_GPIO_INPUT = 0, EAI_GPIO_OUTPUT = 1 } eai_gpio_dir_t;
typedef enum {
    EAI_GPIO_EDGE_NONE = 0, EAI_GPIO_EDGE_RISING = 1,
    EAI_GPIO_EDGE_FALLING = 2, EAI_GPIO_EDGE_BOTH = 3,
} eai_gpio_edge_t;
typedef void (*eai_gpio_isr_t)(int pin, void *user_data);

typedef struct {
    eai_status_t (*configure)(struct eai_platform_s *plat, int pin, eai_gpio_dir_t dir);
    eai_status_t (*read)(struct eai_platform_s *plat, int pin, int *value);
    eai_status_t (*write)(struct eai_platform_s *plat, int pin, int value);
    eai_status_t (*set_interrupt)(struct eai_platform_s *plat, int pin, eai_gpio_edge_t edge,
                                  eai_gpio_isr_t isr, void *user_data);
    uint32_t     (*get_capabilities)(struct eai_platform_s *plat);
} eai_hal_gpio_ops_t;
```

Only one backend exists: `eai_hal_linux_gpio_ops` (`gpio_linux.c`, compiled
when `__linux__`, which includes Android). It uses the legacy sysfs GPIO
interface with kernel GPIO numbers:

- `configure`: writes `pin` to `/sys/class/gpio/export`, then `"out"` or
  `"in"` to `/sys/class/gpio/gpio<pin>/direction`. Returns `EAI_ERR_IO` if
  either file cannot be opened. Write errors (for example, a pin that is
  already exported) are not detected. Pins are never unexported.
- `read` / `write`: `/sys/class/gpio/gpio<pin>/value`; `EAI_ERR_IO` on
  failure.
- `set_interrupt`: returns `EAI_ERR_NOT_IMPLEMENTED`.
- `get_capabilities`: returns `0x01`, meaning "basic read/write via sysfs"
  per the source comment. No capability bit constants are defined in any
  header.

Kernels built without `CONFIG_GPIO_SYSFS` have no `/sys/class/gpio`. On such
systems every call returns `EAI_ERR_IO`.

### hal_thread.h: `eai_hal_thread_ops_t` (optional)

```c
typedef void *eai_thread_t;
typedef void *eai_mutex_t;
typedef void *eai_semaphore_t;
typedef void (*eai_thread_fn_t)(void *arg);

typedef struct {
    eai_status_t (*thread_create)(eai_thread_t *thread, eai_thread_fn_t fn, void *arg);
    eai_status_t (*thread_join)(eai_thread_t thread);
    eai_status_t (*mutex_create)(eai_mutex_t *mutex);
    eai_status_t (*mutex_lock)(eai_mutex_t mutex);
    eai_status_t (*mutex_unlock)(eai_mutex_t mutex);
    void         (*mutex_destroy)(eai_mutex_t mutex);
    eai_status_t (*semaphore_create)(eai_semaphore_t *sem, int initial);
    eai_status_t (*semaphore_wait)(eai_semaphore_t sem);
    eai_status_t (*semaphore_post)(eai_semaphore_t sem);
    void         (*semaphore_destroy)(eai_semaphore_t sem);
} eai_hal_thread_ops_t;
```

| Operation | `eai_hal_posix_thread_ops` (`thread_posix.c`) | `eai_hal_windows_thread_ops` (`thread_windows.c`) |
|---|---|---|
| `thread_create` | heap-allocates a `pthread_t` and a trampoline; `EAI_ERR_NOMEM`, `EAI_ERR_RUNTIME` if `pthread_create` fails | `CreateThread` with a heap trampoline; `EAI_ERR_NOMEM`, `EAI_ERR_RUNTIME` |
| `thread_join` | `EAI_ERR_INVALID` for NULL; `pthread_join`, then frees the handle | `EAI_ERR_INVALID` for NULL; `WaitForSingleObject(INFINITE)`, then `CloseHandle` |
| Mutex | `pthread_mutex_t` with default attributes (not recursive); lock/unlock return `EAI_ERR_RUNTIME` on error | `CRITICAL_SECTION` (recursive for the owning thread); lock/unlock always return `EAI_OK` |
| Semaphore | Linux and others: unnamed `sem_init`. Apple: named `sem_open("/eai_sem_<pid>_<n>", O_CREAT \| O_EXCL)`, unlinked on destroy; `initial < 0` → `EAI_ERR_INVALID` | `CreateSemaphoreW(initial, max 0x7FFFFFFF)`; `EAI_ERR_RUNTIME` on failure |
| `*_destroy` | NULL-safe | NULL-safe |

Notes: there is no detach, timed wait, try-lock or thread priority/stack-size
control. Every thread must be joined exactly once, otherwise its handle
leaks, and joining twice is a use-after-free. Wait and lock functions block
indefinitely. Mutex recursion differs between backends, so do not rely on
it.

### hal_fs.h: `eai_hal_fs_ops_t` (optional)

```c
typedef void *eai_file_t;
typedef enum {
    EAI_FILE_READ = 0x01, EAI_FILE_WRITE = 0x02,
    EAI_FILE_APPEND = 0x04, EAI_FILE_CREATE = 0x08,
} eai_file_flags_t;

typedef struct {
    eai_status_t (*file_open)(eai_file_t *file, const char *path, int flags);
    eai_status_t (*file_read)(eai_file_t file, void *buf, size_t size, size_t *bytes_read);
    eai_status_t (*file_write)(eai_file_t file, const void *buf, size_t size, size_t *bytes_written);
    void         (*file_close)(eai_file_t file);
    eai_status_t (*file_size)(const char *path, uint64_t *size);
    bool         (*file_exists)(const char *path);
    eai_status_t (*dir_create)(const char *path);
} eai_hal_fs_ops_t;
```

`eai_hal_posix_fs_ops` and `eai_hal_windows_fs_ops` share the same logic on
top of C stdio. `eai_file_t` is a `FILE *`. Flags map to `fopen` modes in
this order:

| Flags | Mode | Effect |
|---|---|---|
| `APPEND` and `READ` | `"a+b"` | read anywhere, writes appended, created if missing |
| `APPEND` | `"ab"` | append, created if missing |
| `WRITE` and `READ` and `CREATE` | `"w+b"` | **truncates** or creates |
| `WRITE` and `READ` | `"r+b"` | file must exist |
| `WRITE` (with or without `CREATE`) | `"wb"` | truncates or creates |
| anything else, including `CREATE` alone | `"rb"` | read only |

- `file_open`: `EAI_ERR_IO` if `fopen` fails.
- `file_read`: returns `EAI_OK` if any bytes were read or end-of-file was
  reached (so reading at EOF gives `EAI_OK` with `*bytes_read == 0`),
  otherwise `EAI_ERR_IO`. `bytes_read` may be NULL.
- `file_write`: `EAI_OK` only if all `size` bytes were written. `bytes_written`
  may be NULL.
- `file_close`: NULL-safe.
- `file_size`: `stat` / `_stat64`; `EAI_ERR_IO` if the path does not exist.
- `file_exists`: true for any existing path, including directories.
- `dir_create`: creates one level (`mkdir(path, 0755)` / `_mkdir`).
  "Already exists" counts as success, even if the existing path is a regular
  file.
- Windows paths go through narrow-character `fopen` / `GetFileAttributesA`,
  so non-ASCII paths depend on the active code page.

### hal_net.h: `eai_hal_net_ops_t` (optional)

```c
typedef void *eai_socket_t;
typedef enum { EAI_SOCK_TCP = 0, EAI_SOCK_UDP = 1 } eai_socket_type_t;

typedef struct {
    eai_status_t (*socket_create)(eai_socket_t *sock, eai_socket_type_t type);
    eai_status_t (*connect)(eai_socket_t sock, const char *host, uint16_t port);
    eai_status_t (*send)(eai_socket_t sock, const void *data, size_t len, size_t *sent);
    eai_status_t (*recv)(eai_socket_t sock, void *buf, size_t buf_size, size_t *received);
    void         (*close)(eai_socket_t sock);
    eai_status_t (*dns_resolve)(const char *hostname, char *ip_buf, size_t ip_buf_size);
} eai_hal_net_ops_t;
```

`eai_hal_posix_net_ops` (BSD sockets) and `eai_hal_windows_net_ops`
(Winsock 2.2) follow the contract written in `hal_net.h`, and the code
matches it:

| Operation | Behaviour |
|---|---|
| `socket_create` | `EAI_ERR_INVALID` for NULL `sock` or an unknown type; `*sock = NULL` before trying. IPv4 only (`AF_INET`). `EAI_ERR_IO` if `socket()` fails. The handle stores the descriptor + 1, so NULL is never a valid socket. |
| `connect` | `EAI_ERR_INVALID` for NULL `sock` or NULL/empty `host`. Resolves `host` with `getaddrinfo` (IPv4) and calls `connect()` once, blocking. `EAI_ERR_CONNECT` on resolution or connection failure. Works on UDP sockets (sets the default peer). |
| `send` / `recv` | `EAI_ERR_INVALID` for NULL `sock`/buffer; one `send()`/`recv()` call, which may be partial; `EAI_ERR_IO` on error. `*sent`/`*received` are zeroed first and may be NULL. `recv` returns `EAI_OK` with 0 bytes when the peer closes. Windows clamps lengths to `INT_MAX`. |
| `close` | No-op for NULL; otherwise `close()` / `closesocket()`. The handle must not be used again. |
| `dns_resolve` | Writes the first IPv4 address as dotted text. `EAI_ERR_INVALID` for NULL/empty arguments or a buffer too small for the text (at least 16 bytes covers any address); `EAI_ERR_NOT_FOUND` if resolution fails. `ip_buf[0]` is set to `'\0'` on every failure path where the buffer is writable. |

No timeouts, non-blocking mode, `bind`/`listen`/`accept`, or IPv6 are
offered. On Windows, `WSAStartup` is called lazily the first time and
guarded by a plain static flag (not thread-safe on first use).
`WSACleanup` is never called.

### hal_timer.h: `eai_hal_timer_ops_t` (optional)

```c
typedef struct {
    uint64_t     (*get_time_ms)(void);
    uint64_t     (*get_time_us)(void);
    void         (*sleep_ms)(uint32_t ms);
    void         (*sleep_us)(uint32_t us);
} eai_hal_timer_ops_t;
```

| | `eai_hal_posix_timer_ops` | `eai_hal_windows_timer_ops` |
|---|---|---|
| Clock | `clock_gettime(CLOCK_MONOTONIC)` | `QueryPerformanceCounter` / `QueryPerformanceFrequency` |
| `sleep_ms` | `nanosleep` (returns early on a signal, not resumed) | `Sleep(ms)` |
| `sleep_us` | `nanosleep` | `us < 1000`: busy-wait on QPC. Otherwise `Sleep(us / 1000)`, which drops the sub-millisecond remainder. |

The time values are monotonic, with an arbitrary epoch. They are not wall
clock time.

### hal_accel.h: `eai_hal_accel_ops_t` (optional)

```c
typedef enum {
    EAI_ACCEL_TYPE_CPU = 0, EAI_ACCEL_TYPE_GPU = 1,
    EAI_ACCEL_TYPE_NPU = 2, EAI_ACCEL_TYPE_DSP = 3,
} eai_accel_type_t;

typedef struct {
    char             name[64];
    eai_accel_type_t type;
    uint64_t         memory_bytes;
    uint32_t         compute_units;
} eai_accel_info_t;

typedef struct {
    int          (*enumerate_devices)(eai_accel_info_t *devices, int max_devices);
    uint32_t     (*get_capabilities)(int device_id);
    eai_status_t (*get_info)(int device_id, eai_accel_info_t *info);
} eai_hal_accel_ops_t;
```

**No backend implements this sub-vtable.** Nothing outside the header and
`tests/test_platform_hal.c` (which checks `eai_hal_has_accel` is false)
refers to it. Accelerator support lives in the separate `accel/` module.

## What the build compiles

`platform/CMakeLists.txt` always compiles `platform.c`, `platform_linux.c`,
`platform_windows.c`, `platform_container.c` and `eai_api_platform.c`, plus
`platform_eos.c` when `EAI_PLATFORM_EOS=ON`. HAL sources depend only on the
host type:

| Build | HAL ops tables available to link |
|---|---|
| `WIN32` | `eai_hal_windows_core_ops`, `_memory_ops`, `_thread_ops`, `_fs_ops`, `_net_ops`, `_timer_ops` (the `EAI_HAL_*` options are ignored; links `ws2_32`, `ntdll`) |
| `UNIX` (Linux, Android, macOS, iOS) | `eai_hal_linux_core_ops`, `eai_hal_linux_memory_ops`, `eai_hal_posix_timer_ops`, `eai_hal_linux_gpio_ops` (only where `__linux__`), plus `eai_hal_posix_thread_ops` if `EAI_HAL_THREAD`, `eai_hal_posix_fs_ops` if `EAI_HAL_FS`, `eai_hal_posix_net_ops` if `EAI_HAL_NET` |
| Neither (`CMAKE_SYSTEM_NAME Generic`, bare-metal) | none |

The `macos/`, `android/`, `ios/`, `container/`, `zephyr/`, `freertos/` and
`baremetal/` directories are **not compiled by any CMakeLists.txt**. The
`EAI_PLATFORM_MACOS`, `_ANDROID`, `_IOS`, `_ZEPHYR`, `_FREERTOS`,
`_BAREMETAL` and `_CONTAINER` CMake options do not add sources or compile
definitions. The zephyr, freertos and baremetal files are additionally
guarded by `EAI_PLATFORM_ZEPHYR` / `EAI_PLATFORM_FREERTOS` /
`EAI_PLATFORM_BAREMETAL` preprocessor macros that nothing defines. To use
them, add them to your own build as the porting guide describes.

### EAI_HAL_THREAD, EAI_HAL_FS, EAI_HAL_NET

| Option | Default | Effect |
|---|---|---|
| `EAI_HAL_THREAD` | ON | On `UNIX`: compiles `hal/posix/thread_posix.c` and links `pthread` (except Android). |
| `EAI_HAL_FS` | ON | On `UNIX`: compiles `hal/posix/fs_posix.c`. |
| `EAI_HAL_NET` | ON | On `UNIX`: compiles `hal/posix/net_posix.c`. |

They are declared in `platform/CMakeLists.txt`. They have no effect on
Windows or bare-metal builds, and they define no preprocessor macro, so code
cannot test them with `#ifdef`. Turning one OFF removes the corresponding
`eai_hal_posix_*_ops` symbol. `tests/test_hal_subsystems.c` references the
posix fs, thread and net tables unconditionally on Linux and macOS, so
building tests with any of these OFF is expected to fail at link time
(Inferred, not run).

## Gaps per OS

| OS / target | Usable HAL parts (as built) | Missing or degraded |
|---|---|---|
| Linux | core, memory, gpio (sysfs), timer, thread, fs, net | accel; heap stats; GPIO interrupts; `get_memory_info` reports free, not available, RAM |
| Windows | core, memory, thread, fs, net, timer | gpio (no backend); accel; CPU temperature (`EAI_ERR_UNSUPPORTED`); heap stats |
| macOS | Linux core (reports OS name `"Linux"`), Linux memory (macOS code path), timer, thread (named semaphores), fs, net | gpio (no symbol; `gpio_linux.c` is `__linux__`-only); CPU temperature (`EAI_ERR_IO`); `hal/macos/` not compiled; `eai_platform_detect` uses the legacy `linux` ops |
| Android | Linux core (OS name `"Linux"`), Linux memory (`sysinfo`), sysfs gpio, posix timer/thread/fs/net | `hal/android/` not compiled; `eai_platform_detect` uses the legacy `linux` ops |
| iOS | same `UNIX` sources as macOS (Inferred; no CI builds iOS) | `core_ios.m` not compiled |
| Containers | legacy `container` ops through `eai_platform_detect` (cgroup-aware memory) | `eai_hal_container_core_ops` not compiled; a composed HAL uses the Linux tables |
| Bare-metal (`Generic`) | none (only the legacy files, which contain host-oriented code) | every HAL sub-vtable; `eai_hal_baremetal_core_ops` not compiled |
| Zephyr, FreeRTOS | none | no build integration; only a core table each, not compiled |

## Example

Adapted from `tests/test_hal_core.c` and `tests/test_hal_subsystems.c`
(Linux or macOS, default options):

```c
#include <stdio.h>
#include "eai/platform.h"

extern const eai_hal_core_ops_t   eai_hal_linux_core_ops;
extern const eai_hal_memory_ops_t eai_hal_linux_memory_ops;
extern const eai_hal_timer_ops_t  eai_hal_posix_timer_ops;
extern const eai_hal_fs_ops_t     eai_hal_posix_fs_ops;

static const eai_platform_hal_t my_hal = {
    .name   = "my-linux",
    .core   = &eai_hal_linux_core_ops,
    .memory = &eai_hal_linux_memory_ops,
    .timer  = &eai_hal_posix_timer_ops,
    .fs     = &eai_hal_posix_fs_ops,
};

int main(void)
{
    eai_platform_t plat;
    if (eai_platform_init_hal(&plat, &my_hal) != EAI_OK) return 1;

    char info[128];
    plat.hal->core->get_device_info(&plat, info, sizeof(info));

    uint64_t total = 0, avail = 0;
    plat.hal->memory->get_memory_info(&plat, &total, &avail);

    if (eai_hal_has_fs(&plat) && plat.hal->fs->file_exists("/etc/os-release"))
        printf("%s, %llu MiB total\n", info, (unsigned long long)(total >> 20));

    uint64_t t0 = plat.hal->timer->get_time_ms();
    plat.hal->timer->sleep_ms(10);
    printf("slept %llu ms\n", (unsigned long long)(plat.hal->timer->get_time_ms() - t0));

    eai_platform_shutdown(&plat);
    return 0;
}
```

Link against `eai_platform` and `eai_common`. On Windows, use the
`eai_hal_windows_*` tables instead.

## Limitations

- `eai_platform_detect()` and the CLI use only the legacy vtable. Nothing in
  the library builds or selects a composed HAL for you.
- HAL ops tables have no public declarations. You need to write `extern`
  declarations yourself.
- No shipped implementation NULL-checks its pointer arguments, except where
  this page says it does.
- No locking anywhere in the platform layer. Initialising or shutting down
  one `eai_platform_t` from several threads is not safe as observed.
- Verified for this page: on Windows (MinGW-w64 GCC), `eai_platform_tests`,
  `eai_hal_core_tests`, `eai_platform_hal_tests` and
  `eai_hal_subsystem_tests` passed under `ctest`. The POSIX, macOS and
  Android paths were read, not run.
