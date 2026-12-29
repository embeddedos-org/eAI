# Runtime Configuration

eAI's runtime configuration is held in an `eai_config_t` (declared in
`common/include/eai/config.h`, implemented in `common/src/config.c`). It can be
filled from built-in profile presets compiled into the library, from a
configuration file in a small YAML-like format, or both, layered in that order.
The `eai` CLI is currently the only consumer in the tree, and it reads only a
few of the fields. This page documents the file format, every recognised key,
defaults, limits and error codes, the separate model-manifest and BCI
configuration formats, what `build.yaml` is for, and the environment variables
that appear in the code.

## Source files

- `common/include/eai/config.h`, `common/src/config.c` — `eai_config_t` and its loader
- `common/include/eai/adaptive.h`, `common/src/adaptive.c` — `eai_adaptive_config_t` and `eai_adaptive_config_defaults()`
- `common/include/eai/types.h` — `eai_status_t`, `eai_variant_t`, `eai_mode_t`, `eai_log_level_t`
- `common/include/eai/manifest.h`, `common/src/manifest.c` — model manifest files
- `bci/include/eai_bci/config.h`, `bci/src/bci_config.c` — BCI pipeline config files
- `common/include/eai/log.h`, `common/src/log.c` — log level and output
- `cli/src/main.c` — `run`, `profile`, `config` commands
- `profiles/*/profile.yaml` — example profile files
- `tests/test_config.c`, `tests/test_cli_run_options.cmake`
- `build.yaml`

## The configuration structure

```c
#define EAI_CONFIG_MAX_TOOLS      32
#define EAI_CONFIG_MAX_CONNECTORS 16
#define EAI_CONFIG_MAX_PROVIDERS  8

typedef struct {
    eai_variant_t variant;
    eai_mode_t    mode;

    eai_runtime_config_single_t runtime_single;   /* const char *provider */
    eai_runtime_config_multi_t runtime_multi;     /* providers[8], provider_count */

    const char *tools[EAI_CONFIG_MAX_TOOLS];
    int         tool_count;

    const char *connectors[EAI_CONFIG_MAX_CONNECTORS];
    int         connector_count;

    eai_policy_config_t policy;                   /* bool cloud_fallback */
    bool observability;

    eai_adaptive_config_t adaptive;
} eai_config_t;
```

All strings in `provider`, `providers[]`, `tools[]` and `connectors[]` are heap
copies (`strdup`) owned by the config and released by `eai_config_free()`.

## API

```c
eai_status_t eai_config_init(eai_config_t *cfg);
eai_status_t eai_config_load_file(eai_config_t *cfg, const char *path);
eai_status_t eai_config_load_profile(eai_config_t *cfg, const char *profile_name);
void         eai_config_dump(const eai_config_t *cfg);
void         eai_config_free(eai_config_t *cfg);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_config_init` | Zeroes `cfg`, then sets the defaults below. Must be called before any other `eai_config_*` call. Does not free anything, so calling it on a populated config leaks its strings. | `EAI_OK`; `EAI_ERR_INVALID` for NULL |
| `eai_config_load_file` | Parses the file and layers its values onto `cfg`. Scalars present in the file overwrite; list items are appended to the existing lists; `provider:` replaces the single provider. | `EAI_OK`; `EAI_ERR_INVALID` for NULL arguments or list counts outside their bounds; `EAI_ERR_IO` if the file cannot be opened (also logs `cannot open config: <path>`); `EAI_ERR_NOMEM` if a string copy fails (the config may be partly filled; still call `eai_config_free`) |
| `eai_config_load_profile` | Looks the name up in the built-in table. If found, calls `eai_config_free` and `eai_config_init` on `cfg`, then fills the preset. Unknown names leave `cfg` untouched. | `EAI_OK`; `EAI_ERR_INVALID` for NULL or invalid counts; `EAI_ERR_NOT_FOUND` for an unknown name (logs `unknown profile: <name>`); `EAI_ERR_NOMEM` (config is freed back to empty) |
| `eai_config_dump` | Prints variant, mode, observability, cloud_fallback, tools, connectors and the adaptive fields to stdout. Does not print the providers or `max_training_steps_per_cycle`. | — |
| `eai_config_free` | Frees all owned strings and sets the list counts to 0. Safe on partly filled or already freed configs. Scalars keep their values. | — |

No locking is used; a config must not be loaded and read from different
threads at the same time.

## Defaults

Set by `eai_config_init()`:

| Field | Default |
|---|---|
| `variant` | `EAI_VARIANT_MIN` |
| `mode` | `EAI_MODE_LOCAL` |
| `runtime_single.provider` | `NULL` |
| `runtime_multi`, `tools`, `connectors` | empty |
| `policy.cloud_fallback` | `false` |
| `observability` | `false` |
| `adaptive.enable_learning` | `true` |
| `adaptive.enable_preferences` | `true` |
| `adaptive.learning_rate` | `0.0001` |
| `adaptive.lora_rank` | `8` |
| `adaptive.preference_decay_days` | `30.0` |
| `adaptive.max_training_memory_mb` | `512` |
| `adaptive.train_during_idle` | `true` |
| `adaptive.max_training_steps_per_cycle` | `100` |

The adaptive values come from `eai_adaptive_config_defaults()`
(`common/src/adaptive.c`). Note that learning and preferences are enabled by
default, for every profile and for an empty config.

## Configuration file format

`eai_config_load_file()` is a line scanner, not a YAML parser. Its rules,
from `common/src/config.c`:

- Lines are read with a 512-byte buffer; a longer line is processed as several
  pieces.
- Leading spaces and tabs are skipped. Indentation and nesting are therefore
  ignored: `variant: min` is recognised at any depth, under any parent key.
- Lines whose first non-blank character is `#`, and blank lines, are skipped.
- Values are read with `%255s`: the first whitespace-delimited token after the
  key, at most 255 characters. Quotes are not removed (`"x"` stays `"x"`), and
  anything after the first token (such as a trailing `# comment`) is dropped.
- Keys are matched literally and case-sensitively. Boolean keys are `true`
  only for the exact text `true`; anything else, including `True` or `yes`,
  means `false`.
- Unknown keys and unrecognised enum values are ignored without a message.
- Numeric values are converted with `atof`/`atoi` without range checks.

### Scalar keys

| Key | Accepted values | Sets |
|---|---|---|
| `variant:` | `min`, `framework` | `variant` (other values ignored) |
| `mode:` | `local`, `cloud`, `hybrid`, `local-first` (treated as `local`) | `mode` (other values ignored) |
| `provider:` | any token | `runtime_single.provider` (replaces any previous value) |
| `cloud_fallback:` | `true` / other | `policy.cloud_fallback` |
| `observability:` | `true` / other | `observability`. A bare `observability:` line with nested children has no value and leaves the field unchanged. |
| `adaptive.enabled:` | `true` / other | both `adaptive.enable_learning` and `adaptive.enable_preferences` |
| `adaptive.learning_rate:` | number | `adaptive.learning_rate` |
| `adaptive.lora_rank:` | integer | `adaptive.lora_rank` |
| `adaptive.preference_decay_days:` | number | `adaptive.preference_decay_days` |
| `adaptive.max_training_memory_mb:` | integer | `adaptive.max_training_memory_mb` |
| `adaptive.train_during_idle:` | `true` / other | `adaptive.train_during_idle` |

The adaptive keys must be written in dotted form on one line. A nested block
such as

```yaml
adaptive:
  enabled: false
  lora_rank: 4
```

is **not** recognised (the scanner sees keys named `enabled` and `lora_rank`),
and the defaults stay in place. There is no key for
`adaptive.max_training_steps_per_cycle`.

### List keys

A line consisting of `tools:`, `connectors:`, `providers:` or `runtimes:` with
nothing after the colon (a trailing `#` comment is allowed) opens a list. The
following `- item` lines are appended to:

| List key | Appends to | Capacity |
|---|---|---|
| `tools:` | `tools[]` | `EAI_CONFIG_MAX_TOOLS` (32) |
| `connectors:` | `connectors[]` | `EAI_CONFIG_MAX_CONNECTORS` (16) |
| `providers:` or `runtimes:` | `runtime_multi.providers[]` | `EAI_CONFIG_MAX_PROVIDERS` (8) |

Any other `key:` line closes the current list. `- item` lines that are not
inside one of these lists are ignored. Items beyond a list's capacity are
dropped with the warning `config list full (cap=N), ignoring '<item>'`, and
loading still returns `EAI_OK`. An inline list such as `connectors: []` does not
open a list and adds nothing. Only the first token of an item is kept, so
`- name: x` would add `name:`.

Because list items are appended, loading the same file twice, or applying a
profile and then a file that names the same tools, produces duplicate entries.

### Example file

```yaml
# site.yaml
variant: framework
mode: hybrid
runtime:
  providers:
    - onnxruntime
    - llama.cpp
tools:
  - device.read_sensor
  - mqtt.publish
connectors:
  - mqtt
  - modbus
policy:
  cloud_fallback: true
observability: true
adaptive.enabled: false
adaptive.lora_rank: 4
```

## Built-in profiles

`eai_config_load_profile()` uses a table compiled into `common/src/config.c`.
It does not read the files under `profiles/`.

