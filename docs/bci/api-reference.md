# eAI BCI API reference

This page lists every public type and function in `bci/include/eai_bci/*.h`
(static library `eai_bci`) and describes what the implementation in
`bci/src/` actually does: which device, decoder and output backends exist,
which CMake options compile or expose them, what each function returns, and
where the code is a stub. The module design and data flow are in
[architecture.md](architecture.md), the build-and-run walkthrough (including a
C example using the pipeline directly and the Python example) is in
[getting_started.md](getting_started.md), and the safety contract that a
decoder is meant to satisfy is in
[intent-decoder-contract.md](intent-decoder-contract.md). Those pages are not
repeated here. In short: the simulator is the only device that produces
samples on every platform, OpenBCI acquires over POSIX serial, Emotiv and Muse
return zero-filled buffers, the threshold and SNN decoders use fixed,
untrained parameters, and the GPIO output only logs.

## Source files

| Header | Implementation |
|---|---|
| `eai_bci/eai_bci.h` (umbrella: includes `eai/common.h` and every header below) | - |
| `eai_bci/types.h` | - |
| `eai_bci/device.h` | `src/device_simulator.c` (also holds the `eai_bci_device_*` wrappers), `src/device_openbci.c`, `src/device_emotiv.c`, `src/device_muse.c` |
| `eai_bci/decoder.h` | `src/decoder_threshold.c` (also holds the `eai_bci_decoder_*` wrappers), `src/decoder_snn.c` |
| `eai_bci/output.h` | `src/output_gpio.c` (also holds the `eai_bci_output_*` wrappers), `src/output_log.c` |
| `eai_bci/signal.h` | `src/signal.c` |
| `eai_bci/pipeline.h` | `src/pipeline.c` |
| `eai_bci/plugin.h` | `src/plugin_registry.c` |
| `eai_bci/device_manager.h` | `src/device_manager.c` |
| `eai_bci/config.h` | `src/bci_config.c` |
| `eai_bci/eipc.h` | `src/bci_eipc.c` |
| `eai_bci/api.h` | `src/api.c` |
| (none) | `src/connector_bci.c` - see "Framework connector" below |

Tests: `tests/test_bci_signal.c`, `tests/test_bci_device.c`,
`tests/test_bci_pipeline.c`, `tests/test_bci_api.c` and others under
`tests/` registered in `tests/CMakeLists.txt`.

Only `api.h` has `extern "C"` guards; include the other headers from C++
inside `extern "C" { }`.

## Build options

All defined in `bci/CMakeLists.txt` except `EAI_BUILD_BCI` and `EAI_EIPC_ENABLED`
(top-level). Every source file is always compiled; the options only add
`PUBLIC` compile definitions that un-hide code with `#ifdef`.

| Option | Default | Definition added | Effect |
|---|---|---|---|
| `EAI_BUILD_BCI` | `ON` | none | Adds `bci/` (`eai_bci`, links `eai_common`, `eai_platform`, and `m` on UNIX). |
| `EAI_BCI_SIMULATOR` | `ON` | `EAI_BCI_SIMULATOR_ENABLED` | Nothing reads this macro; the simulator is compiled and selectable regardless. |
| `EAI_BCI_OPENBCI` | `OFF` | `EAI_BCI_OPENBCI_ENABLED` | Compiles `eai_bci_device_openbci_ops`, declares it in `device.h`, and makes `"openbci"` selectable in `eai_bci_create`. |
| `EAI_BCI_EMOTIV` | `OFF` | `EAI_BCI_EMOTIV_ENABLED` | Compiles and declares `eai_bci_device_emotiv_ops` (stub). Not selectable by name in `api.c`. |
| `EAI_BCI_MUSE` | `OFF` | `EAI_BCI_MUSE_ENABLED` | Compiles and declares `eai_bci_device_muse_ops` (stub). Not selectable by name in `api.c`. |
| `EAI_BCI_TINYML` | `OFF` | `EAI_BCI_TINYML_ENABLED` | Only declares `eai_bci_decoder_tinyml_ops` in `decoder.h`. **No source defines it**, so any reference fails to link. |
| `EAI_EIPC_ENABLED` | `OFF` | `EAI_EIPC_ENABLED` (on `eai_common`, inherited) | Compiles the `eai_bci_eipc_*` API. Requires the sibling `../eipc` checkout. |

