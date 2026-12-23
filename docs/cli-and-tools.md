# `eai` command-line tool and developer tools

The `eai` executable (`cli/src/main.c`) is a single-binary front end that
prints version and platform status, lists built-in tools, dumps a built-in
deployment profile or a config file, starts a demonstration agent (`run`), and,
when EIPC is compiled in, serves BCI intents over an EIPC socket (`serve`).
Three developer tools - `bench`, `convert` and `profiler` - are not separate
executables: their sources under `tools/` are compiled into `eai` only when
`EAI_BUILD_TOOLS` (plus `EAI_BUILD_ACCEL` and `EAI_BUILD_FORMATS`) is enabled.
They are small demonstrations: `bench` and `profiler` time a fixed matmul on
the CPU accelerator backend and ignore their arguments, and `convert` only
loads a GGUF/ONNX file and reports what it found; it writes no output file.

## Source files

- `cli/src/main.c` - argument parsing and every subcommand
- `cli/CMakeLists.txt` - `eai` executable; links `eai_common`, `eai_min`, `eai_framework`, `eai_platform`; adds tools when enabled
- `tools/bench/eai_bench.c` - `int eai_bench_main(int argc, const char **argv)`
- `tools/convert/eai_convert.c` - `int eai_convert_main(int argc, const char **argv)`
- `tools/profile/eai_profile.c` - `int eai_profile_main(int argc, const char **argv)`
- Tests: `tests/test_convert.c` (links `tools/convert/eai_convert.c` directly; built when `EAI_BUILD_TESTS` and `EAI_BUILD_FORMATS`)

## Build options

| CMake option | Default | Effect on the CLI |
|---|---|---|
| `EAI_BUILD_CLI` | `ON` | Builds `eai`. Forced `OFF` when `CMAKE_SYSTEM_NAME` is `Generic` (bare-metal cross builds). Requires `EAI_BUILD_MIN` and `EAI_BUILD_FRAMEWORK` (it links both). |
| `EAI_BUILD_TOOLS` | `OFF` | If `EAI_BUILD_ACCEL` and `EAI_BUILD_FORMATS` are also `ON`, compiles the three tool sources into `eai`, defines `EAI_BUILD_TOOLS` for `main.c`, and links `eai_accel` and `eai_formats`. Otherwise the `bench`, `convert` and `profiler` subcommands do not exist. |
| `EAI_EIPC_ENABLED` | `OFF` | Adds `../eipc/sdk/c` (a sibling checkout of the EIPC repository must exist) and `common/src/eipc_listener.c`, and defines `EAI_EIPC_ENABLED` publicly on `eai_common`, which enables the real `serve` command. |

```sh
cmake -S . -B build -DEAI_BUILD_TOOLS=ON
cmake --build build
./build/cli/eai help        # path varies with generator (e.g. build/cli/Debug/eai.exe with MSVC)
```

## Invocation

```
eai <command> [options]
```

Only `argv[1]` selects the command; it is compared with `strcmp`, so commands
are case-sensitive and there are no global options. The log level is set to
`EAI_LVL_INFO` at startup.

## Commands

| Command | Arguments parsed | Behaviour | Exit code |
|---|---|---|---|
| *(none)* | - | Prints usage to stdout. | 1 |
| `help`, `--help`, `-h` | - | Prints usage to stdout. | 0 |
| `version`, `--version`, `-v` | - | Prints a banner, `EAI_VERSION_STRING`, and fixed text listing variants, built-in tools and protocols. | 0 |
| `status` | - | Calls `eai_platform_detect`, then prints platform name, device info and total/available memory (MB) from the platform ops when available (`unknown`/0 otherwise), then `eai_platform_shutdown`. | 0 |
| `tools` | - | Creates a tool registry, registers the built-in tools (`eai_tools_register_builtins`) and prints them with `eai_tool_registry_list`. | 0 |
| `profile <name>` | `argv[2]` | Loads a built-in profile with `eai_config_load_profile` and prints it with `eai_config_dump`. | 0; 1 if `<name>` is missing (`Error: profile name required`) or loading fails (always reported as `Error: unknown profile '<name>'`) |
| `config <file>` | `argv[2]` | Loads a config file with `eai_config_load_file` and prints it with `eai_config_dump`. | 0; 1 if the path is missing (`Error: config file path required`) or loading fails (`Error loading config: <status>`) |
| `run [--profile <name>]... [--config <file>]...` | see below | Builds a config, then runs the demonstration agent. | 0 after the agent runs; 1 on any argument or load error |
| `serve --port <port> --hmac-key <key>` | see below | EIPC intent server. | see below |
| `bench` | none (ignored) | Only with `EAI_BUILD_TOOLS`. | 0 |
| `convert <input> [--output <path>] [--quantize <q>]` | see below | Only with `EAI_BUILD_TOOLS`. | 0 or 1 |
| `profiler` | none (ignored) | Only with `EAI_BUILD_TOOLS`. Note the name: `profile` is the deployment-profile command. | 0 |
| anything else | - | `Unknown command: <cmd>` on stderr, then usage. | 1 |

### Built-in profile names

`eai_config_load_profile` (`common/src/config.c`) recognises exactly:
`smart-camera`, `industrial-gateway`, `robot-controller`, `mobile-edge`,
`adaptive-edge`, `bci-assistive`. These are compiled-in tables; the
directories under `profiles/` are not read by the CLI.

### `run`

