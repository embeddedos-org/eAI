# EAI-Min sensor registry and update manager (`eai_min/sensor.h`, `eai_min/update.h`)

The **sensor registry** (`eai_sensor_registry_t`) stores up to 32 named sensors, each with a read callback that the caller supplies. On each read it applies a linear calibration and clamps the result to a range, keeps an 8-sample moving average, and marks a sensor *stale* when filtered reads come too long after the last real read. The **update manager** (`eai_min_update_t`) is a state machine for replacing a model, adapter, firmware or config file. It computes the SHA-256 of a file that is already on disk, compares the digest with an expected hex digest, moves or copies the file to the target path, and records a "rollback" path. It does not download anything, and its rollback changes only the stored path, not any file. Both modules keep all state in caller-owned structs, allocate nothing on the heap, and use no locking, so both are not thread-safe as observed.

## Source files

- `min/include/eai_min/sensor.h`, `min/src/sensor.c`
- `min/include/eai_min/update.h`, `min/src/update.c`
- `tests/test_min.c`: `test_sensor_long_name` (the only test for either module. Nothing in `tests/` calls `eai_min_update_*`.)

Both modules use `time(NULL) * 1000` as their millisecond clock, so all timestamps and timeouts have **one-second resolution**.

---

## Sensor registry

### Constants

| Macro | Value | Meaning |
|---|---|---|
| `EAI_SENSOR_MAX` | `32` | Maximum number of registered sensors |
| `EAI_SENSOR_NAME_MAX` | `64` | Name buffer size. Names must have `strlen(name) < 64` **bytes**, or they are refused. |
| `EAI_SENSOR_FILTER_WINDOW` | `8` | Moving-average window |

### Types

```c
typedef enum {
    EAI_SENSOR_TEMPERATURE, EAI_SENSOR_PRESSURE, EAI_SENSOR_HUMIDITY,
    EAI_SENSOR_IMU_ACCEL, EAI_SENSOR_IMU_GYRO, EAI_SENSOR_IMU_MAG,
    EAI_SENSOR_CAMERA, EAI_SENSOR_LIDAR, EAI_SENSOR_PROXIMITY,
    EAI_SENSOR_LIGHT, EAI_SENSOR_GAS, EAI_SENSOR_CURRENT,
    EAI_SENSOR_VOLTAGE, EAI_SENSOR_CUSTOM,
} eai_sensor_type_t;

typedef enum {
    EAI_SENSOR_OK,
    EAI_SENSOR_STALE,
    EAI_SENSOR_FAULT,
    EAI_SENSOR_OFFLINE,
} eai_sensor_status_t;

typedef struct {
    float  offset;
    float  scale;
    float  min_valid;
    float  max_valid;
} eai_sensor_calibration_t;

typedef eai_status_t (*eai_sensor_read_fn)(int sensor_id, float *value, void *user_data);
```

`eai_sensor_t` (see the header for the full list of fields) holds the name, type, status, calibration, `read_fn`, `user_data`, `last_value`, `filtered_value`, the filter ring buffer (`filter_buf`, `filter_idx`, `filter_count`), `last_read_ts`, `stale_timeout_ms` and `active`. `eai_sensor_registry_t` is `{ eai_sensor_t sensors[EAI_SENSOR_MAX]; int count; }`, 5384 bytes with 64-bit MinGW gcc.

The type is used only for log and list output. Every type is read the same way, as one `float`. There is no handling for multi-axis or image data (for example `EAI_SENSOR_CAMERA`).

### Functions