Compile-time sizes (overridable with `-D`, see `types.h`):
`EAI_BCI_MAX_CHANNELS` (default 8), `EAI_BCI_RING_SIZE` (default 256).
Fixed: `EAI_BCI_LABEL_MAX` 64, `EAI_BCI_MAX_CLASSES` 8,
`EAI_BCI_FILTER_ORDER` 2, `EAI_BCI_PIPELINE_BATCH` 16,
`EAI_BCI_PLUGIN_MAX` 16, `EAI_BCI_PLUGIN_NAME_MAX` 64,
`EAI_BCI_DEVICE_MAX` 8, `EAI_BCI_DEV_NAME_MAX` 32. The Cortex-M4 toolchain
files (`cmake/toolchain-arm-cortex-m4.cmake`,
`cmake/toolchains/toolchain-arm-cortex-m4.cmake`) set
`EAI_BCI_MAX_CHANNELS=4` and `EAI_BCI_RING_SIZE=128`.

## Core types (`types.h`)

- `eai_bci_device_state_t`: `EAI_BCI_STATE_DISCONNECTED`, `_CONNECTING`, `_STREAMING`, `_ERROR`, `_CALIBRATING`.
- `eai_bci_sample_t`: `float channels[EAI_BCI_MAX_CHANNELS]`, `uint64_t timestamp_us`, `uint8_t quality`.
- `eai_bci_signal_t`: ring of `EAI_BCI_RING_SIZE` samples with `head`, `count`, `num_channels`, `sample_rate_hz`.
- `eai_bci_intent_t`: `char label[EAI_BCI_LABEL_MAX]`, `float confidence`, `uint32_t class_id`, `uint64_t timestamp_us`.

There is no validity flag in `eai_bci_intent_t`; see the contract document
for what is proposed.

## Devices (`device.h`)

```c
eai_status_t eai_bci_device_init(eai_bci_device_t *dev, const eai_bci_device_ops_t *ops,
                                  const eai_kv_t *params, int param_count);
eai_status_t eai_bci_device_start(eai_bci_device_t *dev);
eai_status_t eai_bci_device_stop(eai_bci_device_t *dev);
eai_status_t eai_bci_device_read(eai_bci_device_t *dev, eai_bci_sample_t *out,
                                  int max_samples, int *samples_read);
void         eai_bci_device_shutdown(eai_bci_device_t *dev);
```

`eai_bci_device_ops_t` has `name`, `type` (`eai_bci_device_type_t`:
`EAI_BCI_DEV_SIMULATOR`, `_OPENBCI`, `_EMOTIV`, `_MUSE`, `_GENERIC_EEG`,
`_NEURALINK`, `_CUSTOM`) and `init`, `start_stream`, `stop_stream`,
`read_samples`, `calibrate`, `get_impedance`, `shutdown`. The struct
`eai_bci_device_t` holds `ops`, `ctx`, `state`, `num_channels`,
`sample_rate_hz`, which `init` fills in.

The wrappers return `EAI_ERR_INVALID` for a NULL device/ops or a missing
function pointer; `eai_bci_device_init` zeroes `*dev` first. There are no
wrappers for `calibrate` or `get_impedance`; call through `dev->ops`.