All arguments after `run` are scanned. Only `--profile` and `--config` are
recognised; any other argument is silently ignored.

1. A default config is created with `eai_config_init` (variant
   `EAI_VARIANT_MIN`, mode `EAI_MODE_LOCAL`, observability off).
2. `--profile <name>` options are applied in command-line order as they are
   met. Each successful load **replaces** the whole config (the loader resets
   it first), so with several `--profile` options the last one wins. An
   unknown name prints `Error: unknown profile '<name>'`; any other failure
   prints `Error loading profile '<name>': <status>`. Exit 1.
3. `--config <file>` paths are collected and loaded afterwards, in order, on
   top of the profile, regardless of where they appear relative to
   `--profile`. A failure prints `Error loading config '<file>': <status>`.
   Exit 1.
4. A flag with no following value prints `Error: --profile needs a value` (or
   `--config`). Exit 1.

Then `cmd_run` branches on `cfg.variant`:

- `EAI_VARIANT_MIN`: creates an EAI-Min llama.cpp runtime, calls
  `eai_min_runtime_load` with the fixed path `models/phi-mini-q4.gguf` and a
  hand-built manifest (its result is not checked), and runs an
  `eai_min_agent_t` on the fixed goal "Monitor sensors and report anomalies"
  (offline only, 3 iterations), printing `Agent result:` and `Output:`.
- `EAI_VARIANT_FRAMEWORK`: creates a runtime manager with
  `eai_runtime_stub_ops`, adds connectors named in the config (`mqtt`,
  `opcua`, `modbus`, `can`; other names are ignored), connects them, creates
  policy, observability and orchestrator objects, prints counts and
  `Ready for workflow execution.`, then disconnects and shuts down. No
  workflow is executed.

`run` returns 0 once the agent code has run, whatever the agent's status.

### `serve`

Without `EAI_EIPC_ENABLED`, prints
`EIPC not enabled. Rebuild with -DEAI_EIPC_ENABLED=ON` to stdout and exits 1.

With it:

- `--port <port>` (default `9090`) and `--hmac-key <key>` (required) are
  parsed; a flag at the end with no value is ignored. Other arguments are
  ignored. Missing key prints `Usage: eai serve --port PORT --hmac-key KEY` to
  stderr and exits 1.
- Listens on `127.0.0.1:<port>` only, accepts **one** client, then loops:
  receive an intent and confidence, run the EAI-Min agent on the goal
  `Execute neural intent: <intent> (confidence: <c>)`, send an `ok` ack and
  reset the agent. The loop ends when a receive fails; the listener is closed
  and the process exits 0. Return values of start/accept are not checked.

The usage text shows `serve --model phi-mini`, but `--model` is not parsed.

## Developer tools

### `eai bench`

`eai_bench_main` ignores `argc`/`argv`. It registers `eai_accel_cpu_ops`,
fills two 128x128 F32 tensors with `rand()` data, runs 10 warm-up and 100
timed `eai_accel_dispatch` calls of one MATMUL, and prints min, max, avg, P50,
P95 and P99 in milliseconds, followed by one JSON line:

```json
{"benchmark": "matmul_128x128_f32", "iterations": 100, "min_ms": ..., "max_ms": ..., "avg_ms": ..., "p50_ms": ..., "p95_ms": ..., "p99_ms": ...}
```

Timing uses `QueryPerformanceCounter` on Windows and
`clock_gettime(CLOCK_MONOTONIC)` elsewhere. Each `eai_accel_dispatch` call
initializes and shuts down the CPU backend, which logs two INFO lines to the
console, and that logging falls inside the timed region, so the figures
include console I/O. Dispatch errors are not checked,
and the `peak_memory` field of the internal result struct is never filled in.
Always exits 0.

### `eai convert`

```
eai convert <input_model> [--quantize q4_0|q8_0] [--output <path>]
```

- No input: prints the usage line above to stdout, exits 1.
- `--output` and `--quantize` are recognised only when followed by a value;
  otherwise they are ignored. Their values are only echoed.
- The format is chosen by the input's extension (case-sensitive):
  - `.gguf`: `eai_gguf_load`; prints `Loaded: <n> tensors, <n> KV pairs`.
  - `.onnx`: `eai_onnx_load`; prints `Loaded: IR version <n>`.
  - anything else: `Unknown format: <ext>` (or `(no extension)`), exit 1.
- A load failure prints `Error loading GGUF: <status>` / `Error loading ONNX:
  <status>` and exits 1.
- On success prints `Conversion complete.` and exits 0. **No conversion or
  quantization is performed and no file is written.**

All messages, including errors, go to stdout.

### `eai profiler`

`eai_profile_main` ignores its arguments. It registers the CPU backend, times
one dispatch of a 64x64 F32 MATMUL graph (zero-filled tensors) in
microseconds (the timed call includes the backend's INFO log output), prints an `Operation / Time (us)` table, and then prints a
**fixed** Chrome-trace JSON line (`"dur":100`, not the measured time).
Always exits 0.

## Limitations

- No `--help` per subcommand; unrecognised options are silently ignored by
  `run`, `serve` and `convert`.
- `bench`, `convert` and `profiler` appear in (or are missing from) the usage
  text independently of whether they were compiled in: the usage lists
  `bench` and `convert` even without `EAI_BUILD_TOOLS`, and never lists
  `profiler`.
- `serve` handles a single client and binds to loopback only.
- `run` executes a fixed demonstration goal; it does not take a prompt.
