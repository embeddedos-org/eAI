# eAI Architecture Overview

eAI is a set of C11 static libraries plus one command-line program (`eai`). A
small shared core (`eai_common`) holds the status codes, logging, runtime
contract, tool registry, configuration parser and adaptive-learning helpers.
Every other module links it. On top of the core sit a platform/HAL layer
(`eai_platform`), two agent "variants" (`eai_min` for constrained devices and
`eai_framework` for gateway-class devices), a brain-computer-interface stack
(`eai_bci`), an accelerator/tensor layer (`eai_accel`), model-format loaders
(`eai_formats`) and a static model catalog (`eai_models`). This page describes
how these pieces are split, which CMake targets they build, how they link to
each other, and how a request moves through them. Several of the components
are stubs or partial implementations; this is noted where it applies.

## Source files

- `CMakeLists.txt` — top-level options, platform auto-detection, `add_subdirectory` order, install rules
- `common/CMakeLists.txt`, `common/include/eai/*.h`, `common/src/*.c`
- `platform/CMakeLists.txt`, `platform/include/eai/*.h`, `platform/src/**`
- `min/CMakeLists.txt`, `min/include/eai_min/*.h`, `min/src/*.c`
- `framework/CMakeLists.txt`, `framework/include/eai_fw/*.h`, `framework/src/*.c`
- `bci/CMakeLists.txt`, `bci/include/eai_bci/*.h`, `bci/src/*.c`
- `accel/CMakeLists.txt`, `accel/include/eai/accel.h`, `accel/src/*`
- `formats/CMakeLists.txt`, `formats/include/eai/{gguf,onnx}.h`, `formats/src/*.c`
- `models/CMakeLists.txt`, `models/models.{h,c}`
- `cli/CMakeLists.txt`, `cli/src/main.c`
- `tools/{bench,convert,profile}/*.c` (compiled into the CLI, no CMakeLists of their own)
- `bindings/cpp/*.hpp`, `bindings/python/**`
- `tests/CMakeLists.txt`

## Layers and modules

| Directory | CMake target | Include prefix | Role |
|---|---|---|---|
| `common/` | `eai_common` (STATIC) | `eai/` | Status codes (`eai_status_t`), logging (`eai/log.h`), runtime contract (`eai/runtime_contract.h`), model manifest (`eai/manifest.h`), tool registry (`eai/tool.h`) and built-in tools (`eai/tools_builtin.h`), YAML-subset config loader (`eai/config.h`), security helpers, adaptive learning (`eai/adaptive.h`), version/status part of the flat C API (`eai/eai_api.h`), and the optional eIPC listener (`eai/eipc_listener.h`). |
| `platform/` | `eai_platform` (STATIC) | `eai/` | Platform adapters (`eai_platform_ops_t` for Linux, Windows, container, optional EoS) and the HAL headers (`hal_core.h`, `hal_memory.h`, `hal_thread.h`, `hal_fs.h`, `hal_net.h`, `hal_timer.h`, `hal_gpio.h`, `hal_accel.h`). Also implements the platform part of `eai/eai_api.h` (`platform/src/eai_api_platform.c`). |
| `min/` | `eai_min` (STATIC) | `eai_min/` | EAI-Min: runtime wrapper (`eai_min_runtime_*`), agent loop (`eai_min_agent_*`), local/cloud router, key-value memory, security, observability, sensor, OTA update, compression and power helpers. Optional llama.cpp backend (`runtime_llama.c`). |
| `framework/` | `eai_framework` (STATIC) | `eai_fw/` | EAI-Framework: runtime manager, workflow orchestrator, connectors (MQTT, OPC-UA, Modbus, CAN), policy engine, observability, memory, adaptive/federated learning, update manager, secure boot, supply chain, sensor fusion and EKF, network security, guardrails. |
| `bci/` | `eai_bci` (STATIC) | `eai_bci/` | Signal processing, device adapters (simulator, OpenBCI, Emotiv, Muse), decoders (threshold, SNN), outputs (log, GPIO), pipeline, plugin registry, INI-style BCI config, BCI-over-eIPC client, and a flat handle API (`eai_bci/api.h`). See [docs/bci/architecture.md](bci/architecture.md). |
| `accel/` | `eai_accel` (STATIC) | `eai/` | Tensor type, compute graph, backend registry (`eai_accel_register`, `eai_accel_find`, `eai_accel_dispatch`) and a CPU backend. Vulkan, QNN and CoreML backends are compile-time options and are stubs. |
| `formats/` | `eai_formats` (STATIC) | `eai/` | GGUF and ONNX loaders (`eai/gguf.h`, `eai/onnx.h`) and `format_registry.c` (`eai_format_detect`, `eai_format_load`; these two have no public header). |
| `models/` | `eai_models` (STATIC) | `models.h` (directory itself is the include dir) | Static catalog of model descriptions (`eai_model_find`, `eai_model_find_by_tier`, `eai_model_find_best_fit`, `eai_model_list`). |
| `cli/` | `eai` (executable) | — | Command-line front end: `run`, `serve`, `status`, `tools`, `profile`, `config`, `version`, `help`, and with developer tools `bench`, `convert`, `profiler`. |
| `tools/` | none | — | `eai_bench.c`, `eai_convert.c`, `eai_profile.c`. Linked into `eai` only when `EAI_BUILD_TOOLS`, `EAI_BUILD_ACCEL` and `EAI_BUILD_FORMATS` are all ON. `eai_convert.c` is also compiled into the `eai_test_convert` test. |
| `bindings/cpp/` | none (header-only) | — | `eai.hpp` wraps `eai/eai_api.h`, `eai/platform.h`, `eai/accel.h`; `eai_bci.hpp` wraps `eai_bci/api.h`. |
| `bindings/python/` | none | — | ctypes wrappers (`eai`, `eai_bci` packages) that load a shared library at run time. No CMake target in this repository produces that shared library; see `docs/installation.md`. |
| `profiles/` | none | — | Example deployment `profile.yaml` files. See `docs/configuration.md`. |