| Ops symbol | Built | Channels / rate | `init` params (`eai_kv_t` key = value) | Behaviour |
|---|---|---|---|---|
| `eai_bci_device_simulator_ops` (`"simulator"`) | always | 4 ch / 250 Hz by default | `sample_rate`, `channels` (clamped to `EAI_BCI_MAX_CHANNELS`), `paradigm` (0 alpha, 1 motor imagery, 2 P300, 3 SSVEP, other = 10 Hz sine), `seed`; parsed with `atoi`, unknown keys ignored | Synthesised EEG: paradigm waveform plus theta (7 Hz), gamma (40 Hz) and xorshift noise (SNR fixed at 10 dB). `read_samples` returns up to 16 samples per call (timestamps derived from a sample counter) or `EAI_ERR_BCI_SIGNAL` if not streaming. `calibrate` returns `EAI_OK`; `get_impedance` reports 5000 + 500*i ohms. |
| `eai_bci_device_openbci_ops` (`"openbci"`) | `EAI_BCI_OPENBCI` | 8 ch / 250 Hz | `port` (default `/dev/ttyUSB0`, 1..63 chars), `baud_rate` (decimal, non-zero; unsupported rates map to 115200 in termios) | POSIX: `start_stream` opens the serial port and sends `b`; `read_samples` syncs on header `0xA0`, reads 33-byte Cyton packets, checks footer `0xC0`, scales 24-bit samples to microvolts; returns `EAI_ERR_BCI_SIGNAL` if no packet was read. `timestamp_us` is left 0. `stop_stream` sends `s` and closes the port. `calibrate` and `get_impedance` are implemented over serial. On Windows, open/read/impedance return `EAI_ERR_UNSUPPORTED`. |
| `eai_bci_device_emotiv_ops` (`"emotiv"`) | `EAI_BCI_EMOTIV` | 14 ch (or 32 with `headset=1`) / 256 Hz | `serial`, `headset` | **Stub**: `read_samples` zero-fills up to 8 samples and returns `EAI_OK`. No `calibrate`/`get_impedance`. Its channel count exceeds the default `EAI_BCI_MAX_CHANNELS`, so `eai_bci_pipeline_init` rejects it. |
| `eai_bci_device_muse_ops` (`"muse"`) | `EAI_BCI_MUSE` | 4 ch / 256 Hz | `address`, `ppg`, `accel` (`"true"`) | **Stub**: `read_samples` zero-fills up to 12 samples and returns `EAI_OK`. No `calibrate`/`get_impedance`. |

The simulator, Emotiv and Muse keep their context in one file-scope static
each (`g_sim_ctx`, ...), so only one instance of each can exist per process:
a second `init` resets the first. The Emotiv/Muse ops dereference `ctx`
without NULL checks. OpenBCI allocates its context per device.

## Decoders (`decoder.h`)

```c
eai_status_t eai_bci_decoder_init(eai_bci_decoder_t *dec, const eai_bci_decoder_ops_t *ops,
                                   const eai_kv_t *params, int param_count);
eai_status_t eai_bci_decoder_decode(eai_bci_decoder_t *dec, const eai_bci_signal_t *signal,
                                     eai_bci_intent_t *intent);
eai_status_t eai_bci_decoder_reset(eai_bci_decoder_t *dec);
void         eai_bci_decoder_shutdown(eai_bci_decoder_t *dec);
```

`eai_bci_decoder_ops_t`: `name`, `type` (`EAI_BCI_DEC_THRESHOLD`,
`_FFT_BAND`, `_SNN`, `_TINYML`, `_CUSTOM`), `init`, `decode`, `reset`,
`shutdown`. `eai_bci_decoder_decode` returns `EAI_ERR_INVALID` unless
`dec->initialized` is set. Integer parameters are parsed strictly (decimal,
whole string, in range) and an out-of-range or malformed value fails `init`
with `EAI_ERR_INVALID`.

