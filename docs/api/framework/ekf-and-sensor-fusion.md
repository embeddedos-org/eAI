# EAI-Framework: Kalman filter (ekf) and sensor fusion

Two estimation modules in the `eai_framework` static library. **`ekf.h`** is a
fixed-size, multi-state Kalman filter: a state vector of up to 6 elements, a
dense covariance, and caller-supplied transition and measurement matrices.
Despite the "EKF" name it implements only the linear predict/update equations;
for a nonlinear model the caller must supply the linearised (Jacobian) `F` and
`H` at each step and compute any nonlinear prediction itself. **`sensor_fusion.h`**
combines several sources that each report *the same scalar* into one value per
named group, using a weighted average, a one-dimensional Kalman filter, a
median-style vote, or min/max. Neither module allocates heap memory. The
sensor fusion engine is included by the umbrella `eai_fw/eai_framework.h`; the
filter is not (include `eai_fw/ekf.h` directly).

## Source files

- `framework/include/eai_fw/ekf.h`, `framework/src/ekf.c`
- `framework/include/eai_fw/sensor_fusion.h`, `framework/src/sensor_fusion.c`
- Tests: `tests/test_ekf.c` (CTest `eai_ekf_tests`),
  `tests/test_sensor_fusion.c` (CTest `eai_sensor_fusion_tests`). Both are built
  only when `EAI_BUILD_FRAMEWORK=ON` (the default) and tests are enabled.

---

## Multi-state Kalman filter (`ekf.h`)

### State layout and conventions

```c
#define EAI_EKF_MAX_STATE   6   /* max state dimension n */
#define EAI_EKF_MAX_MEAS    3   /* max measurement dimension m per update */

typedef struct {
    uint8_t n;
    float   x[EAI_EKF_MAX_STATE];
    float   P[EAI_EKF_MAX_STATE * EAI_EKF_MAX_STATE];
    bool    initialised;
} eai_ekf_t;
```

| Symbol | Shape | Meaning |
|---|---|---|
| `x` | n | state estimate |
| `P` | n x n | state covariance |
| `F` | n x n | state transition (caller input) |
| `Q` | n x n | process noise (caller input) |
| `z` | m | measurement (caller input) |
| `H` | m x n | measurement model (caller input) |
| `R` | m x m | measurement noise (caller input) |

All matrices are dense, row-major `float` arrays. Element (i, j) of an `r x c`
matrix is at `[i * c + j]`. Inside `eai_ekf_t`, `P` uses the **actual** `n` as
its row stride, not `EAI_EKF_MAX_STATE`: element (i, j) is `P[i * n + j]`, and
only the first `n * n` floats are meaningful (see `test_covariance_stays_symmetric`,
which reads `ekf.P[i * 4 + j]` for `n = 4`). The meaning of each state element
is up to you; `eai_ekf_const_velocity_F()` assumes `[positions..., velocities...]`.

### Functions

```c
eai_status_t eai_ekf_init(eai_ekf_t *ekf, uint8_t n, float initial_variance);
eai_status_t eai_ekf_predict(eai_ekf_t *ekf, const float *F, const float *Q);
eai_status_t eai_ekf_update(eai_ekf_t *ekf, const float *z, uint8_t m,
                            const float *H, const float *R);
float        eai_ekf_state(const eai_ekf_t *ekf, uint8_t i);
float        eai_ekf_variance(const eai_ekf_t *ekf, uint8_t i);
eai_status_t eai_ekf_const_velocity_F(float *F, uint8_t n, float dt_s);
```