## CMake targets and link dependencies

All link relationships below are taken from the `target_link_libraries` calls in
each module's `CMakeLists.txt`.

| Target | Built when | Links (visibility) | Compile definitions it adds |
|---|---|---|---|
| `eai_common` | always | `m` PUBLIC on UNIX; `ws2_32` PRIVATE on WIN32; `eipc_c` PUBLIC when `EAI_EIPC_ENABLED` | `EAI_HAS_HOST_SOCKETS` PUBLIC unless `CMAKE_SYSTEM_NAME` is `Generic`; `EAI_EIPC_ENABLED` PUBLIC when that option is ON |
| `eai_platform` | always | `eai_common` PUBLIC; WIN32: `ws2_32 ntdll` PRIVATE; UNIX (not Android) with `EAI_HAL_THREAD`: `pthread` PRIVATE | `EAI_PLATFORM_EOS_ENABLED` PUBLIC when `EAI_PLATFORM_EOS` |
| `eai_min` | `EAI_BUILD_MIN` | `eai_common` PUBLIC; WIN32: `ws2_32` PRIVATE; `llama` PUBLIC if `EAI_LLAMA_CPP` and `find_package(llama)` succeeds | `EAI_LLAMA_CPP_ENABLED` PUBLIC when `EAI_LLAMA_CPP` |
| `eai_framework` | `EAI_BUILD_FRAMEWORK` | `eai_common` PUBLIC; UNIX: `m` PRIVATE; WIN32: `ws2_32` PUBLIC | — |
| `eai_bci` | `EAI_BUILD_BCI` | `eai_common`, `eai_platform` PUBLIC; UNIX: `m` PUBLIC | `EAI_BCI_SIMULATOR_ENABLED`, `EAI_BCI_OPENBCI_ENABLED`, `EAI_BCI_EMOTIV_ENABLED`, `EAI_BCI_MUSE_ENABLED`, `EAI_BCI_TINYML_ENABLED` (PUBLIC, per option) |
| `eai_models` | always | `eai_common` PUBLIC | — |
| `eai_accel` | `EAI_BUILD_ACCEL` | `eai_common` PUBLIC; UNIX: `m` PRIVATE; Apple + CoreML: `-framework Foundation -framework CoreML` PRIVATE | `EAI_ACCEL_VULKAN`, `EAI_ACCEL_COREML`, `EAI_ACCEL_QNN` PUBLIC, per option |
| `eai_formats` | `EAI_BUILD_FORMATS` | `eai_common`, `eai_accel` PUBLIC | — |
| `eai` (CLI) | `EAI_BUILD_CLI` (forced OFF for `Generic` targets) | `eai_common`, `eai_min`, `eai_framework`, `eai_platform` PRIVATE; with tools also `eai_accel`, `eai_formats` (and `m` on UNIX) | `EAI_BUILD_TOOLS` PRIVATE when tools are linked |
| `eai_test_*` | `EAI_BUILD_TESTS` | per test, see `tests/CMakeLists.txt` | `NDEBUG` is stripped for all build types in `tests/` |