| Ops symbol | Params | Behaviour |
|---|---|---|
| `eai_bci_decoder_threshold_ops` (`"threshold"`) | `num_classes` (1..8, default 4), `window_size` (1..`EAI_BCI_RING_SIZE`, default 64), `channel` (0..`EAI_BCI_MAX_CHANNELS`-1, default 0) | Needs at least 4 samples in the ring (`EAI_ERR_BCI_SIGNAL` otherwise). Averages `eai_bci_band_power` over all channels, picks the class whose fixed threshold (5, 15, 30, 50, 75, 100, 150, 200) is nearest, confidence = 1 - distance / (largest threshold + 1), clamped to [0,1]. Labels: `rest`, `left_hand`, `right_hand`, `feet`, `tongue`, `mental_math`, `relax`, `focus`. Thresholds and labels cannot be set through params. `reset` does nothing. |
| `eai_bci_decoder_snn_ops` (`"snn"`) | `hidden` (1..32, default 16), `classes` (1..8, default 4) | Two-layer leaky integrate-and-fire network over 10 time steps, inputs = sqrt(band power) * 0.1 of up to 4 channels, winner-take-all by spike count; confidence = winner spikes / total spikes (0 when no spikes). Weights are a fixed deterministic pattern, **not trained**; labels as above. `reset` clears membrane potentials. |
| `eai_bci_decoder_tinyml_ops` | - | Declared only under `EAI_BCI_TINYML`; **not implemented**. |

Both decoders allocate their context with `calloc` in `init` and free it in
`shutdown`. `EAI_BCI_DEC_FFT_BAND` has no implementation.

## Outputs (`output.h`)

```c
eai_status_t eai_bci_output_init(eai_bci_output_t *out, const eai_bci_output_ops_t *ops,
                                  const eai_kv_t *params, int param_count);
eai_status_t eai_bci_output_execute(eai_bci_output_t *out, const eai_bci_intent_t *intent);
void         eai_bci_output_shutdown(eai_bci_output_t *out);
```

`eai_bci_output_type_t`: `EAI_BCI_OUT_KEYBOARD`, `_CURSOR`, `_PROSTHETIC`,
`_GPIO`, `_LOG`, `_CUSTOM`. Only two backends exist:

| Ops symbol | Params | Behaviour |
|---|---|---|
| `eai_bci_output_log_ops` (`"log"`) | none | Logs class, label, confidence and timestamp at INFO level. |
| `eai_bci_output_gpio_ops` (`"gpio"`) | `num_pins` (1..8, default 4), `gpio_<n>` = pin (n 0..7, pin 0..1023); defaults 17, 18, 27, 22 | Validates `class_id < num_pins` (`EAI_ERR_INVALID` otherwise) and **only logs** which pin would go high; no GPIO is driven. |

Keyboard, cursor and prosthetic outputs have enum values but no implementation.

## Signal and preprocessing (`signal.h`)

| Function | Behaviour |
|---|---|
| `eai_status_t eai_bci_signal_init(eai_bci_signal_t *sig, uint8_t num_channels, uint32_t sample_rate_hz);` | `EAI_ERR_INVALID` unless `1 <= num_channels <= EAI_BCI_MAX_CHANNELS`. |
| `eai_status_t eai_bci_signal_push(eai_bci_signal_t *sig, const eai_bci_sample_t *sample);` | Overwrites the oldest sample when full. `EAI_ERR_INVALID` on NULL or corrupted head/count/channel fields. |
| `int eai_bci_signal_get_window(const eai_bci_signal_t *sig, eai_bci_sample_t *out, int window_size);` | Copies the newest `min(window_size, count)` samples, oldest first; returns the count (0 on invalid input). `out` must hold `window_size` samples. |
| `void eai_bci_signal_clear(eai_bci_signal_t *sig);` / `int eai_bci_signal_count(const eai_bci_signal_t *sig);` | Reset / current fill. |
| `eai_status_t eai_bci_preprocess_init(eai_bci_preprocessor_t *pp, int num_channels, float sample_rate_hz, float low_hz, float high_hz, float notch_hz);` | Designs a 2nd-order bandpass and a notch IIR. Requires finite values, `0 < low_hz < high_hz < sample_rate_hz/2`, `0 < notch_hz < sample_rate_hz/2`; otherwise `EAI_ERR_INVALID` with `*pp` untouched. |
| `eai_status_t eai_bci_preprocess_sample(eai_bci_preprocessor_t *pp, eai_bci_sample_t *sample);` | In place, per channel: DC removal (EMA, alpha 0.995), bandpass, notch. |
| `float eai_bci_band_power(const eai_bci_signal_t *sig, int channel, int window_size);` | Mean of squared samples over the newest `window_size` samples of one channel (it is not band-limited itself; the signal is already bandpassed by the pipeline). Returns 0.0 on invalid input or an empty ring. |