```c
eai_status_t eai_sensor_registry_init(eai_sensor_registry_t *reg);
eai_status_t eai_sensor_register(eai_sensor_registry_t *reg, const char *name,
                                  eai_sensor_type_t type, eai_sensor_read_fn read_fn,
                                  void *user_data);
eai_status_t eai_sensor_calibrate(eai_sensor_registry_t *reg, const char *name,
                                   const eai_sensor_calibration_t *cal);
eai_status_t eai_sensor_read(eai_sensor_registry_t *reg, const char *name, float *value);
eai_status_t eai_sensor_read_filtered(eai_sensor_registry_t *reg, const char *name, float *value);
eai_status_t eai_sensor_set_stale_timeout(eai_sensor_registry_t *reg, const char *name,
                                           uint32_t timeout_ms);
eai_sensor_t *eai_sensor_find(eai_sensor_registry_t *reg, const char *name);
int           eai_sensor_count_active(const eai_sensor_registry_t *reg);
void          eai_sensor_list(const eai_sensor_registry_t *reg);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_sensor_registry_init` | Zeroes the registry. | `EAI_ERR_INVALID` if NULL, otherwise `EAI_OK` |
| `eai_sensor_register` | Adds a sensor with defaults: calibration `offset 0`, `scale 1`, range `[-1e9, 1e9]`, `stale_timeout_ms = 5000`, status OK, `active = true`. `user_data` is stored as a borrowed pointer and passed to every `read_fn` call. | `EAI_ERR_INVALID` if `reg`, `name` or `read_fn` is NULL, the name is 64 bytes or longer, or the name is already registered. `EAI_ERR_NOMEM` if 32 sensors are registered. Otherwise `EAI_OK`. |
| `eai_sensor_calibrate` | Replaces the whole calibration struct. No validation (for example, `min_valid > max_valid` is accepted). Does not clear the filter history. | `EAI_ERR_INVALID` on NULL, `EAI_ERR_NOT_FOUND` if the name is unknown, otherwise `EAI_OK` |
| `eai_sensor_read` | Calls `read_fn`, calibrates, stores the result, updates the filter, and writes `*value`. | see "Read path" |
| `eai_sensor_read_filtered` | Returns the moving average (see below). | see below |
| `eai_sensor_set_stale_timeout` | Sets `stale_timeout_ms`. 0 turns staleness detection off. | `EAI_ERR_INVALID` on NULL, `EAI_ERR_NOT_FOUND`, or `EAI_OK` |
| `eai_sensor_find` | Exact `strcmp` lookup. | Mutable pointer into the registry, or NULL |
| `eai_sensor_count_active` | Number of sensors with `active == true`. | count, or 0 if NULL |
| `eai_sensor_list` | Prints a table (name, type, status, last value, filtered value) to stdout. | none |

There is no unregister function. No function sets `active = false` or the status `EAI_SENSOR_OFFLINE`. To turn a sensor off, set `eai_sensor_find(reg, name)->active = false` yourself. After that, `eai_sensor_read` returns `EAI_ERR_UNSUPPORTED`.

### Read path (`eai_sensor_read`)

1. `EAI_ERR_INVALID` on NULL arguments. `EAI_ERR_NOT_FOUND` if the name is unknown. `EAI_ERR_UNSUPPORTED` if `active` is false.
2. Calls `read_fn(0, &raw, user_data)`. **The `sensor_id` argument is always `0`**, not the sensor's index. Use `user_data` to tell sensors apart in a shared callback.
3. If the callback returns anything other than `EAI_OK`, the status becomes `EAI_SENSOR_FAULT` and that status is returned. `*value`, `last_value` and the filter are left unchanged.
4. Otherwise: `calibrated = (raw + offset) * scale`, then clamped to `[min_valid, max_valid]`. Values outside the range are clamped, not rejected, and the status does not change because of clamping. The function stores `last_value`, sets `last_read_ts` to now (seconds x 1000), sets the status to OK, pushes the value into the 8-slot ring buffer, recomputes `filtered_value` as the mean of the samples stored so far (up to 8), writes `*value = calibrated` and returns `EAI_OK`.

### Filtered read and staleness (`eai_sensor_read_filtered`)

- With no samples yet (`filter_count == 0`), it simply calls `eai_sensor_read` and returns its result.
- Otherwise it **does not call the sensor**. It returns the stored `filtered_value` with `EAI_OK`. If `stale_timeout_ms > 0` and `now - last_read_ts > stale_timeout_ms`, it first sets the status to `EAI_SENSOR_STALE` and logs a warning. The stale value is still returned with `EAI_OK`, so check `eai_sensor_find(reg, name)->status` if staleness matters. The status goes back to OK on the next successful `eai_sensor_read`.
- It does not check `active` once samples exist.

Because the clock has one-second steps, the default 5000 ms timeout trips somewhere between 5 and 6 seconds after the last read. Timeouts below 1000 ms behave like "stale after the next second boundary".

### Example

Adapted from `tests/test_min.c`.

```c
#include "eai_min/sensor.h"
#include <stdio.h>

static eai_status_t read_adc(int sensor_id, float *value, void *user_data)
{
    (void)sensor_id;                         /* always 0: use user_data instead */
    *value = *(const float *)user_data;      /* replace with a real ADC read */
    return EAI_OK;
}

void sensor_demo(void)
{
    static float fake_adc = 512.0f;
    static eai_sensor_registry_t reg;

    eai_sensor_registry_init(&reg);
    eai_sensor_register(&reg, "board_temp", EAI_SENSOR_TEMPERATURE, read_adc, &fake_adc);

    eai_sensor_calibration_t cal = { .offset = -500.0f, .scale = 0.1f,
                                     .min_valid = -40.0f, .max_valid = 125.0f };
    eai_sensor_calibrate(&reg, "board_temp", &cal);

    float v = 0.0f;
    if (eai_sensor_read(&reg, "board_temp", &v) == EAI_OK)
        printf("board_temp = %.1f C\n", v);   /* (512 - 500) * 0.1 = 1.2 */
}
```

