# EAI-Min power manager and compression advisor (`eai_min/power.h`, `eai_min/compression.h`)

These two EAI-Min modules contain advice logic only. They do not touch hardware or model files. The **power manager** (`eai_min_power_t`) takes a battery percentage, a power source and a CPU temperature *that the caller supplies*, works out a power state (FULL, ECO, LOW, CRITICAL), and from that state suggests a token limit, a sampling temperature and an inference budget. Nothing in EAI-Min applies these suggestions automatically: the caller has to read them and act on them. The **compression advisor** (`eai_min_compression_t`) estimates which quantisation level fits a model with a given parameter count into the available RAM, using fixed lookup tables of size, quality and speed ratios. It performs no quantisation, pruning or distillation. Neither module allocates memory or uses locking, so both are not thread-safe as observed.

## Source files

- `min/include/eai_min/power.h`, `min/src/power.c`
- `min/include/eai_min/compression.h`, `min/src/compression.c`
- Tests: none in `tests/` call any `eai_min_power_*` or `eai_min_compress_*` function (repo-wide search).

---

## Power manager

### Types

```c
typedef enum {
    EAI_POWER_FULL,
    EAI_POWER_ECO,
    EAI_POWER_LOW,
    EAI_POWER_CRITICAL,
} eai_power_state_t;

typedef enum {
    EAI_POWER_AC,
    EAI_POWER_BATTERY,
    EAI_POWER_SOLAR,
    EAI_POWER_UNKNOWN_SRC,
} eai_power_source_t;

typedef struct {
    float thermal_limit_c;
    float eco_threshold_pct;
    float low_threshold_pct;
    float critical_threshold_pct;
    bool  auto_throttle;
} eai_power_config_t;

typedef struct {
    eai_power_state_t  state;
    eai_power_source_t source;
    eai_power_config_t config;
    float              battery_pct;
    float              cpu_temp_c;
    uint32_t           max_tokens_override;
    float              temperature_override;
    uint32_t           inference_budget_remaining;
    uint64_t           last_check_ts;
    bool               throttled;
    bool               initialized;
} eai_min_power_t;
```

`last_check_ts` is never written by `power.c` and stays 0.

### Functions

```c
eai_status_t      eai_min_power_init(eai_min_power_t *pwr, const eai_power_config_t *cfg);
eai_status_t      eai_min_power_update(eai_min_power_t *pwr);
eai_power_state_t eai_min_power_state(const eai_min_power_t *pwr);
eai_status_t      eai_min_power_set_battery(eai_min_power_t *pwr, float pct,
                                             eai_power_source_t source);
uint32_t          eai_min_power_max_tokens(const eai_min_power_t *pwr);
float             eai_min_power_temperature(const eai_min_power_t *pwr);
bool              eai_min_power_should_infer(const eai_min_power_t *pwr);
eai_status_t      eai_min_power_set_cpu_temp(eai_min_power_t *pwr, float temp_c);
void              eai_min_power_report(const eai_min_power_t *pwr);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_min_power_init` | Zeroes `*pwr` and copies `*cfg`, or uses the defaults below if `cfg` is NULL. Starting values: state FULL, source `EAI_POWER_UNKNOWN_SRC`, battery 100, CPU temperature 40.0, `max_tokens_override` 256, `temperature_override` 0.7, budget `UINT32_MAX`, `initialized = true`. It does **not** call `update`. The config is not validated. | `EAI_ERR_INVALID` if `pwr` is NULL, otherwise `EAI_OK` |
| `eai_min_power_update` | Works out the state and suggestions from the current fields (rules below). Logs state changes at INFO level, and logs a WARN on *every* call while thermally throttled. | `EAI_ERR_INVALID` if `pwr` is NULL or not initialized, otherwise `EAI_OK` |
| `eai_min_power_set_battery` | Clamps `pct` to [0, 100], stores it and `source`, then calls `update`. | `EAI_ERR_INVALID` if `pwr` is NULL. Otherwise the result of `update`: if `pwr` was never initialized, the fields are still written and `EAI_ERR_INVALID` is returned. |
| `eai_min_power_set_cpu_temp` | Stores `temp_c` (no clamping), then calls `update`. | Same as `set_battery` |
| `eai_min_power_state` | Current state. | `pwr->state`, or `EAI_POWER_CRITICAL` if `pwr` is NULL |
| `eai_min_power_max_tokens` | Suggested token limit. | `max_tokens_override`, or 32 if `pwr` is NULL |
| `eai_min_power_temperature` | Suggested sampling temperature. | `temperature_override`, or 0.1 if `pwr` is NULL |
| `eai_min_power_should_infer` | False if `pwr` is NULL or not initialized. Also false if the state is CRITICAL **and** `inference_budget_remaining == 0`. Otherwise true. | `bool` |
| `eai_min_power_report` | Prints state, source, battery, temperature, token limit, sampling temperature and budget to stdout with `printf`. No-op on NULL. | none |