## Pipeline (`pipeline.h`)

```c
eai_status_t eai_bci_pipeline_init(eai_bci_pipeline_t *pipe, eai_bci_device_t *device,
                                    eai_bci_decoder_t *decoder, eai_bci_output_t *output,
                                    float low_hz, float high_hz, float notch_hz);
eai_status_t eai_bci_pipeline_start(eai_bci_pipeline_t *pipe);
eai_status_t eai_bci_pipeline_step(eai_bci_pipeline_t *pipe);
eai_status_t eai_bci_pipeline_stop(eai_bci_pipeline_t *pipe);
void         eai_bci_pipeline_shutdown(eai_bci_pipeline_t *pipe);
void eai_bci_pipeline_set_observer(eai_bci_pipeline_t *pipe, eai_bci_intent_cb callback, void *user_data);
const eai_bci_intent_t *eai_bci_pipeline_last_intent(const eai_bci_pipeline_t *pipe);
```

- `init` needs an initialized device and decoder (output may be NULL); it
  sizes the ring and preprocessor from `device->num_channels` and
  `device->sample_rate_hz` and propagates their `EAI_ERR_INVALID`.
- `start` starts the device and resets the counters.
- `step` (only while running, else `EAI_ERR_INVALID`): reads up to
  `EAI_BCI_PIPELINE_BATCH` samples, preprocesses and pushes each, calls the
  decoder once, stores the result as the last intent, runs the output, then
  calls the observer `void (*)(const eai_bci_intent_t *intent, void *user_data)`.
  Any error from read, preprocess, push, decode or output is returned and the
  remaining stages are skipped. A device that reports more samples than asked
  gives `EAI_ERR_INVALID`.
- `stop` marks the pipeline stopped and stops the device.
- `shutdown` stops if running, then shuts down the device, decoder and output
  it was given, and zeroes `*pipe`. The caller still owns the structs.
- `last_intent` returns a pointer into the pipeline (zeroed until the first
  successful step); NULL only for a NULL pipeline.

Not thread-safe as observed: no locking anywhere in the module.

## Plugin registry (`plugin.h`)

A caller-owned table of up to `EAI_BCI_PLUGIN_MAX` (16) `eai_bci_plugin_t`
records (`name[64]`, `version`, `description`, optional `device_ops`,
`decoder_ops`, `output_ops`).

- `eai_bci_plugin_registry_init(reg)` zeroes it.
- `eai_bci_plugin_register(reg, plugin)` copies the record;
  `EAI_ERR_INVALID` for NULLs, an empty name or a duplicate name,
  `EAI_ERR_NOMEM` when full. The `version`/`description` strings and ops
  tables are referenced, not copied.
- `eai_bci_plugin_find(reg, name)` returns a pointer into the table or NULL.
- `eai_bci_plugin_list(reg)` logs every entry at INFO level.
- `eai_bci_plugin_count(reg)` returns the count (0 for NULL).

Nothing in the module registers plugins or consults a registry; `eai_bci_create`
uses its own fixed name lists.

## Device manager (`device_manager.h`)

Up to `EAI_BCI_DEVICE_MAX` (8) named devices in a caller-owned
`eai_bci_device_mgr_t`.

- `eai_bci_dev_mgr_init(mgr)`; `eai_bci_dev_mgr_count(mgr)`.
- `eai_bci_dev_mgr_add(mgr, name, ops, params, param_count)` runs
  `eai_bci_device_init` on a new entry (name truncated to 31 chars);
  `EAI_ERR_INVALID` for NULLs or duplicate name, `EAI_ERR_NOMEM` when full,
  or the device's `init` error.