| Name | variant | mode | providers | connectors | tools | observability | adaptive |
|---|---|---|---|---|---|---|---|
| `smart-camera` | framework | local | onnxruntime | — | device.read_sensor, http.get | true | defaults |
| `industrial-gateway` | framework | local | onnxruntime, llama.cpp | mqtt, opcua, modbus | mqtt.publish, device.read_sensor, http.get | true | defaults |
| `robot-controller` | framework | local | onnxruntime, tflite | can, mqtt | device.read_sensor, mqtt.publish | true | defaults |
| `mobile-edge` | min | hybrid | single provider `llama.cpp` | — | http.get, device.read_sensor | false | defaults |
| `adaptive-edge` | framework | hybrid | llama.cpp | mqtt | device.read_sensor, http.get, mqtt.publish, preference.set, preference.get, feedback.record, model.status | true | explicit values equal to the defaults |
| `bci-assistive` | min | local | — | — | — | true | defaults |

No built-in profile sets `policy.cloud_fallback`; it is always `false` after
`eai_config_load_profile()`.

### Built-in profiles versus `profiles/*/profile.yaml`

The YAML files contain many keys the loader does not know (`name`,
`description`, `hardware`, `constraints`, `bci`, `performance`,
`policy.max_inference_ms`, and so on); these are ignored. Loading the files with
`eai_config_load_file()` (for example `eai config profiles/<name>/profile.yaml`)
gives slightly different results from the built-in profile of the same name.
Checked with the CLI:

- `mobile-edge`: the file sets `cloud_fallback: true`; the built-in profile
  leaves it `false`. (`adaptive-edge` is the same: `policy: cloud_fallback: true`
  in the file, `false` built in.)
- `bci-assistive`: the file has a nested `observability:` block, which is not
  recognised, so `observability` stays `false`; the built-in profile sets it
  `true`.
- `adaptive-edge`: the file's nested `adaptive:` block is ignored; the result
  only matches because its values equal the defaults.

## How the CLI uses configuration

`cli/src/main.c`:

- `eai profile <name>` — `eai_config_load_profile()` then `eai_config_dump()`.
  Unknown name: `Error: unknown profile '<name>'`, exit 1.
- `eai config <file>` — `eai_config_load_file()` on a fresh config then
  `eai_config_dump()`. Load error: `Error loading config: <status>`, exit 1.
- `eai run [--profile NAME]... [--config FILE]...` — starts from
  `eai_config_init()`, applies every `--profile` in command-line order (each one
  resets the config), then applies every `--config` file in order, regardless of
  where the `--config` flags appear relative to `--profile`. A missing value,
  unknown profile or unreadable file prints an error and exits 1 before the
  agent starts (covered by `tests/test_cli_run_options.cmake`).

`cmd_run()` reads only `variant` (EAI-Min agent versus EAI-Framework setup),
`connectors` (framework only: `mqtt`, `opcua`, `modbus`, `can` are added,
other names ignored) and `observability` (framework only). `mode`,
`cloud_fallback`, the providers, the `tools` list and the adaptive settings are
parsed and printed but not used by the CLI. All built-in tools are registered
whatever `tools:` says.

`eai serve` (only with `EAI_EIPC_ENABLED`) does not read a config; it takes
`--port PORT` (default `9090`) and a required `--hmac-key KEY`.

## Example

```c
#include <stdio.h>
#include "eai/config.h"

int main(void)
{
    eai_config_t cfg;
    eai_config_init(&cfg);

    eai_status_t st = eai_config_load_profile(&cfg, "industrial-gateway");
    if (st == EAI_OK)
        st = eai_config_load_file(&cfg, "site.yaml");   /* layered on top */
    if (st != EAI_OK) {
        fprintf(stderr, "config: %s\n", eai_status_str(st));
        eai_config_free(&cfg);
        return 1;
    }

    eai_config_dump(&cfg);
    eai_config_free(&cfg);
    return 0;
}
```

Link with `eai_common`.

## Model manifest files

`eai_manifest_load(eai_model_manifest_t *m, const char *path)`
(`common/src/manifest.c`) reads a key-value file into an
`eai_model_manifest_t`. Nothing else in the tree calls it (the CLI builds its
manifest in code).

| Key | Field | Notes |
|---|---|---|
| `name:` | `name` | up to 63 characters |
| `version:` | `version` | up to 15 characters |
| `hash:` | `hash` | up to 71 characters (`sha256:...`) |
| `kind:` | `kind` | `llm`, `vision`, `anomaly`, `classification`; anything else → `EAI_MODEL_CUSTOM` |
| `runtime:` | `runtime` | `llama.cpp`, `onnx`, `tflite`; anything else → `EAI_RUNTIME_CUSTOM` |
| `ram_mb:` | `footprint.ram_mb` | unsigned integer |
| `storage_mb:` | `footprint.storage_mb` | unsigned integer |