Dependency graph of the library targets (arrows point at what a target links):

```mermaid
graph TD
    CLI["eai (CLI)"] --> MIN[eai_min]
    CLI --> FW[eai_framework]
    CLI --> PLAT[eai_platform]
    CLI --> COMMON[eai_common]
    CLI -. "EAI_BUILD_TOOLS" .-> ACCEL[eai_accel]
    CLI -. "EAI_BUILD_TOOLS" .-> FMT[eai_formats]
    MIN --> COMMON
    FW --> COMMON
    PLAT --> COMMON
    BCI[eai_bci] --> COMMON
    BCI --> PLAT
    MODELS[eai_models] --> COMMON
    ACCEL --> COMMON
    FMT --> COMMON
    FMT --> ACCEL
    COMMON -. "EAI_EIPC_ENABLED" .-> EIPC["eipc_c (../eipc/sdk/c)"]
    MIN -. "EAI_LLAMA_CPP" .-> LLAMA["llama (find_package)"]
```

Things the graph makes visible:

- `eai_min` and `eai_framework` do not depend on each other or on `eai_platform`.
  Only `eai_bci` and the CLI link `eai_platform`.
- No library links `eai_accel` except `eai_formats` (and the CLI when tools are
  enabled). The runtime in `eai_min` does not dispatch through `eai_accel`.
- `eai_models` is always built but nothing except `eai_test_models` links it.
- The CLI links `eai_min` and `eai_framework` unconditionally and includes
  `eai_min/eai_min.h` and `eai_fw/eai_framework.h`. Configuring with
  `EAI_BUILD_MIN=OFF` or `EAI_BUILD_FRAMEWORK=OFF` while `EAI_BUILD_CLI=ON`
  configures successfully but fails to compile `cli/src/main.c`. Turn the CLI
  off as well (the Cortex-M presets and the Android CI job do).

### Platform sources actually compiled

`platform/CMakeLists.txt` always compiles `platform.c`, `platform_linux.c`,
`platform_windows.c`, `platform_container.c` and `eai_api_platform.c`; each file
guards its own body with `#ifdef _WIN32` / `__linux__` / `__APPLE__`. HAL sources
are then picked by host type only:

- `WIN32`: `src/hal/windows/{core,memory,thread,fs,net,timer}_windows.c`
- `UNIX` (Linux, macOS, Android): `src/hal/linux/{core,memory,gpio}_linux.c`, `src/hal/posix/timer_posix.c`,
  plus `thread_posix.c` / `fs_posix.c` / `net_posix.c` when `EAI_HAL_THREAD` / `EAI_HAL_FS` / `EAI_HAL_NET` are ON
- neither (bare-metal `Generic` targets): no HAL sources

The directories `src/hal/{android,baremetal,container,freertos,ios,macos,zephyr}`
exist but are not referenced by any CMakeLists.txt, so they are not compiled by
this build. The platform options `EAI_PLATFORM_LINUX`, `_WINDOWS`, `_MACOS`,
`_ANDROID`, `_IOS`, `_ZEPHYR`, `_FREERTOS`, `_BAREMETAL` and `_CONTAINER` are set
or auto-detected in the top-level `CMakeLists.txt` but are only printed in the
configure summary; they add no sources or definitions. Only `EAI_PLATFORM_EOS`
changes the build. See `docs/build-options.md`.

`eai_platform_detect()` (`platform/src/platform.c`) chooses the adapter at run
time: Windows ops on `_WIN32`; Linux ops on `__APPLE__` and `__ANDROID__` (the
source comments say a native adapter does not exist yet); EoS ops when
`EAI_PLATFORM_EOS_ENABLED`; otherwise container ops if
`eai_platform_is_container()` reports a container, else Linux ops.

## Data flow of an agent request (EAI-Min)

This is the path taken by `eai run` with a `min` variant config, and by
`eai serve` for each received intent (`cli/src/main.c`).