---

## Update manager

### Constants and types

| Macro | Value | Meaning |
|---|---|---|
| `EAI_UPDATE_PATH_MAX` | `256` | Size of each path buffer. Longer paths are **silently cut** to 255 bytes. |
| `EAI_UPDATE_HASH_MAX` | `72` | Size of each hash buffer. Longer hashes are cut to 71 bytes. |

```c
typedef enum {
    EAI_UPDATE_IDLE, EAI_UPDATE_DOWNLOADING, EAI_UPDATE_VERIFYING,
    EAI_UPDATE_APPLYING, EAI_UPDATE_DONE, EAI_UPDATE_FAILED,
    EAI_UPDATE_ROLLING_BACK,
} eai_update_state_t;

typedef enum {
    EAI_UPDATE_MODEL, EAI_UPDATE_ADAPTER, EAI_UPDATE_FIRMWARE, EAI_UPDATE_CONFIG,
} eai_update_type_t;
```

`eai_min_update_t` holds `state`, `type`, the `current_path`, `pending_path` and `rollback_path` buffers, `expected_hash`, `computed_hash`, `file_size_bytes`, `bytes_received`, `started_ts`, `completed_ts`, `signature_valid`, `retry_count` and `max_retries` (960 bytes with 64-bit MinGW gcc). The type is only used in log messages: every type is handled the same way.

These fields are **never updated by `update.c`** after `init` or `prepare`: `file_size_bytes`, `bytes_received`, `retry_count` (reset to 0 by `prepare`) and `max_retries` (set to 3 by `init`). There is no download or retry logic. The caller fills `file_size_bytes`/`bytes_received` if it wants `eai_min_update_progress()` to report anything.

### Functions

```c
eai_status_t eai_min_update_init(eai_min_update_t *upd);
eai_status_t eai_min_update_prepare(eai_min_update_t *upd, eai_update_type_t type,
                                     const char *new_path, const char *expected_hash);
eai_status_t eai_min_update_verify(eai_min_update_t *upd);
eai_status_t eai_min_update_apply(eai_min_update_t *upd, const char *target_path);
eai_status_t eai_min_update_rollback(eai_min_update_t *upd);
eai_status_t eai_min_update_set_current(eai_min_update_t *upd, const char *path);
eai_update_state_t eai_min_update_state(const eai_min_update_t *upd);
float        eai_min_update_progress(const eai_min_update_t *upd);
```

### State machine

```text
IDLE / DONE / FAILED --prepare--> DOWNLOADING --verify--> APPLYING --apply--> DONE
                                       |                      |
                                       +--verify fails--> FAILED <--apply fails
DONE (with rollback_path) --rollback--> DONE (current_path = old path)
```

| Function | Accepted states | Behaviour | Returns |
|---|---|---|---|
| `eai_min_update_init` | any | Zeroes the struct, state IDLE, `max_retries = 3`. | `EAI_ERR_INVALID` on NULL, otherwise `EAI_OK` |
| `eai_min_update_prepare` | IDLE, DONE, FAILED | Copies `new_path` into `pending_path` and `expected_hash` (empty if NULL), and sets the state to `DOWNLOADING`, `started_ts`, `retry_count = 0` and `signature_valid = false`. The file is not touched. | `EAI_ERR_INVALID` if `upd` or `new_path` is NULL, or the state is DOWNLOADING, VERIFYING, APPLYING or ROLLING_BACK (this includes after a successful `verify` and before `apply`). Otherwise `EAI_OK`. |
| `eai_min_update_verify` | **any** (the state is not checked) | Sets the state to VERIFYING. An empty `expected_hash` gives FAILED with `EAI_ERR_SIGNATURE`. Otherwise it streams `pending_path` through SHA-256, writes the lowercase hex digest into `computed_hash`, and compares. A match sets `signature_valid = true`, state APPLYING and returns `EAI_OK`. | `EAI_ERR_INVALID` (NULL), `EAI_ERR_SIGNATURE` (no hash), `EAI_ERR_NOT_FOUND` (cannot open the file), `EAI_ERR_PERMISSION` (digest mismatch). Each failure sets the state to FAILED. |
| `eai_min_update_apply` | APPLYING or VERIFYING | Copies `current_path` (if set) into `rollback_path`, then installs `pending_path` at `target_path` (see below). On success, sets `current_path = target_path`, `completed_ts` and state DONE. | `EAI_ERR_INVALID` (NULL or wrong state), `EAI_ERR_NOT_FOUND`, `EAI_ERR_PERMISSION` (cannot create the temporary file), `EAI_ERR_IO`. Failures set FAILED. |
| `eai_min_update_rollback` | any | If `rollback_path` is set: copies it into `current_path`, clears `rollback_path`, state DONE. | `EAI_ERR_INVALID` (NULL), `EAI_ERR_NOT_FOUND` (no rollback path), otherwise `EAI_OK` |
| `eai_min_update_set_current` | any | Copies `path` into `current_path`. Use it at startup to record the file currently installed. | `EAI_ERR_INVALID` on NULL, otherwise `EAI_OK` |
| `eai_min_update_state` | any | Current state. | `upd->state`, or `EAI_UPDATE_IDLE` if NULL |
| `eai_min_update_progress` | any | `bytes_received / file_size_bytes * 100`, capped at 100. | 0.0 if NULL or `file_size_bytes == 0` |