`name`, `version`, `hash`, `kind` and `runtime` must start at the beginning of
the line (no indentation); `ram_mb` and `storage_mb` may be indented. Inputs,
outputs, compatible architectures and the training fields are not read from
the file. The struct is zeroed first. Returns `EAI_ERR_INVALID` for NULL,
`EAI_ERR_IO` if the file cannot be opened, else `EAI_OK`.
`eai_manifest_validate()` then checks that `name` and `version` are set, enums
and counts are in range (`EAI_ERR_INVALID` otherwise), and warns when
`ram_mb` is 0.

## BCI configuration files

`eai_bci_config_load(eai_bci_config_t *cfg, const char *path)`
(`bci/src/bci_config.c`) uses a different, INI-style format: `key = value`, one
per line, `#` or `;` starts a comment line. It starts from
`eai_bci_config_defaults()`. Nothing else in the tree calls it.

| Key (alias) | Default | Field |
|---|---|---|
| `device` (`device_name`) | `simulator` | `device_name` (63 chars) |
| `decoder` (`decoder_name`) | `threshold` | `decoder_name` |
| `output` (`output_name`) | `log` | `output_name` |
| `channels` (`num_channels`) | `4` | `num_channels` (`uint8_t`; larger values wrap) |
| `sample_rate` (`sample_rate_hz`) | `250` | `sample_rate_hz` |
| `filter_low` (`filter_low_hz`) | `1.0` | `filter_low_hz` |
| `filter_high` (`filter_high_hz`) | `50.0` | `filter_high_hz` |
| `notch` (`notch_hz`) | `50.0` | `notch_hz` |
| `window_size` (`decoder_window_size`) | `64` | `decoder_window_size` |
| `simulator` (`simulator_mode`) | `true` | `true`, `1` or `yes` mean true |
| `paradigm` | `0` | `paradigm` |

Unknown keys log a warning with the line number. A file that cannot be opened
logs a warning and returns `EAI_OK` with the defaults (unlike
`eai_config_load_file`, which returns `EAI_ERR_IO`). `eai_bci_config_validate()`
returns `EAI_ERR_CONFIG` when `num_channels` is 0 or above
`EAI_BCI_MAX_CHANNELS` (8 by default, 4 with the Cortex-M4 toolchain), the
sample rate is 0 or above 10000, `filter_low_hz >= filter_high_hz`, or
`filter_high_hz` is above half the sample rate.

## Logging

There is no configuration key or environment variable for logging. The level
is a process-wide variable (default `EAI_LVL_INFO`) set with
`eai_log_set_level()`, and output goes to `stderr` unless
`eai_log_set_output(FILE *)` is called. Each line carries ANSI colour codes and
an `HH:MM:SS` timestamp. The CLI sets `EAI_LVL_INFO` at start-up. The global
state is not protected by a lock.

## `build.yaml`

`build.yaml` is not read by CMake or by any eAI code. It is the project
description for an external `ebuild` tool (`# Build with: ebuild build`):
`name: eai`, `version: "0.2.0"`, `backend: cmake`, `cmake.build_type: Release`,
`cmake.defines` with `EAI_BUILD_TESTS`, `EAI_BUILD_ACCEL` and
`EAI_BUILD_FORMATS` set to `"ON"`, and a `targets` list (`linux-x64`,
`linux-arm64`, `windows-x64`, `macos-arm64`, `macos-x64`, `cortex-m4`,
`cortex-m7`, `riscv32`, `android-arm64`). Seven of the targets name a
configure preset from `CMakePresets.json`; `riscv32` and `android-arm64` name
none (there are no presets for them).

## Environment variables

A search for `getenv`, `_dupenv_s`, `GetEnvironmentVariable`, `os.environ` and
CMake `$ENV{}` over the tree finds only these:

| Variable | Read by | Effect |
|---|---|---|
| `EAI_LIB_PATH` | `bindings/python/eai/core.py` | Extra directory searched for `libeai.so` / `libeai.dylib` / `eai.dll` |
| `EAI_BCI_LIB_PATH` | `bindings/python/eai_bci/core.py` | Extra directory searched for `libeai_bci_shared.*` / `eai_bci_shared.dll` |
| `ANDROID_NDK_HOME` | `cmake/toolchains/toolchain-android-ndk.cmake` | Sets `CMAKE_ANDROID_NDK` at configure time |
| `TMPDIR`, `TEMP`, `TMP` | `tests/test_common.c` | Temporary directory for a test file (test code only) |

The C libraries and the `eai` CLI read no environment variables.

## Limitations

- The file format is a line scanner with a fixed key set; nested YAML,
  inline lists, quoting and multi-word values are not supported.
- Most fields (`mode`, `cloud_fallback`, providers, tools, adaptive) are
  parsed but not consumed by any code in the tree other than `eai_config_dump`.
- The built-in profiles and the `profiles/` files are maintained separately
  and differ in places (see above).