```mermaid
sequenceDiagram
    participant CLI as eai CLI (cli/src/main.c)
    participant CFG as eai_config (common)
    participant AG as eai_min_agent (min/src/agent.c)
    participant RT as eai_min_runtime (min/src/runtime.c)
    participant RC as eai_runtime (common runtime_contract)
    participant TR as tool registry (common)
    participant MEM as eai_mem_lite (min)
    CLI->>CFG: eai_config_init / load_profile / load_file
    CLI->>TR: eai_tool_registry_init + eai_tools_register_builtins
    CLI->>RT: eai_min_runtime_create(EAI_RUNTIME_LLAMA_CPP)
    CLI->>RT: eai_min_runtime_load(path, manifest)
    CLI->>AG: eai_min_agent_init(runtime, tools, memory)
    CLI->>AG: eai_min_agent_run(task)
    loop up to max_iterations
        AG->>MEM: eai_mem_lite_get("last_context")
        AG->>RT: eai_min_runtime_infer(prompt)
        RT->>RC: ops->infer (stub, eaim dense model, or llama.cpp)
        alt output starts with "CALL:"
            AG->>TR: eai_tool_find + eai_tool_exec(args)
            Note over AG: tool result or failure is put into the next prompt
        else any other output
            AG->>MEM: eai_mem_lite_set("last_context", output)
        end
    end
    AG-->>CLI: status + eai_min_agent_output()
```

Step by step:

1. **Configuration.** `eai run` calls `eai_config_init()`, applies each
   `--profile NAME` in order through `eai_config_load_profile()` (built-in
   tables in `common/src/config.c`, not the YAML files), then layers every
   `--config FILE` through `eai_config_load_file()`. Any failure exits with
   status 1. Only `variant`, `connectors` and `observability` are read by
   `cmd_run()`; see `docs/configuration.md`.
2. **Tools.** A fresh `eai_tool_registry_t` gets all built-in tools from
   `eai_tools_register_builtins()` (`mqtt.publish`, `device.read_sensor`,
   `http.get` when `EAI_HAS_HOST_SOCKETS` is defined, `preference.set`,
   `preference.get`, `feedback.record`, `model.status`). The config `tools:` list
   is not used to filter this.
3. **Runtime.** `eai_min_runtime_create()` maps `eai_runtime_type_t` to a
   backend: `EAI_RUNTIME_LLAMA_CPP` selects `eai_runtime_llama_ops` only when
   built with `EAI_LLAMA_CPP_ENABLED`; every other case, and llama.cpp without
   that flag, selects `eai_runtime_stub_ops`. The stub backend's `load_model`
   tries to parse the file as a small dense "EAIM" binary model (files up to
   64 MB); if the file is missing or does not parse, it still marks the model
   loaded and `infer` returns the fixed text `[stub] inference result for input`.
   The CLI loads `models/phi-mini-q4.gguf` relative to the working directory.
4. **Agent loop.** `eai_min_agent_run()` iterates up to `task->max_iterations`
   (default `EAI_AGENT_MAX_ITERATIONS` = 10). Each "think" step builds a prompt
   of at most `EAI_AGENT_PROMPT_MAX` (4096) bytes from the goal, the registered
   tool names, the previous tool result, `last_context` from memory, up to 10
   preferences and a feedback summary (when `eai_min_agent_set_adaptive()` was
   called), and calls `eai_min_runtime_infer()`. Output beginning with
   `CALL:<tool>(<k>=<v>, ...)` is parsed and executed with `eai_tool_exec()`; the
   outcome ("Tool X returned: ..." or "Tool X failed: <code>") is fed into the
   next prompt. Any other output finishes the run and is stored in memory under
   `last_context`. Reaching the iteration limit returns `EAI_OK` with state
   `EAI_AGENT_DONE`.
5. **Result.** The caller reads `eai_min_agent_output()` (the 4096-byte
   `last_output` buffer).

Not on this path: `eai_min_router_*` (local/cloud routing, plain-HTTP cloud
inference only, HTTPS refused with `EAI_ERR_UNSUPPORTED`) is a separate API
that the agent does not call, and the config `mode`/`cloud_fallback` settings
are not wired to it. The agent's argument parser uses function-level `static`
buffers, so `eai_min_agent_run()` is not thread-safe across agents as observed.

## Data flow of a framework request (EAI-Framework)

With a `framework` variant config, `cmd_run()`:

1. creates an `eai_fw_runtime_manager_t` and adds `eai_runtime_stub_ops` (the
   stub backend from `eai_min`, linked into the CLI);
2. creates an `eai_fw_connector_mgr_t` and adds one connector per recognised
   name in `cfg->connectors` (`mqtt`, `opcua`, `modbus`, `can`; others are
   ignored), then calls `eai_fw_conn_connect_all(&conn_mgr, NULL, 0)`;
3. initialises the policy engine and observability (`cfg->observability`);
4. initialises an orchestrator with `eai_fw_orch_init()` and prints counts.