- `eai_bci_dev_mgr_remove(mgr, name)` stops (if active) and shuts down the
  device, then compacts the array, so pointers from `find` to later entries
  move. `EAI_ERR_NOT_FOUND` if absent.
- `eai_bci_dev_mgr_find(mgr, name)` returns `eai_bci_device_t *` or NULL.
- `eai_bci_dev_mgr_start_all` starts every device, logs failures and always
  returns `EAI_OK`; `eai_bci_dev_mgr_stop_all` stops the active ones;
  `eai_bci_dev_mgr_shutdown` stops all, shuts all down and sets the count to 0.

Because the simulator has a single static context, two simulator entries share
it.

## Configuration (`config.h`)

`eai_bci_config_t` fields and defaults (`eai_bci_config_defaults`):
`device_name` `"simulator"`, `decoder_name` `"threshold"`, `output_name`
`"log"`, `num_channels` 4, `sample_rate_hz` 250, `filter_low_hz` 1.0,
`filter_high_hz` 50.0, `notch_hz` 50.0, `decoder_window_size` 64,
`simulator_mode` true, `paradigm` 0.

`eai_bci_config_load(cfg, path)` resets to defaults, then reads `key = value`
lines (`#` or `;` comments, lines up to 511 chars). Keys (each with an alias):
`device`/`device_name`, `decoder`/`decoder_name`, `output`/`output_name`,
`channels`/`num_channels`, `sample_rate`/`sample_rate_hz`,
`filter_low`/`filter_low_hz`, `filter_high`/`filter_high_hz`,
`notch`/`notch_hz`, `window_size`/`decoder_window_size`,
`simulator`/`simulator_mode` (`true`, `1` or `yes`), `paradigm`. Numbers use
`atoi`/`atof` (no error detection). Unknown keys are logged. **A missing or
unreadable file is not an error**: it logs a warning and returns `EAI_OK`
with defaults.

`eai_bci_config_validate(cfg)` returns `EAI_ERR_CONFIG` unless
`1 <= num_channels <= EAI_BCI_MAX_CHANNELS`, `1 <= sample_rate_hz <= 10000`,
`filter_low_hz < filter_high_hz` and `filter_high_hz <= sample_rate_hz/2`.
It does not check `notch_hz`, names or the window size (the pipeline requires
`high < rate/2` strictly, so a config at exactly Nyquist validates but fails
`eai_bci_pipeline_init`). `eai_bci_config_dump(cfg)` logs the fields.

The config struct is not consumed by any other function in the module;
callers map it onto devices and decoders themselves.

## EIPC client (`eipc.h`, only with `EAI_EIPC_ENABLED`)

`eai_bci_eipc_t { int socket_fd; bool connected; char endpoint[256]; }`

- `eai_bci_eipc_init(eipc, endpoint)` parses `host:port` (default port 9100)
  and makes a blocking IPv4 TCP connection. Resolution, socket or connect
  failures are logged and still return `EAI_OK` with `connected = false`
  ("offline mode"). `EAI_ERR_INVALID` only for NULL arguments.
- `eai_bci_eipc_send_intent(eipc, intent)` sends a 4-byte header
  (`type` 0x01, `version` 1, `payload_len` in host byte order) followed by
  JSON `{"class":N,"label":"...","confidence":0.000}`. Offline it logs
  "queued" but stores nothing and returns `EAI_OK`. A send failure sets
  `connected = false` and returns `EAI_ERR_CONNECT`.
- `eai_bci_eipc_stream_signal(eipc, samples, count)` sends type 0x02 and the
  raw `eai_bci_sample_t` structs (host layout); `payload_len` is a 16-bit
  value, so large `count` values are truncated.
- `eai_bci_eipc_receive_command(eipc, buf, size)` does a non-blocking
  (POSIX) check for a type 0x03 message and copies up to `size - 1` bytes;
  returns `EAI_OK` with an empty string when nothing is available.
