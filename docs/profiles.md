# Deployment Profiles

A deployment profile is a named preset for the eAI runtime configuration
(`eai_config_t`): which variant to run (EAI-Min or EAI-Framework), the
operating mode, the runtime providers, tools and connectors, and a few policy
flags. The repository ships six profiles. Each exists in **two independent
forms**: a YAML file under `profiles/<name>/profile.yaml`, read at run time by
`eai_config_load_file()`, and a compiled-in table in `common/src/config.c`,
selected by name with `eai_config_load_profile()`. The two forms are not
generated from each other and do not agree on every field (see
[Differences between the YAML files and the built-in presets](#differences-between-the-yaml-files-and-the-built-in-presets)).
**Profiles are not a build-time feature**: CMake does not read
`profile.yaml`, and there is no `EAI_PROFILE` option in any `CMakeLists.txt`.

## Source files

- `profiles/*/profile.yaml`: the six profile files
- `common/include/eai/config.h`: `eai_config_t` and the loader API
- `common/src/config.c`: the YAML subset parser (`eai_config_load_file`) and the built-in preset table (`find_profile_spec`)
- `common/src/adaptive.c`: `eai_adaptive_config_defaults()`, the adaptive defaults every config starts with
- `cli/src/main.c`: the `eai profile`, `eai config` and `eai run --profile/--config` commands
- `tests/test_cli_run_options.cmake`, `tests/test_config.c`, `tests/test_common.c`: tests that load profiles

## EAI_PROFILE and CMake

The nightly and weekly workflows build each profile with
`cmake -B build -DEAI_PROFILE=<name>` (`.github/workflows/nightly.yml:43`,
`.github/workflows/weekly.yml:43`). **No CMake file reads `EAI_PROFILE`.** A
search of every `CMakeLists.txt` and `*.cmake` file finds no reference to it,
and configuring with it set makes CMake print:

```
CMake Warning (unused-cli):
  Manually-specified variables were not used by the project:

    EAI_PROFILE
```

(Verified: configured with `-DEAI_PROFILE=smart-camera` on this checkout.)
So `-DEAI_PROFILE=...` changes nothing. Each "Profile (...)" job in those
workflows builds the same default configuration, and `bci-assistive` is not in
their matrix anyway.

To select a profile, do it at run time, through the CLI or the C API described
below. To change what is compiled, use the real build options
(`EAI_BUILD_MIN`, `EAI_BUILD_FRAMEWORK`, `EAI_BUILD_BCI`, `EAI_BUILD_ACCEL`,
`EAI_BUILD_FORMATS`, `EAI_PLATFORM_*` in the top-level `CMakeLists.txt`).

## How profiles are consumed at run time

### From the CLI

| Command | What it does |
|---|---|
| `eai profile <name>` | `eai_config_load_profile()` with the built-in preset, then `eai_config_dump()`. Unknown name: prints `Error: unknown profile '<name>'` and exits 1. |
| `eai config <file>` | `eai_config_load_file()` on a YAML file, then `eai_config_dump()`. |
| `eai run --profile <name>` | Loads a built-in preset, then runs the agent. |
| `eai run --config <file>` | Layers a YAML file onto the config, then runs the agent. |

For `eai run`, every `--profile` is applied first, in argv order, and every
`--config` file is layered on afterwards, whatever order the flags were given
in. A profile that does not load or a file that does not open stops the run
with exit code 1 before the agent starts (`tests/test_cli_run_options.cmake`).
Because `eai_config_load_profile()` resets the config before applying a
preset, a later `--profile` replaces an earlier one entirely.

```sh
eai profile industrial-gateway
eai config profiles/industrial-gateway/profile.yaml
eai run --profile mobile-edge --config profiles/smart-camera/profile.yaml
```

The last line runs with the mobile-edge preset and then applies the
smart-camera file on top, so `variant` ends up `framework` (the test asserts
`Mode: EAI-Framework`).

### From C

```c
#include "eai/config.h"

eai_config_t cfg;
eai_config_init(&cfg);                                   /* defaults */
eai_status_t st = eai_config_load_profile(&cfg, "smart-camera");
if (st == EAI_OK)
    st = eai_config_load_file(&cfg, "profiles/smart-camera/profile.yaml");
if (st == EAI_OK)
    eai_config_dump(&cfg);
eai_config_free(&cfg);                                   /* always */
```

| Function | Returns |
|---|---|
| `eai_status_t eai_config_init(eai_config_t *cfg);` | `EAI_ERR_INVALID` for NULL. Zeroes `cfg` and sets `EAI_VARIANT_MIN`, `EAI_MODE_LOCAL`, `cloud_fallback = false`, `observability = false` and the adaptive defaults. |
| `eai_status_t eai_config_load_profile(eai_config_t *cfg, const char *profile_name);` | `EAI_ERR_NOT_FOUND` for an unknown name (cfg untouched), `EAI_ERR_INVALID` for NULL arguments, `EAI_ERR_NOMEM` on allocation failure (cfg freed to empty). |
| `eai_status_t eai_config_load_file(eai_config_t *cfg, const char *path);` | `EAI_ERR_IO` if the file cannot be opened, `EAI_ERR_INVALID` for NULL arguments, `EAI_ERR_NOMEM` on allocation failure (cfg may be partly filled). |
| `void eai_config_dump(const eai_config_t *cfg);` | Prints variant, mode, observability, cloud_fallback, tools, connectors and adaptive fields. It does **not** print runtime providers. |
| `void eai_config_free(eai_config_t *cfg);` | Frees the strdup'd tool, connector and provider strings. |

The full config API is declared in `common/include/eai/config.h`.

## profile.yaml schema

The files use two layouts. The four original profiles (smart-camera,
industrial-gateway, robot-controller, mobile-edge) put everything under a
top-level `ai:` key. `adaptive-edge` and `bci-assistive` use top-level keys.
The loader does not care which layout is used (see the next section), so both
work.

### Keys the loader reads

`eai_config_load_file()` is a line-oriented scanner, not a YAML parser. It
strips leading whitespace from every line, ignores `#` comment lines, and
matches each line against these patterns:

| Line pattern | Effect on `eai_config_t` | Accepted values |
|---|---|---|
| `variant: <v>` | `variant` | `min` → `EAI_VARIANT_MIN`, `framework` → `EAI_VARIANT_FRAMEWORK`; anything else is ignored |
| `mode: <m>` | `mode` | `local`, `cloud`, `hybrid`; `local-first` is mapped to `EAI_MODE_LOCAL`; anything else is ignored |
| `provider: <p>` | `runtime_single.provider` (replaces the previous value) | any token |
| `providers:` or `runtimes:` followed by `- item` lines | appended to `runtime_multi.providers` (max `EAI_CONFIG_MAX_PROVIDERS` = 8) | any token |
| `tools:` followed by `- item` lines | appended to `tools` (max `EAI_CONFIG_MAX_TOOLS` = 32) | any token |
| `connectors:` followed by `- item` lines | appended to `connectors` (max `EAI_CONFIG_MAX_CONNECTORS` = 16) | any token |
| `cloud_fallback: <b>` | `policy.cloud_fallback` | `true` sets it; any other token clears it |
| `observability: <b>` | `observability` | `true` sets it; any other token clears it |
| `adaptive.enabled: <b>` | `adaptive.enable_learning` and `adaptive.enable_preferences` | `true` / other |
| `adaptive.learning_rate: <f>` | `adaptive.learning_rate` | parsed with `atof` |
| `adaptive.lora_rank: <n>` | `adaptive.lora_rank` | parsed with `atoi` |
| `adaptive.preference_decay_days: <f>` | `adaptive.preference_decay_days` | `atof` |
| `adaptive.max_training_memory_mb: <n>` | `adaptive.max_training_memory_mb` | `atoi` |
| `adaptive.train_during_idle: <b>` | `adaptive.train_during_idle` | `true` / other |

Behaviour that follows from this design:

- **Nesting is ignored.** Indentation is stripped, so `ai: / variant:` and a
  top-level `variant:` are the same thing, and `runtime: / variant: min`
  (bci-assistive) is read as `variant`.
- **The `adaptive.*` keys must be written as dotted keys on one line.** A
  nested block such as adaptive-edge's `adaptive:` / `  enabled: true` is
  **not** read; its values are ignored. adaptive-edge still ends up with those
  values because `eai_config_init()` already sets the same numbers (learning
  on, rate 0.0001, rank 8, 30 days, 512 MB, idle training on).
- A list belongs to the most recent `tools:`, `connectors:`, `providers:` or
  `runtimes:` line with nothing after the colon. Any other `key:` line ends
  the list. `- item` lines under any other key are ignored
  (e.g. bci-assistive's `architecture:` and `peripherals:`).
- Lists are **appended** to whatever the config already holds. Loading the
  same file twice duplicates the entries. Entries beyond the list capacity
  are dropped with a log warning.
- Only the first whitespace-delimited token after `key:` is used, up to 255
  characters. Lines longer than 511 characters are split by `fgets`.
- A key whose value is a nested block (e.g. bci-assistive's
  `observability:` followed by `metrics: true`) does not match the
  `key: <value>` pattern and leaves the field unchanged.

### Keys present in the files but not read

These keys document intent for humans. Nothing in the C code reads them:
`name`, `description`, `target_hardware`, `hardware.*` (accelerator, camera,
gpio, can_bus, battery, ...), `policy.max_inference_ms`,
`policy.max_memory_mb`, `policy.external_tools`, `policy.on_device_only`,
`policy.allow_on_device_learning`, `policy.allow_adapter_updates`,
`policy.user_data_retention_days`, `max_training_steps_per_cycle`,
`constraints.*`, everything under `bci:`, `performance:` and
`observability:` sub-keys (`metrics`, `tracing`, `log_level`).

## The six profiles

Values below are what each `profile.yaml` file says, and what
`eai config profiles/<name>/profile.yaml` actually loads (Verified on this
checkout with the built CLI).

| Profile | Variant | Mode | Providers | Tools | Connectors | cloud_fallback | observability |
|---|---|---|---|---|---|---|---|
| `smart-camera` | framework | local | onnxruntime | device.read_sensor, http.get | none | false | true |
| `industrial-gateway` | framework | local (`local-first` in file) | onnxruntime, llama.cpp | mqtt.publish, device.read_sensor, http.get | mqtt, opcua, modbus | false | true |
| `robot-controller` | framework | local | onnxruntime, tflite | device.read_sensor, mqtt.publish | can, mqtt | false | true |
| `mobile-edge` | min | hybrid | llama.cpp (single `provider:`) | http.get, device.read_sensor | none | true | false |
| `adaptive-edge` | framework | hybrid | llama.cpp (`runtimes:`) | device.read_sensor, http.get, mqtt.publish, preference.set, preference.get, feedback.record, model.status | mqtt | true | true |
| `bci-assistive` | min | local | none | none | none | false | false (file has a nested block) |

Descriptive keys, not read by the loader:

| Profile | Stated target | Notable unread keys |
|---|---|---|
| `smart-camera` | Smart cameras, video analytics | `hardware.accelerator: npu`, `max_inference_ms: 100`, `max_memory_mb: 1024` |
| `industrial-gateway` | Factory automation, industrial IoT | `hardware.accelerator: cpu`, `can_bus`, `ethernet`, `max_inference_ms: 30000`, `max_memory_mb: 2048`; the description notes OPC-UA is Experimental (TCP HEL/ACK only; Read/Write return `EAI_ERR_UNSUPPORTED`) |
| `robot-controller` | Robotics, motion control | `hardware.accelerator: gpu`, `imu`, `max_inference_ms: 50`, `max_memory_mb: 1024` |
| `mobile-edge` | Handheld and field devices | `battery`, `wifi`, `bluetooth`, `max_inference_ms: 5000`, `max_memory_mb: 512` |
| `adaptive-edge` | RPi4 (8GB), Jetson Nano, x86 edge | nested `adaptive:` block, `policy.allow_on_device_learning`, `constraints.max_ram_mb: 8192` |
| `bci-assistive` | BCI assistive devices | `bci.max_channels: 8`, `sample_rate_hz: 250`, filter band 1-50 Hz with 50 Hz notch, `decoder: threshold`, `performance.max_decode_latency_ms: 50` |

The `bci:` block in bci-assistive does not configure the BCI module. BCI
channel count and ring size are compile-time macros (`EAI_BCI_MAX_CHANNELS`,
`EAI_BCI_RING_SIZE` in `bci/include/eai_bci/types.h`, defaults 8 and 256).

## Differences between the YAML files and the built-in presets

`eai_config_load_profile()` uses the table in `common/src/config.c`, not the
YAML files. Variant, mode, providers, tools and connectors match the files.
These fields do not:

| Profile | Field | `eai profile <name>` (built-in) | `eai config profiles/<name>/profile.yaml` |
|---|---|---|---|
| `mobile-edge` | cloud_fallback | false | true |
| `adaptive-edge` | cloud_fallback | false | true |
| `bci-assistive` | observability | true | false |

The built-in presets never set `cloud_fallback`, so it is always `false` after
`eai_config_load_profile()`. (Verified by running both commands.) If those
fields matter, load the YAML file, or load the preset and then the file.

## Adding a profile

1. Create `profiles/<name>/profile.yaml` using only the keys in
   [Keys the loader reads](#keys-the-loader-reads) for anything that must take
   effect. Write adaptive settings as dotted keys (`adaptive.lora_rank: 4`).
2. Check the result with `eai config profiles/<name>/profile.yaml`. Note that
   `eai_config_dump()` does not print providers.
3. If `eai profile <name>` / `eai run --profile <name>` should also accept it,
   add an entry to the `specs[]` table in `find_profile_spec()` in
   `common/src/config.c`. Nothing generates this entry from the YAML file, so
   keep the two in step by hand.

## Limitations

- No build-time profile selection. `EAI_PROFILE` is not a CMake option.
- The YAML loader handles only the subset above: no quoting, no flow lists
  (`tools: [a, b]` adds nothing, because a list starts only when nothing
  follows the colon), no multi-line
  values, no anchors.
- Settings that are only in the files (latency and memory budgets, hardware
  flags, BCI parameters) are not enforced anywhere.
- `connectors: []` is read as an empty list only because the `[]` token
  matches no pattern. It does not clear connectors loaded earlier.
- `tools/profile/eai_profile.c` (`eai profiler`) is an unrelated
  performance profiler and does not read deployment profiles.