The CLI does not load or run a workflow; it disconnects and exits. A program
that does load one with `eai_fw_orch_load_workflow()` and `eai_fw_orch_run()`
gets this per-step behaviour (`framework/src/orchestrator.c`): a
`eai_fw_policy_check()` with subject `"orchestrator"` and operation `"exec"`
(deny returns `EAI_ERR_PERMISSION`), then by step type an inference through
`eai_fw_rtmgr_infer()` (the `text` parameter becomes the input; the output is
discarded), a tool call, or a connector read/write.

## Where the eIPC integration sits

eIPC is the transport between ENI (neural interface side) and eAI. It is off by
default and controlled by one option, `EAI_EIPC_ENABLED`.

- **Build wiring.** When ON, the top-level `CMakeLists.txt` runs
  `add_subdirectory(../eipc/sdk/c ... EXCLUDE_FROM_ALL)`, so the eIPC C SDK must
  be checked out as a sibling directory named `eipc` next to the eAI checkout
  (the `build-eipc` CI job in `.github/workflows/ci.yml` does this with a pinned
  commit). `common/CMakeLists.txt` then adds `src/eipc_listener.c`, defines
  `EAI_EIPC_ENABLED` PUBLIC and links `eipc_c` PUBLIC. Because the definition is
  PUBLIC on `eai_common`, every target linking it sees it.
- **Server side (`eai_common`).** `eai/eipc_listener.h` declares
  `eai_eipc_listener_t` and `eai_eipc_listener_init/start/accept/receive_intent/send_ack/receive_chat/send_chat_response/close/stats`
  only under `#ifdef EAI_EIPC_ENABLED`. They wrap the SDK's `eipc_server_*`
  calls; `start` requires an HMAC key; `receive_intent` accepts only
  `EIPC_MSG_INTENT` messages and `receive_chat` only `EIPC_MSG_CHAT`, returning
  `EAI_ERR_PROTOCOL` otherwise. One client connection at a time.
- **CLI.** `eai serve --port PORT --hmac-key KEY` (port default `9090`, key
  required) listens on `127.0.0.1:PORT`, accepts one client, and for each intent
  runs an EAI-Min agent with goal `Execute neural intent: <intent> (confidence: <c>)`,
  sends an `"ok"` ack and resets the agent. It exits on the first receive error.
  Without the option, `eai serve` prints `EIPC not enabled. Rebuild with -DEAI_EIPC_ENABLED=ON`
  and returns 1.
- **BCI client side (`eai_bci`).** `bci/src/bci_eipc.c` (always in the source
  list, body compiled only under `EAI_EIPC_ENABLED`) implements
  `eai_bci_eipc_*` over its own raw TCP sockets with a small custom header, not
  over the eIPC SDK. It defaults to port 9100 and falls back to an offline mode
  when resolving or connecting fails.

```mermaid
graph LR
    ENI["ENI / eIPC client"] -- "eIPC (HMAC)" --> L["eai_eipc_listener (eai_common)"]
    L --> S["eai serve loop (cli)"]
    S --> A["eai_min_agent"]
    BCI["eai_bci pipeline"] -- "raw TCP, port 9100" --> X["remote endpoint"]
```

## Flat C API and bindings

`common/include/eai/eai_api.h` is described as the stable flat API with
`EAI_API` export macros. Implementation status as observed:

- `eai_version*`, `eai_api_status_str` — implemented in `common/src/eai_api.c`.
- `eai_api_platform_*` — implemented in `platform/src/eai_api_platform.c`.
- `eai_api_accel_count` — returns 0; `eai_api_accel_get_name` is in the same file.
- `eai_api_runtime_create/load_model/infer/destroy` — declared, but no source
  file defines them; calling them fails to link.

`EAI_API` expands to `__declspec(dllexport)` only when `EAI_BUILD_DLL` is
defined, which no CMakeLists.txt does, and every library is built STATIC.

## Limitations

- Accelerator backends other than CPU are stubs, and `eai_accel_dispatch()`
  executes on the CPU backend.
- ONNX and TFLite runtime types fall back to the stub runtime; llama.cpp is real
  only with `EAI_LLAMA_CPP=ON` and an external llama.cpp package.
- BCI Emotiv and Muse adapters are acquisition stubs and are deliberately not
  selectable by name in `eai_bci_create()`; the TinyML decoder has no
  implementation.
- `cmake --install` installs only `eai_common`, `eai_platform`, `eai_accel`,
  `eai_formats` and their headers; see `docs/installation.md`.