| Function | Behaviour | Errors / return |
|---|---|---|
| `eai_ekf_init` | Zeroes the struct, sets `n`, puts `initial_variance` on the diagonal of `P`, sets `initialised`. `initial_variance` is not validated (0 or negative is accepted). A large value lets the first measurements dominate. | `EAI_ERR_INVALID` if `ekf` is NULL, `n == 0` or `n > EAI_EKF_MAX_STATE`. |
| `eai_ekf_predict` | `x = F x`; `P = F P F^T + Q`. | `EAI_ERR_INVALID` if `ekf` is NULL or not initialised, or `F`/`Q` is NULL. |
| `eai_ekf_update` | Innovation `y = z - H x`; `S = H P H^T + R`; `K = P H^T S^-1`; `x = x + K y`; Joseph-form covariance `P = (I - K H) P (I - K H)^T + K R K^T`. | `EAI_ERR_INVALID` for NULL/uninitialised `ekf`, NULL `z`/`H`/`R`, or `m == 0` / `m > EAI_EKF_MAX_MEAS`. `EAI_ERR_RUNTIME` if `S` is singular (no pivot with magnitude above `1e-12f`); `x` and `P` are then left unchanged. |
| `eai_ekf_state` | Returns `x[i]`. | `0.0f` if `ekf` is NULL, not initialised, or `i >= n`. |
| `eai_ekf_variance` | Returns `P[i][i]`. | `0.0f` on the same conditions. |
| `eai_ekf_const_velocity_F` | Writes an `n x n` identity into `F`, then sets `F[i][n/2 + i] = dt_s` for `i < n/2`, so each position advances by its velocity times `dt_s`. `F` must hold `n * n` floats. | `EAI_ERR_INVALID` if `F` is NULL, `n == 0`, `n > EAI_EKF_MAX_STATE`, or `n` is odd. |

### Math and numerical notes

- `S` is inverted with Gauss-Jordan elimination with partial pivoting
  (`mat_inv` in `ekf.c`); at `m <= 3` this is a direct O(m^3) solve. The
  singularity threshold is an absolute `1e-12f`, not scaled to the matrix.
- The Joseph form keeps `P` symmetric under rounding. `test_covariance_stays_symmetric`
  runs 5000 predict/update cycles on a 4-state filter and checks
  `|P[i][j] - P[j][i]| < 1e-6` and positive, finite variances.
- `predict` adds `Q` element-wise and does not check that `Q`, `R` or `P` are
  symmetric or positive semi-definite; that is the caller's responsibility.
- Bounds: all buffers passed in are read as exactly `n*n` (`F`, `Q`), `m`
  (`z`), `m*n` (`H`) and `m*m` (`R`) floats. There is no length parameter, so
  undersized arrays are undefined behaviour.

### Memory, timing, threading

All working matrices are stack-local in each call (the source comment estimates
about 460 bytes worst case at `N_MAX = 6`); there are no statics, no recursion
and no heap use. Each call has a bounded cost of a few `n^3` multiply-adds.
Distinct `eai_ekf_t` instances can be used from different tasks without a lock;
a single instance has no internal locking and must be serialised by the caller.

### Example

From `tests/test_ekf.c` (`test_recovers_unobserved_velocity`): a 2-state
`[position, velocity]` filter observes position only and recovers velocity.

```c
#include "eai_fw/ekf.h"

eai_ekf_t ekf;
eai_ekf_init(&ekf, 2, 500.0f);

float F[4];
eai_ekf_const_velocity_F(F, 2, 0.1f);            /* dt = 0.1 s */

const float Q[4] = { 1e-4f, 0.0f, 0.0f, 1e-4f };
const float H[2] = { 1.0f, 0.0f };               /* observe position */
const float R[1] = { 0.25f };

for (uint32_t k = 1; k <= 200u; k++) {
    const float z[1] = { 0.2f * (float)k };      /* position measurement */
    eai_ekf_predict(&ekf, F, Q);
    if (eai_ekf_update(&ekf, z, 1, H, R) != EAI_OK) break;
}
float pos = eai_ekf_state(&ekf, 0);
float vel = eai_ekf_state(&ekf, 1);              /* approx. 2.0 */
```

---

## Sensor fusion (`sensor_fusion.h`)

### Concepts

An `eai_fw_sensor_fusion_t` engine holds up to `EAI_FUSION_MAX_GROUPS` (8)
named **groups**. Each group has one algorithm and up to
`EAI_FUSION_MAX_SOURCES` (8) named **sources**. You push readings with
`eai_fw_fusion_update_source()`, call `eai_fw_fusion_fuse()` to compute the
group's `fused_value` and `confidence`, then read them with
`eai_fw_fusion_get()`. Groups and sources are looked up by exact name with
`strcmp`, linearly. Names are copied into 64-byte buffers
(`EAI_FUSION_NAME_MAX`), truncated to 63 characters.

### Types