Default config (`cfg == NULL`): `thermal_limit_c = 80.0`, `eco_threshold_pct = 50.0`, `low_threshold_pct = 20.0`, `critical_threshold_pct = 5.0`, `auto_throttle = true`.

### State rules (`eai_min_power_update`)

1. Battery-based state:
   - `source == EAI_POWER_AC` gives FULL, whatever the battery level.
   - Otherwise (BATTERY, SOLAR or UNKNOWN are all treated the same): `battery_pct <= critical` gives CRITICAL, else `<= low` gives LOW, else `<= eco` gives ECO, else FULL. The comparisons are inclusive (`<=`).
2. Thermal override: if `auto_throttle` is set and `cpu_temp_c >= thermal_limit_c`, a state of FULL or ECO is raised to LOW (LOW and CRITICAL stay as they are) and `throttled = true`. Otherwise `throttled = false`. This also applies when on AC power.
3. The suggestions are set from the final state:

| State | `max_tokens_override` | `temperature_override` | `inference_budget_remaining` |
|---|---|---|---|
| FULL | 256 | 0.7 | `UINT32_MAX` |
| ECO | 128 | 0.5 | 1000 |
| LOW | 64 | 0.3 | 100 |
| CRITICAL | 32 | 0.1 | 10 |

Note that `init` does not run these rules. Until the first `update`/`set_*` call, the state is FULL whatever the battery or temperature values are.

### The inference budget is never used up

No function in EAI-Min decrements `inference_budget_remaining`, and every `update` resets it from the table above. In CRITICAL state it is 10, so `eai_min_power_should_infer()` returns true for any initialized manager unless the caller sets `pwr->inference_budget_remaining = 0` itself. If you want a real budget, decrement the field yourself after each inference, and do not call `update` in between, since that resets it.

### Applying the suggestions

The suggestions are not connected to the runtime. `eai_min_runtime_t` has `max_tokens`/`temperature` fields, but the runtime backends do not read them (see `min/src/runtime.c`). The router and agent do not read the power manager either. Use the values in your own generation code, or use them to decide whether to call inference at all.

### Example

```c
#include "eai_min/power.h"
#include <stdio.h>

void power_demo(float battery_pct, float soc_temp_c)   /* values from your platform */
{
    eai_min_power_t pwr;
    eai_min_power_init(&pwr, NULL);                    /* default thresholds */
    eai_min_power_set_battery(&pwr, battery_pct, EAI_POWER_BATTERY);
    eai_min_power_set_cpu_temp(&pwr, soc_temp_c);

    if (eai_min_power_should_infer(&pwr)) {
        printf("state=%d max_tokens=%u temp=%.2f\n",
               (int)eai_min_power_state(&pwr),
               eai_min_power_max_tokens(&pwr),
               eai_min_power_temperature(&pwr));
    }
}
```

With `battery_pct = 15` and `soc_temp_c = 60`, the state is LOW, `max_tokens` is 64 and the temperature is 0.30.

---

## Compression advisor

### Types

```c
typedef enum {
    EAI_COMPRESS_NONE,
    EAI_COMPRESS_QUANTIZE,
    EAI_COMPRESS_PRUNE,
    EAI_COMPRESS_DISTILL,
} eai_compression_method_t;

typedef enum {
    EAI_QUANT_LEVEL_F32   = 0,
    EAI_QUANT_LEVEL_F16   = 1,
    EAI_QUANT_LEVEL_Q8_0  = 2,
    EAI_QUANT_LEVEL_Q5_1  = 3,
    EAI_QUANT_LEVEL_Q5_0  = 4,
    EAI_QUANT_LEVEL_Q4_1  = 5,
    EAI_QUANT_LEVEL_Q4_0  = 6,
    EAI_QUANT_LEVEL_Q3_K  = 7,
    EAI_QUANT_LEVEL_Q2_K  = 8,
    EAI_QUANT_LEVEL_IQ2   = 9,
} eai_quant_level_t;

typedef struct {
    float size_ratio;
    float speed_ratio;
    float quality_ratio;
} eai_compression_stats_t;

typedef struct {
    uint32_t            available_ram_mb;
    uint32_t            available_storage_mb;
    uint32_t            original_size_mb;
    uint32_t            param_count_m;
    eai_quant_level_t   recommended_quant;
    float               pruning_threshold;
    eai_compression_stats_t stats;
} eai_min_compression_t;
```

`eai_compression_method_t` is declared but not used by any function.

### Lookup tables

All estimates come from three fixed tables in `compression.c`, indexed by `eai_quant_level_t`. These are rough heuristic numbers, not measurements of any model:

| Level | Size ratio vs F32 | Quality ratio | Speed-up vs F32 |
|---|---|---|---|
| F32 | 1.000 | 1.000 | 1.0x |
| F16 | 0.500 | 0.998 | 1.5x |
| Q8_0 | 0.250 | 0.985 | 2.5x |
| Q5_1 | 0.200 | 0.960 | 3.0x |
| Q5_0 | 0.188 | 0.950 | 3.2x |
| Q4_1 | 0.163 | 0.930 | 3.8x |
| Q4_0 | 0.150 | 0.920 | 4.0x |
| Q3_K | 0.125 | 0.880 | 4.5x |
| Q2_K | 0.100 | 0.830 | 5.0x |
| IQ2 | 0.080 | 0.780 | 5.5x |