### Hash format

- `expected_hash` must be the **bare 64-character lowercase hex** SHA-256 digest. The comparison is a case-sensitive `strcmp` against `computed_hash`.
- An uppercase digest fails with `EAI_ERR_PERMISSION`. So does the `sha256:<hex>` form used by `eai_model_manifest_t.hash` (checked locally: the prefixed form returned `EAI_ERR_PERMISSION`). Remove the `sha256:` prefix before calling `prepare`.
- This is a hash comparison only. There is no public-key signature check, even though the struct field is named `signature_valid` and one error code is `EAI_ERR_SIGNATURE`. Anyone who can supply both the file and the expected hash can make an update pass.
- The SHA-256 code is inside `update.c`. It gave the standard digest for `"abc"` (`ba7816bf...f20015ad`) in a local test.

### How `apply` installs the file

1. It tries `rename(pending_path, target_path)`. On success the pending file is **moved**, not copied. On POSIX within one filesystem this is atomic and replaces an existing target.
2. If `rename` fails (always on Windows when the target exists, and across filesystems), it copies `pending_path` to `<target_path>.tmp` with 4 KiB `fread`/`fwrite`, then calls `remove(target_path)`, then `rename(tmp, target_path)`. Between the `remove` and the `rename` there is no file at `target_path`, so a crash at that point leaves no installed file. In this path the pending file is left where it was. Write errors delete the temporary file.
3. The file is not hashed again, so a change to `pending_path` between `verify` and `apply` is not detected.

### Rollback only updates the path

`eai_min_update_rollback()` does not restore any file. It only sets `current_path` back to the earlier path. If the update was installed over the same path (`target_path == current_path`, the usual case), the old file was already replaced by `rename` or deleted by `remove`, so after a rollback `current_path` names a file that now contains the **new** content. For a real rollback, install each version at a different path (for example `model_v2.bin`), and use `current_path`/`rollback_path` to choose which one to load.

### Example

```c
#include "eai_min/update.h"
#include <stdio.h>

eai_status_t install_model(const char *downloaded, const char *hex_sha256)
{
    eai_min_update_t upd;
    eai_min_update_init(&upd);
    eai_min_update_set_current(&upd, "models/model_v1.eaim");

    eai_status_t s = eai_min_update_prepare(&upd, EAI_UPDATE_MODEL, downloaded, hex_sha256);
    if (s != EAI_OK) return s;
    s = eai_min_update_verify(&upd);           /* bare lowercase hex, no "sha256:" */
    if (s != EAI_OK) {
        printf("verify failed: %d computed=%s\n", (int)s, upd.computed_hash);
        return s;
    }
    /* separate path per version keeps rollback meaningful */
    return eai_min_update_apply(&upd, "models/model_v2.eaim");
}
```

## Limitations

- Sensor: one float per read. `sensor_id` is always 0. Out-of-range values are clamped silently. Staleness is only checked in `read_filtered` and is reported through `status`, not the return code. There is no unregister, and OFFLINE is never set. The clock has one-second resolution.
- Update: no download, retry or progress tracking. A plain hash replaces a real signature. Rollback changes only the stored path. On Windows the copy path is not atomic. Paths over 255 bytes are cut silently, which can point at a different file. The `verify` read loop (`while (!feof(f))`) does not check `ferror`, so a read error that never reaches end-of-file would loop forever.
- Neither module has locking. Only sensor name-length handling is tested in `tests/`.