```c
typedef enum {
    EAI_FUSION_WEIGHTED_AVG, EAI_FUSION_KALMAN,
    EAI_FUSION_VOTE_MAJORITY, EAI_FUSION_VOTE_UNANIMOUS,
    EAI_FUSION_MAX_VALUE, EAI_FUSION_MIN_VALUE,
} eai_fusion_algorithm_t;

typedef enum {
    EAI_FUSION_SRC_OK, EAI_FUSION_SRC_STALE,
    EAI_FUSION_SRC_FAILED, EAI_FUSION_SRC_EXCLUDED,
} eai_fusion_src_status_t;
```

- `eai_fusion_source_t`: `name`, `last_value`, `weight`, `last_update_ts`
  (ms), `stale_timeout_ms`, `status`, `active`.
- `eai_kalman_state_t`: `estimate`, `error_covariance`, `process_noise`,
  `measurement_noise`, `kalman_gain` (used only by `EAI_FUSION_KALMAN`).
- `eai_fusion_group_t`: `name`, `algorithm`, `sources[8]`, `source_count`,
  `kalman`, `fused_value`, `confidence`, `last_fused_ts`, `active`.
- `eai_fw_sensor_fusion_t`: `groups[8]`, `group_count`.

The code only ever sets source status to `OK` or `STALE`. `FAILED` and
`EXCLUDED` exist in the enum and in `report()` output, but nothing sets them;
to take a source out of fusion you must write `status` or `active` in the struct
yourself. There are no setters for the Kalman noise parameters either; write
`group.kalman.*` directly after `create_group()` if the defaults do not fit.

### Functions

```c
eai_status_t eai_fw_fusion_init(eai_fw_sensor_fusion_t *sf);
eai_status_t eai_fw_fusion_create_group(eai_fw_sensor_fusion_t *sf, const char *name,
                                         eai_fusion_algorithm_t algo);
eai_status_t eai_fw_fusion_add_source(eai_fw_sensor_fusion_t *sf, const char *group,
                                       const char *source_name, float weight);
eai_status_t eai_fw_fusion_update_source(eai_fw_sensor_fusion_t *sf, const char *group,
                                          const char *source_name, float value);
eai_status_t eai_fw_fusion_fuse(eai_fw_sensor_fusion_t *sf, const char *group);
eai_status_t eai_fw_fusion_get(const eai_fw_sensor_fusion_t *sf, const char *group,
                                float *value, float *confidence);
eai_status_t eai_fw_fusion_set_stale_timeout(eai_fw_sensor_fusion_t *sf, const char *group,
                                              const char *source_name, uint32_t timeout_ms);
int          eai_fw_fusion_active_sources(const eai_fw_sensor_fusion_t *sf, const char *group);
void         eai_fw_fusion_report(const eai_fw_sensor_fusion_t *sf);
```

| Function | Behaviour | Errors / return |
|---|---|---|
| `init` | Zeroes the engine. | `EAI_ERR_INVALID` if `sf` is NULL. |
| `create_group` | Adds a group with Kalman defaults `error_covariance = 1.0`, `process_noise = 0.01`, `measurement_noise = 0.1`, `estimate = 0`. | `EAI_ERR_INVALID` for NULL args or a duplicate name; `EAI_ERR_NOMEM` when 8 groups exist. |
| `add_source` | Adds a source with `weight` (values `<= 0` become `1.0`), `stale_timeout_ms = 5000`, status `OK`, `active = true`, `last_value = 0`, `last_update_ts = 0`. Duplicate source names are not rejected; lookups find the first. | `EAI_ERR_INVALID` for NULL args; `EAI_ERR_NOT_FOUND` for unknown group; `EAI_ERR_NOMEM` when 8 sources exist. |
| `update_source` | Stores `value`, timestamps it, and resets status to `OK` (this is how a stale source recovers). | `EAI_ERR_INVALID`, `EAI_ERR_NOT_FOUND` (group or source). |
| `fuse` | Marks stale sources, counts usable ones, runs the group's algorithm, sets `fused_value`, `confidence = usable / source_count`, `last_fused_ts`. | `EAI_ERR_INVALID`; `EAI_ERR_NOT_FOUND` for unknown group **or** when no source is usable (then `confidence = 0` and `fused_value` is left unchanged). |
| `get` | Copies `fused_value` and `confidence` from the last `fuse()`; either out-pointer may be NULL. Does not fuse. | `EAI_ERR_INVALID`, `EAI_ERR_NOT_FOUND`. |
| `set_stale_timeout` | Sets one source's timeout; `0` disables staleness for it. | `EAI_ERR_INVALID`, `EAI_ERR_NOT_FOUND`. |
| `active_sources` | Number of usable sources (see below). Does not run the stale check. | `0` for NULL args or unknown group. |
| `report` | Prints every group and source to `stdout`. | none |