The F32 size is always taken as `param_count_m * 4` MB (4 bytes per parameter).

### Functions

```c
eai_status_t eai_min_compress_init(eai_min_compression_t *comp);
eai_quant_level_t eai_min_compress_recommend_quant(uint32_t available_ram_mb,
                                                    uint32_t param_count_m);
uint32_t     eai_min_compress_estimate_size(uint32_t param_count_m, eai_quant_level_t quant);
float        eai_min_compress_estimate_quality(eai_quant_level_t quant);
float        eai_min_compress_estimate_speedup(eai_quant_level_t quant);
float        eai_min_compress_pruning_threshold(uint32_t available_ram_mb,
                                                 uint32_t model_ram_mb);
eai_status_t eai_min_compress_analyze(eai_min_compression_t *comp,
                                       uint32_t param_count_m,
                                       uint32_t available_ram_mb,
                                       uint32_t available_storage_mb);
void         eai_min_compress_report(const eai_min_compression_t *comp);
const char  *eai_quant_level_str(eai_quant_level_t level);
```

| Function | Behaviour |
|---|---|
| `eai_min_compress_init` | Zeroes the struct and sets `recommended_quant = EAI_QUANT_LEVEL_Q4_0`, `pruning_threshold = 0`. Returns `EAI_ERR_INVALID` if NULL, otherwise `EAI_OK`. |
| `eai_min_compress_recommend_quant` | Walks the levels from F32 to IQ2 and returns the **first** (least compressed) level where `est + est/5 <= available_ram_mb`, with `est = (uint32_t)(param_count_m * 4 * size_ratio)` (integer arithmetic adds about 20% overhead). If none fits, it logs a warning and returns `EAI_QUANT_LEVEL_IQ2` anyway. |
| `eai_min_compress_estimate_size` | `(uint32_t)(param_count_m * 4 * size_ratio)` in MB, with no overhead added. A `quant` above IQ2 is treated as Q4_0. |
| `eai_min_compress_estimate_quality` | Quality ratio from the table. 0.0 for a `quant` above IQ2. |
| `eai_min_compress_estimate_speedup` | Speed-up from the table. 1.0 for a `quant` above IQ2. |
| `eai_min_compress_pruning_threshold` | 0.0 if `model_ram_mb == 0` or the model already fits (`available >= model`). Otherwise `min(0.9, 0.8 * (1 - available/model))`. |
| `eai_min_compress_analyze` | Stores the inputs, sets `original_size_mb = param_count_m * 4`, picks the level with `recommend_quant`, fills `stats` from the tables (with `size_ratio = estimate_size / original_size_mb`), and sets `pruning_threshold` from the *compressed* size without overhead. `available_storage_mb` is only stored and printed: it does not affect the result. Returns `EAI_ERR_INVALID` if `comp` is NULL, otherwise `EAI_OK`. |
| `eai_min_compress_report` | Prints the analysis to stdout. No-op on NULL. |
| `eai_quant_level_str` | `"F32"`, `"F16"`, `"Q8_0"`, ... `"IQ2"`, or `"UNKNOWN"`. Never NULL. |

Because `recommend_quant` already makes the estimated size plus 20% fit in RAM, `pruning_threshold` from `analyze` is non-zero only when even IQ2 does not fit.

Edge cases:
- `param_count_m == 0`: `analyze` divides 0 by 0, so `stats.size_ratio` is NaN (seen locally as `-nan`).
- `param_count_m * 4` is 32-bit arithmetic and wraps above 1,073,741,823 M parameters (not a practical concern).
- Out-of-range enum values are only checked against the upper bound (`> IQ2`).

### Example

```c
#include "eai_min/compression.h"
#include <stdio.h>

void compression_demo(void)
{
    eai_min_compression_t c;
    eai_min_compress_init(&c);
    eai_min_compress_analyze(&c, 7000 /* 7B params */, 4096 /* MB RAM */, 32000);
    printf("%s, about %u MB\n", eai_quant_level_str(c.recommended_quant),
           eai_min_compress_estimate_size(c.param_count_m, c.recommended_quant));
    /* Q3_K would need 3500 + 700 = 4200 MB > 4096, so the result is "Q2_K, about 2800 MB" */
}
```

## Limitations

- Both modules give advice only. No other EAI-Min module reads their output.
- Power: the caller has to supply battery level, source and temperature. Nothing is read from the platform. The budget is never decremented (see above). The source types other than AC are handled the same way. The thresholds are not checked for sensible order. While hot, every update logs a warning.
- Compression: the ratios are fixed estimates. KV-cache size, context length and activation memory are not modelled beyond the flat 20% overhead. No model file is read or changed.
- No tests in `tests/` cover either module.