- `eai_bci_eipc_shutdown(eipc)` closes the socket.

There is no authentication or HMAC on this channel.

## C facade (`api.h`)

An opaque-handle API intended for FFI (the Python and C++ bindings use it).
Functions are marked `EAI_BCI_EXPORT` but `eai_bci` is built as a static
library.

| Function | Behaviour |
|---|---|
| `eai_bci_handle_t *eai_bci_create(const char *device_name, const char *decoder_name, const char *output_name);` | Resolves names, allocates, initializes device, decoder, optional output (all with no params) and a pipeline with 1-50 Hz bandpass and 50 Hz notch. NULL or `""` selects `simulator` / `threshold` / `log`; `output_name == NULL` means no output. Devices: `simulator`, plus `openbci` with `EAI_BCI_OPENBCI`. Decoders: `threshold`, `snn`. Outputs: `log`, `gpio`. Any other name (including `emotiv`, `muse`, `tinyml`) returns NULL. |
| `int eai_bci_start(h)`, `int eai_bci_stop(h)`, `int eai_bci_poll(h)` | Pipeline start / stop / one step; 0 on success, -1 on any error or NULL handle. |
| `int eai_bci_get_intent(h, char *label, int label_size, float *confidence, uint32_t *class_id)` | Copies the last intent; 0 on success. The label is copied with `strncpy(label, ..., label_size - 1)`, which does not write a terminator if the label fills the buffer; pass a zeroed buffer. Before the first successful poll it returns the zeroed intent with result 0. |
| `int eai_bci_get_signal(h, float *buffer, int max_samples, int max_channels, int *samples_out)` | Copies the newest samples interleaved as `buffer[s*ch + c]`, `ch = min(max_channels, device channels)`. Uses a 256-sample stack array internally, so keep `max_samples <= 256`. |
| `int eai_bci_get_channel_count(h)`, `int eai_bci_get_sample_rate(h)`, `uint64_t eai_bci_get_samples_processed(h)` | 0 for NULL. |
| `void eai_bci_destroy(h)` | Pipeline shutdown (stops and shuts down device, decoder, output) and `free`. |
| `const char *eai_bci_version(void)` | `"0.2.0-bci"`. |

Example (facade; the direct pipeline API is shown in getting_started.md):

```c
#include "eai_bci/api.h"
#include <stdio.h>

int main(void)
{
    eai_bci_handle_t *h = eai_bci_create("simulator", "threshold", NULL); /* no output */
    if (!h || eai_bci_start(h) != 0) return 1;

    for (int i = 0; i < 50; i++) {
        char label[64] = {0};
        float conf = 0.0f;
        uint32_t cls = 0;
        if (eai_bci_poll(h) == 0 && eai_bci_get_intent(h, label, sizeof label, &conf, &cls) == 0)
            printf("%s (%u) %.2f\n", label, cls, conf);
    }

    eai_bci_stop(h);
    eai_bci_destroy(h);
    return 0;
}
```

## Framework connector (`src/connector_bci.c`)

The file implements connect/disconnect/read/write callbacks and
`void eai_bci_connector_set_pipeline(eai_bci_pipeline_t *pipe)` for the
framework connector manager, but its whole body is inside
`#ifdef EAI_BUILD_BCI` / `#ifdef EAI_BUILD_FRAMEWORK`. Those names are CMake
options, not compile definitions, so on master the file compiles to nothing.
It also exports no connector ops table and has no header.

## Limitations

- Only the simulator produces non-zero data on all platforms; OpenBCI is
  POSIX-only; Emotiv and Muse are zero-filling stubs.
- Decoders have fixed thresholds or untrained weights; outputs only log.
- `EAI_BCI_TINYML` declares a symbol that does not exist.
- Intents carry no validity flag; the safe-state behaviour described in
  intent-decoder-contract.md is not implemented here.
- Single static contexts for simulator/Emotiv/Muse; no thread safety.