### Usable sources and staleness

A source takes part in fusion only if `active`, `status == EAI_FUSION_SRC_OK`
and `last_update_ts > 0`, so a source that has never reported is ignored rather
than contributing its initial `0.0f` (`test_weighted_avg_ignores_unreported_source`,
`test_min_value_ignores_unreported_source`). At the start of each `fuse()`, a
source whose last update is older than its `stale_timeout_ms` becomes `STALE`.

Timestamps come from `time(NULL) * 1000`, so the clock has **one-second
resolution** even though values are in milliseconds. Timeouts below 1000 ms
behave as "stale after the wall-clock second changes", and wall-clock jumps
affect staleness.

### Algorithms

Let the usable sources have values `v_i` and weights `w_i`.

| Algorithm | Result |
|---|---|
| `EAI_FUSION_WEIGHTED_AVG` | `sum(w_i * v_i) / sum(w_i)`. |
| `EAI_FUSION_KALMAN` | Scalar filter, persisted in `group.kalman`. For **each** usable source in order: `p = error_covariance + process_noise`; `K = p / (p + measurement_noise)`; `estimate += K * (v_i - estimate)`; `error_covariance = (1 - K) * p`. Result is `estimate`. Every source counts as an independent measurement with the same `measurement_noise`; weights are ignored. Calling `fuse()` again without new readings feeds the same values in again. |
| `EAI_FUSION_VOTE_MAJORITY` | Sorts the values and returns the element at index `count / 2` (the median for odd counts, the upper middle for even counts). No actual vote or tolerance is applied. |
| `EAI_FUSION_VOTE_UNANIMOUS` | As above, but if `max - min > 0.1 * |(min + max) / 2|` the result is `0.0f`. `fuse()` still returns `EAI_OK` and confidence is not reduced, so disagreement is indistinguishable from a true reading of 0. Around zero, any spread at all fails the check. |
| `EAI_FUSION_MAX_VALUE` | Largest value. |
| `EAI_FUSION_MIN_VALUE` | Smallest value. |

`EAI_FUSION_KALMAN` is a one-dimensional filter; for state that is not measured
directly (velocity from positions, multi-axis tracking) use `ekf.h` above.

### Bounds, ownership, threading

Everything lives inside the caller-owned `eai_fw_sensor_fusion_t` (about 8
groups x 8 sources of fixed-size records). Names are copied. There is no
locking; concurrent use of one engine is not thread-safe as observed. Log
module tag: `fusion`.

### Example

From `tests/test_sensor_fusion.c`.

```c
#include "eai_fw/sensor_fusion.h"

eai_fw_sensor_fusion_t sf;
float value = 0.0f, confidence = 0.0f;

eai_fw_fusion_init(&sf);
eai_fw_fusion_create_group(&sf, "temp", EAI_FUSION_WEIGHTED_AVG);
eai_fw_fusion_add_source(&sf, "temp", "a", 1.0f);
eai_fw_fusion_add_source(&sf, "temp", "b", 1.0f);
eai_fw_fusion_update_source(&sf, "temp", "a", 20.0f);

if (eai_fw_fusion_fuse(&sf, "temp") == EAI_OK) {
    eai_fw_fusion_get(&sf, "temp", &value, &confidence);
    /* value == 20.0 (b never reported), confidence == 0.5 */
}
```

## Limitations

- `ekf.h` is a linear Kalman filter with fixed maximum sizes (n <= 6, m <= 3);
  no Jacobian helpers, no nonlinear prediction, no outlier gating.
- `eai_fw/ekf.h` is not included by `eai_fw/eai_framework.h`.
- Sensor fusion has a 1 s clock resolution, no API to mark a source failed or
  excluded, no Kalman tuning API, and the "vote" modes are median selection.
- Group or source names of 64 characters or more are stored truncated, but
  lookups compare against the full name, so such a name cannot be found again
  after it is added.
