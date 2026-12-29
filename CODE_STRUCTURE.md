# EAI Code Structure Guide

> Developer reference for the AI Layer codebase: how each module is laid out, how the modules connect, and how to extend them.

This guide describes the tree as it is in the repository. Where code is a stub, a simulation or not wired into the build, the guide says so. Signatures are quoted from the headers; when in doubt, the header is authoritative.

---

## Table of Contents

1. [Project Layout](#project-layout)
2. [Build System](#build-system)
3. [Common Layer](#common-layer)
4. [EAI-Min](#eai-min)
5. [EAI-Framework](#eai-framework)
6. [Platform Adapters](#platform-adapters)
7. [Accelerator Module](#accelerator-module)
8. [Model Formats](#model-formats)
9. [Model Catalog](#model-catalog)
10. [EAI-BCI](#eai-bci)
11. [CLI](#cli)
12. [Developer Tools](#developer-tools)
13. [Language Bindings](#language-bindings)
14. [Profiles](#profiles)
15. [Tests](#tests)
16. [Data Flow Diagrams](#data-flow-diagrams)
17. [Extension Guide](#extension-guide)
18. [Key Design Patterns](#key-design-patterns)
19. [Adaptive / Personalized AI Module](#adaptive--personalized-ai-module)
20. [Resource Limits Summary](#resource-limits-summary)

---

## Project Layout

Only source, build and test files are shown. Repository-process documents (`CLAUDE.md`, `AGENTS.md`, `VERIFY.md`, `.ai/` and similar), packaging files (`conanfile.py`, `vcpkg.json`, `Dockerfile`, `docker-compose.yml`), CI scripts under `ci/`, workflows under `.github/workflows/` and `docs/` are not listed in detail.

```
eAI/
├── CMakeLists.txt                 # Root build: options, platform auto-detect, subdirectories, install
├── CMakePresets.json
├── README.md                      # Architecture overview and design philosophy
├── CODE_STRUCTURE.md              # This file
├── run_all_tests.py               # Runs pytest over tests/unit, functional, performance, simulation
│
├── common/                        # Shared contracts, types, tools (used by every module)
│   ├── CMakeLists.txt             # Builds libeai_common.a
│   ├── include/eai/
│   │   ├── common.h               # Umbrella include + EAI_VERSION_* macros
│   │   ├── types.h                # eai_status_t, eai_variant_t, eai_mode_t, eai_log_level_t, eai_kv_t, eai_buffer_t
│   │   ├── config.h               # eai_config_t, file and profile loading
│   │   ├── log.h                  # eai_log_write() + EAI_LOG_*() macros
│   │   ├── manifest.h             # Model manifest: name, kind, runtime, footprint, arch, hash
│   │   ├── runtime_contract.h     # Runtime ops vtable, inference and training I/O
│   │   ├── tool.h                 # Tool interface and registry
│   │   ├── tools_builtin.h        # Built-in tool registration
│   │   ├── security.h             # Permission set: grant, check, trailing-* wildcards
│   │   ├── adaptive.h             # Preference store, feedback ring, training buffer, adaptive config
│   │   ├── eai_api.h              # Exported "stable C API" (EAI_API) for bindings
│   │   └── eipc_listener.h        # EIPC listener (ENI -> EAI), only built with EAI_EIPC_ENABLED
│   └── src/
│       ├── config.c               # Config init, line-based YAML subset parser, built-in profile presets
│       ├── log.c                  # Coloured, timestamped logging (stderr by default)
│       ├── manifest.c             # key: value manifest parser + validator
│       ├── runtime_contract.c     # eai_status_str() + eai_runtime_* dispatch
│       ├── tool_registry.c        # Tool registration, lookup, execution, listing
│       ├── tools_builtin.c        # 7 built-in tools (http.get only with host sockets)
│       ├── security.c             # Permission grant/check
│       ├── adaptive.c             # Preference/feedback/training stores + persistence
│       ├── eai_api.c              # eai_version*(), eai_api_status_str()
│       └── eipc_listener.c        # Compiled only when EAI_EIPC_ENABLED=ON
│
├── min/                           # EAI-Min: lightweight single-agent runtime
│   ├── CMakeLists.txt             # Builds libeai_min.a (links eai_common)
│   ├── include/eai_min/
│   │   ├── eai_min.h              # Umbrella include
│   │   ├── runtime.h              # eai_min_runtime_t wrapper; eai_runtime_stub_ops
│   │   ├── runtime_llama.h        # llama.cpp backend ops (EAI_LLAMA_CPP=ON only)
│   │   ├── agent.h                # Agent loop with CALL: tool calling
│   │   ├── router.h               # Local / cloud / auto routing + plain-HTTP cloud call
│   │   ├── memory_lite.h          # 128-entry KV memory with eviction + persistence
│   │   ├── security_lite.h        # Audit log, input sanitising, boot/model checks
│   │   ├── observability_lite.h   # Counters, latency tracker, health status
│   │   ├── sensor.h               # Sensor registry with calibration and filtering
│   │   ├── update.h               # Model/firmware update prepare/verify/apply/rollback
│   │   ├── compression.h          # Quantisation recommendations and size estimates
│   │   └── power.h                # Battery/thermal power-state management
│   └── src/
│       ├── runtime.c              # "EAIM" dense-model loader, stub backend, wrapper
│       ├── runtime_llama.c        # Compiled only when EAI_LLAMA_CPP=ON
│       ├── agent.c, router.c, memory_lite.c, security_lite.c, observability_lite.c,
│       └── sensor.c, update.c, compression.c, power.c
│
├── framework/                     # EAI-Framework: multi-runtime industrial stack
│   ├── CMakeLists.txt             # Builds libeai_framework.a (links eai_common)
│   ├── include/eai_fw/
│   │   ├── eai_framework.h        # Umbrella include (does NOT include ekf.h)
│   │   ├── runtime_manager.h      # Up to 8 runtimes
│   │   ├── orchestrator.h         # Workflow engine
│   │   ├── connector.h            # Connector vtable + manager
│   │   ├── memory.h               # Namespaced memory with TTL + GC
│   │   ├── policy.h               # ALLOW/DENY/AUDIT rules
│   │   ├── observability.h        # Counters/gauges + trace spans
│   │   ├── adaptive.h             # Adaptive training engine
│   │   ├── federated.h            # Federated-learning round bookkeeping
│   │   ├── update_manager.h       # A/B update state machine
│   │   ├── secure_boot.h          # Boot-chain / key / attestation records (development stub)
│   │   ├── supply_chain.h         # SBOM component tracking
│   │   ├── sensor_fusion.h        # Multi-source fusion groups
│   │   ├── ekf.h                  # Small extended Kalman filter (n <= 6)
│   │   ├── network_security.h     # Certificate / session / key-rotation records
│   │   └── guardrails.h           # Input/output pattern rules, rate limit, kill switch
│   └── src/
│       ├── runtime_manager.c, orchestrator.c, memory.c, policy.c, observability.c
│       ├── connector_mqtt.c       # MQTT 3.1.1 over TCP
│       ├── connector_opcua.c      # OPC-UA: Experimental, TCP HEL/ACK handshake only
│       ├── connector_modbus.c     # Modbus TCP
│       ├── connector_can.c        # CAN (SocketCAN on Linux) + the connector manager
│       └── adaptive.c, federated.c, update_manager.c, secure_boot.c, supply_chain.c,
│           sensor_fusion.c, ekf.c, network_security.c, guardrails.c
│
├── platform/                      # OS adapters
│   ├── CMakeLists.txt             # Builds libeai_platform.a
│   ├── include/eai/
│   │   ├── platform.h             # Legacy flat vtable + composed HAL struct
│   │   └── hal_core.h, hal_memory.h, hal_gpio.h, hal_thread.h,
│   │       hal_fs.h, hal_net.h, hal_timer.h, hal_accel.h
│   └── src/
│       ├── platform.c             # init / init_hal / detect / shutdown
│       ├── platform_linux.c       # Linux (and macOS fallback) flat ops
│       ├── platform_windows.c     # Windows flat ops
│       ├── platform_container.c   # Container flat ops + eai_platform_is_container()
│       ├── platform_eos.c         # EoS flat ops (EAI_PLATFORM_EOS=ON only)
│       ├── eai_api_platform.c     # eai_api_platform_*(), eai_api_accel_*()
│       └── hal/{linux,posix,windows,macos,android,ios,container,zephyr,freertos,baremetal}/
│
├── accel/                         # Tensors, compute graph, accelerator backends
│   ├── include/eai/accel.h
│   └── src/ tensor.c, accel.c, backend_cpu.c, backend_vulkan.c, backend_qnn.c, backend_coreml.m
│
├── formats/                       # Model file loaders
│   ├── include/eai/ gguf.h, onnx.h
│   └── src/ gguf_loader.c, onnx_loader.c, format_registry.c
│
├── models/                        # Static model catalog
│   └── models.h, models.c
│
├── bci/                           # EAI-BCI brain-computer interface
│   ├── include/eai_bci/ eai_bci.h, types.h, api.h, config.h, decoder.h, device.h,
│   │                    device_manager.h, eipc.h, output.h, pipeline.h, plugin.h, signal.h
│   └── src/ api.c, bci_config.c, bci_eipc.c, bci_internal.h, connector_bci.c, decoder_snn.c,
│            decoder_threshold.c, device_emotiv.c, device_manager.c, device_muse.c,
│            device_openbci.c, device_simulator.c, output_gpio.c, output_log.c,
│            pipeline.c, plugin_registry.c, signal.c
│
├── cli/
│   ├── CMakeLists.txt             # Builds the `eai` executable
│   └── src/main.c
│
├── tools/                         # Linked into `eai` only with EAI_BUILD_TOOLS=ON
│   ├── bench/eai_bench.c
│   ├── convert/eai_convert.c
│   └── profile/eai_profile.c
│
├── bindings/
│   ├── cpp/ eai.hpp, eai_bci.hpp
│   └── python/ eai/, eai_bci/, pyproject.toml, setup.py
│
├── cmake/                         # Toolchain files (cmake/toolchains/*.cmake, cmake/toolchain-arm-cortex-m4.cmake)
│
├── profiles/                      # Deployment presets (YAML)
│   ├── smart-camera/profile.yaml
│   ├── industrial-gateway/profile.yaml
│   ├── robot-controller/profile.yaml
│   ├── mobile-edge/profile.yaml
│   ├── adaptive-edge/profile.yaml
│   └── bci-assistive/profile.yaml
│
└── tests/                         # C unit tests (CTest) + Python test suites
    ├── CMakeLists.txt
    ├── test_*.c, test_net_util.h, test_cli_run_options.cmake
    └── unit/, functional/, performance/, simulation/   # pytest
```

---

## Build System

The project uses **CMake** (minimum 3.16) targeting **C11** (`project(EAI VERSION 0.2.0 LANGUAGES C)`).

### Build Options (root `CMakeLists.txt`)

| Option                    | Default | Effect observed in the build files |
|---------------------------|---------|-------------------------------------|
| `EAI_BUILD_MIN`           | ON      | Adds `min/` |
| `EAI_BUILD_FRAMEWORK`     | ON      | Adds `framework/` |
| `EAI_BUILD_BCI`           | ON      | Adds `bci/` |
| `EAI_BUILD_CLI`           | ON      | Adds `cli/` (forced OFF when `CMAKE_SYSTEM_NAME` is `Generic`) |
| `EAI_BUILD_TESTS`         | OFF     | `enable_testing()` + adds `tests/` |
| `EAI_BUILD_ACCEL`         | ON      | Adds `accel/` |
| `EAI_BUILD_FORMATS`       | ON      | Adds `formats/` |
| `EAI_BUILD_TOOLS`         | OFF     | Links `tools/*` into `eai` (also needs ACCEL and FORMATS) |
| `EAI_BUILD_SHARED`        | OFF     | Declared only; no target uses it |
| `EAI_BUILD_ADAPTIVE`      | ON      | Declared only; no target uses it |
| `EAI_LLAMA_CPP`           | OFF     | Adds `min/src/runtime_llama.c`, defines `EAI_LLAMA_CPP_ENABLED`, links `llama` if found |
| `EAI_EIPC_ENABLED`        | OFF     | Adds `../eipc/sdk/c` (sibling checkout), compiles `common/src/eipc_listener.c`, defines `EAI_EIPC_ENABLED` |
| `EAI_PLATFORM_EOS`        | OFF     | Adds `platform/src/platform_eos.c`, defines `EAI_PLATFORM_EOS_ENABLED` |
| `EAI_PLATFORM_LINUX`      | ON      | Only reported in the status message |
| `EAI_PLATFORM_WINDOWS`    | OFF     | Only reported in the status message |
| `EAI_PLATFORM_CONTAINER`  | OFF     | Only reported in the status message |
| `EAI_PLATFORM_MACOS`, `EAI_PLATFORM_ANDROID`, `EAI_PLATFORM_IOS`, `EAI_PLATFORM_ZEPHYR`, `EAI_PLATFORM_FREERTOS`, `EAI_PLATFORM_BAREMETAL` | OFF | Not used by any `CMakeLists.txt` to select sources, and not passed as compile definitions |
| `EAI_ACCEL_VULKAN`, `EAI_ACCEL_QNN` | OFF | Add the matching `accel/src/backend_*.c`, define the macro |
| `EAI_ACCEL_COREML`        | OFF     | Adds `backend_coreml.m` (Apple only) |

Sub-directory options: `EAI_HAL_THREAD`, `EAI_HAL_FS`, `EAI_HAL_NET` (all ON, `platform/CMakeLists.txt`, UNIX only) and `EAI_BCI_SIMULATOR` (ON), `EAI_BCI_OPENBCI`, `EAI_BCI_EMOTIV`, `EAI_BCI_MUSE`, `EAI_BCI_TINYML` (OFF) in `bci/CMakeLists.txt`.

Auto-detection in the root file: `WIN32` turns LINUX off and WINDOWS on; `APPLE` turns MACOS on and enables `OBJC`; `ANDROID` turns ANDROID on; `CMAKE_SYSTEM_NAME STREQUAL "Generic"` turns BAREMETAL on and the CLI off. Platform HAL sources are actually chosen in `platform/CMakeLists.txt` by `WIN32` / `UNIX`, not by these options (see [Platform Adapters](#platform-adapters)).

`eai_common` defines `EAI_HAS_HOST_SOCKETS` (PUBLIC) on every system except `Generic`; socket code in `tools_builtin.c` and elsewhere is gated on it.

### Library Dependency Graph

```
eai (executable)  ──→ eai_common, eai_min, eai_framework, eai_platform
                      (+ eai_accel, eai_formats when EAI_BUILD_TOOLS)
eai_min        ──→ eai_common
eai_framework  ──→ eai_common
eai_platform   ──→ eai_common
eai_accel      ──→ eai_common
eai_formats    ──→ eai_common, eai_accel
eai_models     ──→ eai_common
eai_bci        ──→ eai_common, eai_platform
```

Install rules export `eai_common`, `eai_platform` and, when built, `eai_accel` and `eai_formats` as `eai::` targets.

### Quick Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure   # needs -DEAI_BUILD_TESTS=ON
```

### Cross-compile

Toolchain files live in `cmake/toolchains/` (Android NDK, ARM Cortex-A Linux, Cortex-M0+/M4/M7/M33, iOS, RISC-V 32) plus `cmake/toolchain-arm-cortex-m4.cmake`:

```bash
cmake -S . -B build-a64 -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/toolchain-arm-cortex-a-linux.cmake
cmake --build build-a64
```

---

## Common Layer

**Library**: `libeai_common.a`
**Headers**: `common/include/eai/`

The foundation every other module links against.

### types.h — Core Types

```c
eai_status_t    // EAI_OK, EAI_ERR_NOMEM, EAI_ERR_INVALID, EAI_ERR_NOT_FOUND, EAI_ERR_IO,
                // EAI_ERR_TIMEOUT, EAI_ERR_PERMISSION, EAI_ERR_RUNTIME, EAI_ERR_CONNECT,
                // EAI_ERR_PROTOCOL, EAI_ERR_CONFIG, EAI_ERR_UNSUPPORTED, EAI_ERR_LEARNING,
                // EAI_ERR_ADAPTER, EAI_ERR_STALE_MODEL, EAI_ERR_RESOURCE_BUDGET,
                // EAI_ERR_BCI_SIGNAL, EAI_ERR_BCI_CALIBRATION, EAI_ERR_BCI_DECODE,
                // EAI_ERR_PLATFORM, EAI_ERR_ACCEL, EAI_ERR_FORMAT, EAI_ERR_DELEGATE,
                // EAI_ERR_NOT_IMPLEMENTED, EAI_ERR_HW_UNAVAILABLE, EAI_ERR_SIGNATURE
eai_variant_t   // EAI_VARIANT_MIN, EAI_VARIANT_FRAMEWORK
eai_mode_t      // EAI_MODE_LOCAL, EAI_MODE_CLOUD, EAI_MODE_HYBRID
eai_log_level_t // EAI_LVL_TRACE, EAI_LVL_DEBUG, EAI_LVL_INFO, EAI_LVL_WARN, EAI_LVL_ERROR, EAI_LVL_FATAL
eai_kv_t        // { const char *key; const char *value; }
eai_buffer_t    // { uint8_t *data; size_t len; size_t cap; }

const char *eai_status_str(eai_status_t status);   // declared here, defined in runtime_contract.c
```

`common.h` includes `types.h`, `config.h`, `log.h`, `manifest.h`, `tool.h`, `security.h`, `runtime_contract.h` and `eai_api.h`, and defines `EAI_VERSION_MAJOR` 0, `EAI_VERSION_MINOR` 2, `EAI_VERSION_PATCH` 0, `EAI_VERSION_STRING` `"0.2.0"`. It does not include `tools_builtin.h` or `adaptive.h` directly (`config.h` pulls in `adaptive.h`).

### config.h / config.c — Configuration System

```c
eai_status_t eai_config_init(eai_config_t *cfg);
eai_status_t eai_config_load_file(eai_config_t *cfg, const char *path);
eai_status_t eai_config_load_profile(eai_config_t *cfg, const char *profile_name);
void         eai_config_dump(const eai_config_t *cfg);
void         eai_config_free(eai_config_t *cfg);
```

```c
eai_config_t cfg;
eai_config_init(&cfg);                               // EAI_VARIANT_MIN, EAI_MODE_LOCAL, no lists
eai_config_load_profile(&cfg, "industrial-gateway"); // built-in preset (resets cfg first)
eai_config_load_file(&cfg, "config.yaml");           // layers file settings on top
eai_config_dump(&cfg);                               // print to stdout
eai_config_free(&cfg);                               // strings in cfg are heap copies
```

`eai_config_t` holds `variant`, `mode`, `runtime_single.provider`, `runtime_multi.providers[EAI_CONFIG_MAX_PROVIDERS]`, `tools[EAI_CONFIG_MAX_TOOLS]` (32), `connectors[EAI_CONFIG_MAX_CONNECTORS]` (16), `policy.cloud_fallback`, `observability` and `adaptive` (`eai_adaptive_config_t`).

**File parser.** `eai_config_load_file` is a line-based subset of YAML, not a YAML parser. Indentation is ignored. It recognises `variant:`, `mode:` (`local`, `cloud`, `hybrid`; `local-first` maps to `EAI_MODE_LOCAL`), `provider:`, `cloud_fallback:`, `observability:`, list headers `tools:`, `connectors:`, `providers:` / `runtimes:` followed by `- item` lines, and the literal dotted keys `adaptive.enabled:`, `adaptive.learning_rate:`, `adaptive.lora_rank:`, `adaptive.preference_decay_days:`, `adaptive.max_training_memory_mb:`, `adaptive.train_during_idle:`. Every other key is ignored. Returns `EAI_ERR_IO` if the file cannot be opened.

**Profile presets** are hardcoded in `config.c` (the YAML files in `profiles/` are not read by `eai_config_load_profile`). An unknown name returns `EAI_ERR_NOT_FOUND` and leaves `cfg` untouched.

| Profile              | Variant   | Mode  | Runtimes              | Connectors         | Tools                                      |
|----------------------|-----------|-------|-----------------------|--------------------|---------------------------------------------|
| `smart-camera`       | framework | local | onnxruntime           | —                  | device.read_sensor, http.get                |
| `industrial-gateway` | framework | local | onnxruntime, llama.cpp| mqtt, opcua, modbus| mqtt.publish, device.read_sensor, http.get  |
| `robot-controller`   | framework | local | onnxruntime, tflite   | can, mqtt          | device.read_sensor, mqtt.publish            |
| `mobile-edge`        | min       | hybrid| llama.cpp (single)    | —                  | http.get, device.read_sensor                |
| `adaptive-edge`      | framework | hybrid| llama.cpp             | mqtt               | device.read_sensor, http.get, mqtt.publish, preference.set, preference.get, feedback.record, model.status |
| `bci-assistive`      | min       | local | —                     | —                  | —                                           |

Observability is on for every preset except `mobile-edge`. `adaptive-edge` also enables the adaptive settings (learning and preferences on, learning rate 0.0001, LoRA rank 8, 30-day preference decay, 512 MB training budget, idle training, 100 steps per cycle). No preset sets `cloud_fallback`.

### log.h / log.c — Logging

```c
void            eai_log_set_level(eai_log_level_t level);
eai_log_level_t eai_log_get_level(void);
void            eai_log_set_output(FILE *fp);
FILE           *eai_log_get_output(void);
void            eai_log_write(eai_log_level_t level, const char *module, const char *fmt, ...);
// EAI_LOG_TRACE / DEBUG / INFO / WARN / ERROR / FATAL(mod, ...) wrap eai_log_write()
```

```c
EAI_LOG_INFO("my-module", "connected to %s:%d", host, port);
// Output: 14:32:01 [INFO] my-module: connected to localhost:1883

eai_log_set_level(EAI_LVL_DEBUG);   // default threshold is EAI_LVL_INFO
eai_log_set_output(log_file);       // default is stderr
```

Each line carries ANSI colour codes (TRACE gray, DEBUG cyan, INFO green, WARN yellow, ERROR red, FATAL magenta) and a reset, even when redirected to a file. The level and output are process globals with no locking.

### manifest.h / manifest.c — Model Manifest

```c
eai_status_t eai_manifest_load(eai_model_manifest_t *m, const char *path);
eai_status_t eai_manifest_validate(const eai_model_manifest_t *m);
void         eai_manifest_print(const eai_model_manifest_t *m);
```

| Field              | Type                       | Description                          |
|--------------------|----------------------------|--------------------------------------|
| `name`             | `char[64]`                 | Model name (e.g. "phi-mini-q4")      |
| `kind`             | `eai_model_kind_t`         | LLM, VISION, ANOMALY, CLASSIFICATION, CUSTOM |
| `runtime`          | `eai_runtime_type_t`       | LLAMA_CPP, ONNX, TFLITE, CUSTOM      |
| `version`          | `char[16]`                 | Version string                       |
| `inputs` / `outputs` | `const char *[8]` + counts | I/O names                          |
| `footprint`        | `eai_footprint_t {ram_mb, storage_mb}` | Memory requirements      |
| `compat_arch`      | `eai_arch_t[4]` + count    | ARM64, X86_64, RISCV64, ARM32        |
| `hash`             | `char[72]`                 | Integrity hash string (`sha256:...`) |
| `finetune_capable`, `train_ram_mb`, `adapter_hash` | | Adaptive-training metadata  |

### runtime_contract.h / runtime_contract.c — Runtime Abstraction

The vtable that lets inference backends be swapped. It has five required-in-practice operations and five optional training operations (NULL means unsupported).

```c
typedef struct {
    const char *name;
    eai_status_t (*init)(eai_runtime_t *rt);
    eai_status_t (*load_model)(eai_runtime_t *rt, const eai_model_manifest_t *manifest, const char *model_path);
    eai_status_t (*infer)(eai_runtime_t *rt, const eai_inference_input_t *in, eai_inference_output_t *out);
    eai_status_t (*unload_model)(eai_runtime_t *rt);
    void         (*shutdown)(eai_runtime_t *rt);
    /* Adaptive training ops (nullable — NULL means not supported) */
    eai_status_t (*load_adapter)(eai_runtime_t *rt, const char *adapter_path);
    eai_status_t (*unload_adapter)(eai_runtime_t *rt);
    eai_status_t (*train_step)(eai_runtime_t *rt, const eai_training_input_t *in, eai_training_output_t *out);
    eai_status_t (*save_checkpoint)(eai_runtime_t *rt, const char *path);
    eai_status_t (*get_training_state)(eai_runtime_t *rt, eai_training_state_t *state);
} eai_runtime_ops_t;

struct eai_runtime_s { const eai_runtime_ops_t *ops; void *ctx; bool loaded; eai_model_manifest_t manifest; };
```

```c
eai_runtime_t rt;
eai_runtime_init(&rt, &eai_runtime_stub_ops);    // stub backend lives in min/src/runtime.c
eai_runtime_load(&rt, &manifest, "model.eaim");  // unloads any previous model first
eai_runtime_infer(&rt, &input, &output);         // EAI_ERR_RUNTIME if not loaded
eai_runtime_unload(&rt);
eai_runtime_shutdown(&rt);
```

Also declared: `eai_runtime_load_adapter`, `eai_runtime_unload_adapter`, `eai_runtime_train_step`, `eai_runtime_save_checkpoint`, `eai_runtime_get_training_state`. See [docs/track1/runtime-api.md](docs/track1/runtime-api.md) for the per-function error codes.

**Inference and training I/O**:

```
eai_inference_input_t:   text (const char *), text_len, binary (const void *), binary_len
eai_inference_output_t:  text (char[4096]), text_len, confidence (float), tokens_used, latency_ms
eai_training_input_t:    input_text, target_text, learning_rate, lora_rank
eai_training_output_t:   loss, tokens_processed, step_number, latency_ms, memory_used_mb
eai_training_state_t:    total_steps, current_loss, adapter_loaded, adapter_path[256], memory_used_mb
```

### tool.h / tool_registry.c — Tool Interface

```c
eai_status_t eai_tool_registry_init(eai_tool_registry_t *reg);
eai_status_t eai_tool_register(eai_tool_registry_t *reg, const eai_tool_t *tool);
eai_tool_t  *eai_tool_find(eai_tool_registry_t *reg, const char *name);
eai_status_t eai_tool_exec(eai_tool_t *tool, const eai_kv_t *args, int arg_count, eai_tool_result_t *result);
void         eai_tool_registry_list(const eai_tool_registry_t *reg);
```

`eai_tool_t` has a fixed `char name[EAI_TOOL_NAME_MAX]` (64), so it is filled with `strncpy`, not a designated initializer:

```c
eai_tool_t tool = {0};
strncpy(tool.name, "mqtt.publish", EAI_TOOL_NAME_MAX - 1);
tool.description      = "Publish message to MQTT topic";
tool.params[0]        = (eai_tool_param_t){"topic",   EAI_PARAM_STRING, true};
tool.params[1]        = (eai_tool_param_t){"payload", EAI_PARAM_STRING, true};
tool.params[2]        = (eai_tool_param_t){"qos",     EAI_PARAM_INT,    false};
tool.param_count      = 3;
tool.permissions[0]   = "mqtt:write";
tool.permission_count = 1;
tool.exec             = my_mqtt_publish_fn;   // eai_tool_exec_fn

eai_tool_registry_t reg;
eai_tool_registry_init(&reg);
eai_tool_register(&reg, &tool);               // copies the struct

eai_tool_t *t = eai_tool_find(&reg, "mqtt.publish");
eai_tool_result_t result;                     // { char data[4096]; size_t len; eai_status_t status; }
eai_tool_exec(t, args, arg_count, &result);
```

Limits: `EAI_TOOL_REGISTRY_MAX` 64 tools, `EAI_TOOL_MAX_PARAMS` 16, `EAI_TOOL_MAX_PERMISSIONS` 8. Parameter types: `EAI_PARAM_STRING`, `_INT`, `_FLOAT`, `_BOOL`, `_BYTES`.

### tools_builtin.h / tools_builtin.c — Built-in Tools

```c
eai_status_t eai_tools_register_builtins(eai_tool_registry_t *reg);
eai_status_t eai_tool_mqtt_publish_register(eai_tool_registry_t *reg);
eai_status_t eai_tool_device_read_sensor_register(eai_tool_registry_t *reg);
eai_status_t eai_tool_http_get_register(eai_tool_registry_t *reg);
```

`eai_tools_register_builtins` registers seven tools (six when `EAI_HAS_HOST_SOCKETS` is not defined, because `http.get` is skipped). Only the three tools above have public per-tool registration functions; the other four are `static`.

| Tool                 | Required | Optional | Permission       | Actual behaviour |
|----------------------|----------|----------|------------------|------------------|
| `mqtt.publish`       | topic, payload | qos | mqtt:write     | Logs the call and returns `{"status":"published",...}`; it does not contact a broker |
| `device.read_sensor` | sensor_id | type    | sensor:read      | Returns a pseudo-random value `23.5 + (rand()%100)/10` with unit "C"; no hardware read |
| `http.get`           | url      | timeout  | network:http     | Real plain-HTTP GET over a TCP socket; `https://` returns `EAI_ERR_UNSUPPORTED`; `timeout` is parsed but unused |
| `preference.set`     | key, value | —      | preference:write | Logs and returns `{"status":"stored",...}`; nothing is stored |
| `preference.get`     | key      | —        | preference:read  | Always returns `{"value":null,"found":false}` |
| `feedback.record`    | score    | context  | feedback:write   | Logs and echoes the score; nothing is recorded |
| `model.status`       | —        | —        | model:read       | Returns a fixed `{"model":"unknown","adapter_loaded":false,"training_steps":0}` |

### security.h / security.c — Permission Model

```c
eai_status_t eai_security_ctx_init(eai_security_ctx_t *ctx, const char *identity);
eai_status_t eai_security_grant(eai_security_ctx_t *ctx, const char *permission);
bool         eai_security_check(const eai_security_ctx_t *ctx, const char *permission);
bool         eai_security_check_tool(const eai_security_ctx_t *ctx,
                                     const char **required_perms, int count);
```

```c
eai_security_ctx_t ctx;
eai_security_ctx_init(&ctx, "agent-0");
eai_security_grant(&ctx, "sensor:*");       // trailing '*' wildcard
eai_security_grant(&ctx, "mqtt:write");

eai_security_check(&ctx, "sensor:read");    // true  (wildcard match)
eai_security_check(&ctx, "mqtt:write");     // true  (exact match)
eai_security_check(&ctx, "mqtt:admin");     // false

const char *perms[] = { "sensor:read" };
eai_security_check_tool(&ctx, perms, 1);    // true
```

Up to `EAI_PERM_MAX` (32) grants; `eai_security_grant` returns `EAI_ERR_NOMEM` when full. Checks fail closed on NULL or invalid arguments. Granted strings are stored as pointers, not copied.

### adaptive.h / adaptive.c

See [Adaptive / Personalized AI Module](#adaptive--personalized-ai-module).

### eai_api.h / eai_api.c — Exported C API

Functions marked `EAI_API` (`__declspec(dllexport/dllimport)` on Windows when `EAI_BUILD_DLL` / `EAI_USE_DLL` is defined, `visibility("default")` elsewhere):

| Function | Defined in | Notes |
|----------|-----------|-------|
| `eai_version`, `eai_version_major/minor/patch` | `common/src/eai_api.c` | |
| `eai_api_status_str` | `common/src/eai_api.c` | |
| `eai_api_platform_detect/get_info/get_memory/shutdown` | `platform/src/eai_api_platform.c` | Thin wrappers over `eai_platform_*` |
| `eai_api_accel_count` | `platform/src/eai_api_platform.c` | Always returns 0 |
| `eai_api_accel_get_name` | `platform/src/eai_api_platform.c` | Always returns `EAI_ERR_NOT_IMPLEMENTED` |
| `eai_api_runtime_create/load_model/infer/destroy` | **not defined anywhere** | Declared only; linking against them fails |

No CMake target builds a shared library, so "stable ABI" exports are only meaningful once one exists (`EAI_BUILD_SHARED` is not wired up).

### eipc_listener.h / eipc_listener.c

`eai_eipc_listener_init/start/accept/receive_intent/send_ack/close/stats/receive_chat/send_chat_response`. Compiled and linked only when `EAI_EIPC_ENABLED=ON`, which requires the EIPC C SDK at `../eipc/sdk/c`. Used by `eai serve`.

---

## EAI-Min

**Library**: `libeai_min.a`
**Headers**: `min/include/eai_min/`
**Depends on**: `libeai_common.a`

A single agent with a single runtime backend, for small edge nodes.

### runtime.h / runtime.c — Min Runtime

```c
typedef struct {
    eai_runtime_t base;
    const char   *model_path;
    uint32_t      max_tokens;    // set to 256 by create
    float         temperature;   // set to 0.7 by create
    bool          initialized;
} eai_min_runtime_t;

eai_status_t eai_min_runtime_create(eai_min_runtime_t *rt, eai_runtime_type_t type);
eai_status_t eai_min_runtime_load(eai_min_runtime_t *rt, const char *model_path,
                                   const eai_model_manifest_t *manifest);
eai_status_t eai_min_runtime_infer(eai_min_runtime_t *rt, const char *prompt,
                                    char *output, size_t output_size);
void         eai_min_runtime_destroy(eai_min_runtime_t *rt);

extern const eai_runtime_ops_t eai_runtime_stub_ops;
extern const eai_runtime_ops_t eai_runtime_llama_ops;   // defined only with EAI_LLAMA_CPP=ON
```

```c
eai_min_runtime_t rt;
eai_min_runtime_create(&rt, EAI_RUNTIME_LLAMA_CPP);
eai_min_runtime_load(&rt, "model.eaim", &manifest);
char buf[512];
eai_min_runtime_infer(&rt, "prompt text", buf, sizeof(buf));
eai_min_runtime_destroy(&rt);
```

Backend selection in `eai_min_runtime_create`: `EAI_RUNTIME_LLAMA_CPP` uses `eai_runtime_llama_ops` when `EAI_LLAMA_CPP_ENABLED` is defined, otherwise the stub. ONNX, TFLite and custom always use the stub. `max_tokens` and `temperature` are stored but not passed to the stub.

**Stub backend** (`eai_runtime_stub_ops`). `load_model` tries to read the file as an "EAIM" dense model (magic `EAIM`, version 1, up to 16 layers, dims up to 4096, file under 64 MB, activations none/relu/softmax). If that succeeds, `infer` hashes the prompt bytes into an input vector, runs the dense layers and returns `"class=<argmax> confidence=<value>"`. If the file is missing or does not parse, the model is still marked loaded and `infer` returns the fixed text `"[stub] inference result for input"` with confidence 0.95. The stub has no training ops.

**llama.cpp backend** (`runtime_llama.c`, `EAI_LLAMA_CPP=ON`). Implements init/load/infer/unload/shutdown and load/unload adapter; `train_step` and `save_checkpoint` return `EAI_ERR_UNSUPPORTED`. `runtime_llama.h` also declares `eai_llama_load_model`, `eai_llama_infer` and `eai_llama_unload`, which are not defined anywhere.

### agent.h / agent.c — Agent Loop

```c
eai_status_t eai_min_agent_init(eai_min_agent_t *agent, eai_min_runtime_t *runtime,
                                 eai_tool_registry_t *tools, eai_mem_lite_t *memory);
eai_status_t eai_min_agent_set_adaptive(eai_min_agent_t *agent,
                                         eai_preference_store_t *prefs,
                                         eai_feedback_buffer_t *feedback);
eai_status_t eai_min_agent_run(eai_min_agent_t *agent, const eai_agent_task_t *task);
eai_status_t eai_min_agent_step(eai_min_agent_t *agent);
const char  *eai_min_agent_output(const eai_min_agent_t *agent);
void         eai_min_agent_reset(eai_min_agent_t *agent);
```

States (`eai_agent_state_t`): `EAI_AGENT_IDLE`, `EAI_AGENT_THINKING`, `EAI_AGENT_TOOL_CALL`, `EAI_AGENT_DONE`, `EAI_AGENT_ERROR`, `EAI_AGENT_LEARNING`.

```
┌──────────┐     ┌───────────┐     ┌──────────┐
│ THINKING │────→│ TOOL_CALL │────→│ THINKING │──→ ...
└──────────┘     └───────────┘     └──────────┘
      │                                  │
      └──── (no tool call) ─────────────→│
                                   ┌──────────┐
                                   │   DONE   │
                                   └──────────┘
```

```c
eai_min_agent_t agent;
eai_min_agent_init(&agent, &runtime, &tools, &memory);

eai_agent_task_t task = {
    .goal           = "Monitor sensors and report anomalies",
    .offline_only   = true,
    .max_iterations = 5,       // EAI_AGENT_MAX_ITERATIONS is 10
};

eai_min_agent_run(&agent, &task);
printf("Result: %s\n", eai_min_agent_output(&agent));
eai_min_agent_reset(&agent);
```

**Tool calling protocol**: when the model output starts with `CALL:<tool_name>(<key>=<val>, ...)`, the agent parses the name and arguments, looks the tool up, executes it and feeds the result back into the next prompt. Argument parsing uses function-level `static` buffers, so one process must not run two agents concurrently (not thread-safe as observed).

### router.h / router.c — Inference Router

```c
eai_status_t eai_min_router_init(eai_min_router_t *router, eai_route_target_t default_target);
eai_status_t eai_min_router_set_cloud(eai_min_router_t *router,
                                       const char *endpoint, const char *api_key);
eai_route_target_t eai_min_router_decide(const eai_min_router_t *router,
                                          const eai_inference_input_t *input);
eai_status_t eai_min_router_infer_cloud(eai_min_router_t *router,
                                         const eai_inference_input_t *in,
                                         eai_inference_output_t *out);
```

| Mode              | Behaviour                                           |
|-------------------|-----------------------------------------------------|
| `EAI_ROUTE_LOCAL` | Always local inference                             |
| `EAI_ROUTE_CLOUD` | Cloud when available, otherwise local              |
| `EAI_ROUTE_AUTO`  | `text_len > 2048` goes to cloud when available     |

The minimal build has no TLS. `eai_min_router_infer_cloud` returns `EAI_ERR_UNSUPPORTED` for an `https://` endpoint rather than sending the request, and its API key, over plain HTTP. Plain `http://` endpoints are still sent unencrypted, so use them only for a trusted local endpoint.

### memory_lite.h / memory_lite.c — Lightweight Memory

```c
eai_status_t eai_mem_lite_init(eai_mem_lite_t *mem, const char *storage_path);
eai_status_t eai_mem_lite_set(eai_mem_lite_t *mem, const char *key, const char *value, bool persistent);
const char  *eai_mem_lite_get(const eai_mem_lite_t *mem, const char *key);
eai_status_t eai_mem_lite_delete(eai_mem_lite_t *mem, const char *key);
eai_status_t eai_mem_lite_save(const eai_mem_lite_t *mem);
eai_status_t eai_mem_lite_load(eai_mem_lite_t *mem);
void         eai_mem_lite_clear(eai_mem_lite_t *mem);
int          eai_mem_lite_count(const eai_mem_lite_t *mem);
```

128 entries (`EAI_MEM_MAX_ENTRIES`), 64-byte keys, 512-byte values (truncated on set). `storage_path` is stored as a pointer, not copied. `save` writes persistent entries as `key=value` lines.

**Eviction**: when full, the non-persistent entry with the oldest write timestamp (second resolution) is removed. Reads do not refresh the timestamp, so this is oldest-written, not least-recently-used. If every entry is persistent, `set` returns `EAI_ERR_NOMEM`.

### Other EAI-Min modules

| Header | Main API | Notes from the source |
|--------|----------|----------------------|
| `security_lite.h` | `eai_min_sec_init`, `_verify_boot`, `_verify_model`, `_sanitize_input`, `_add_injection_pattern`, `_audit`, `_check_tool`, `_audit_count`, `_audit_dump` | 256-entry audit ring, up to 16 injection patterns. `verify_boot` checks `/proc/self/exe` and `TracerPid` on Linux, the module path on Windows, and returns `EAI_ERR_NOT_IMPLEMENTED` elsewhere. `verify_model` does **not** hash the file: it returns `EAI_OK` whenever a non-empty `expected_hash` is passed, and `EAI_ERR_PERMISSION` when none is |
| `observability_lite.h` | `eai_min_obs_init`, `_counter_inc`, `_counter_get`, `_record_latency`, `_update_system`, `_health_check`, `_uptime_ms`, `_dump` | Up to 32 counters (`EAI_OBS_LITE_MAX_COUNTERS`) |
| `sensor.h` | `eai_sensor_registry_init`, `eai_sensor_register`, `_calibrate`, `_read`, `_read_filtered`, `_set_stale_timeout`, `_find`, `_count_active`, `_list` | Up to 32 sensors, 8-sample filter window; values come from a caller-supplied `eai_sensor_read_fn` |
| `update.h` | `eai_min_update_init`, `_prepare`, `_verify`, `_apply`, `_rollback`, `_set_current`, `_state`, `_progress` | `verify` computes SHA-256 over the staged file and requires an expected hash; `apply` uses `rename()` with a copy fallback |
| `compression.h` | `eai_min_compress_init`, `_recommend_quant`, `_estimate_size`, `_estimate_quality`, `_estimate_speedup`, `_pruning_threshold`, `_analyze`, `_report`, `eai_quant_level_str` | Estimation helpers only; no model is rewritten |
| `power.h` | `eai_min_power_init`, `_update`, `_state`, `_set_battery`, `_max_tokens`, `_temperature`, `_should_infer`, `_set_cpu_temp`, `_report` | Battery and CPU temperature are set by the caller; default thermal limit 80 C |

---

## EAI-Framework

**Library**: `libeai_framework.a`
**Headers**: `framework/include/eai_fw/`
**Depends on**: `libeai_common.a`

### runtime_manager.h / runtime_manager.c — Multi-Runtime Manager

```c
eai_status_t eai_fw_rtmgr_init(eai_fw_runtime_manager_t *mgr);
eai_status_t eai_fw_rtmgr_add(eai_fw_runtime_manager_t *mgr, const eai_runtime_ops_t *ops);
eai_status_t eai_fw_rtmgr_load_model(eai_fw_runtime_manager_t *mgr, int index,
                                      const eai_model_manifest_t *manifest,
                                      const char *model_path);
eai_status_t eai_fw_rtmgr_infer(eai_fw_runtime_manager_t *mgr, int index,
                                 const eai_inference_input_t *in,
                                 eai_inference_output_t *out);
eai_status_t eai_fw_rtmgr_select(eai_fw_runtime_manager_t *mgr, int index);
void         eai_fw_rtmgr_shutdown(eai_fw_runtime_manager_t *mgr);
```

```c
eai_fw_runtime_manager_t mgr;
eai_fw_rtmgr_init(&mgr);
eai_fw_rtmgr_add(&mgr, &onnx_ops);          // index 0; first add becomes active
eai_fw_rtmgr_add(&mgr, &llamacpp_ops);      // index 1

eai_fw_rtmgr_load_model(&mgr, 0, &vision_manifest, "model.onnx");
eai_fw_rtmgr_load_model(&mgr, 1, &llm_manifest,    "model.gguf");

eai_fw_rtmgr_infer(&mgr, 0,  &image_input, &output);
eai_fw_rtmgr_infer(&mgr, -1, &text_input,  &output);   // -1 = active runtime
eai_fw_rtmgr_select(&mgr, 1);

eai_fw_rtmgr_shutdown(&mgr);
```

Up to 8 runtimes (`EAI_FW_MAX_RUNTIMES`). The repository ships no ONNX or TFLite backend; `onnx_ops` / `llamacpp_ops` above stand for caller-supplied vtables.

### connector.h / connector_*.c — Protocol Connectors

```c
typedef struct {
    const char        *name;
    eai_connector_type_t type;   // EAI_CONN_MQTT, _OPCUA, _MODBUS, _CAN, _CUSTOM
    eai_status_t (*connect)(eai_fw_connector_t *conn, const eai_kv_t *params, int param_count);
    eai_status_t (*disconnect)(eai_fw_connector_t *conn);
    eai_status_t (*read)(eai_fw_connector_t *conn, const char *address,
                          void *buf, size_t buf_size, size_t *bytes_read);
    eai_status_t (*write)(eai_fw_connector_t *conn, const char *address,
                           const void *data, size_t data_len);
    /* Reserved: callback is not invoked by any current connector */
    eai_status_t (*subscribe)(eai_fw_connector_t *conn, const char *topic,
                               void (*callback)(const char *topic, const void *data, size_t len));
} eai_connector_ops_t;
```

| Connector | Ops symbol | Default endpoint | Connect params | Notes |
|-----------|-----------|------------------|----------------|-------|
| MQTT      | `eai_connector_mqtt_ops`   | `localhost:1883` | `broker`, `port`, `client_id` | MQTT 3.1.1 over plain TCP; poll `read()` for subscribed messages |
| OPC-UA    | `eai_connector_opcua_ops`  | `opc.tcp://localhost:4840` | `endpoint` | Experimental: TCP HEL/ACK handshake only; Read/Write return `EAI_ERR_UNSUPPORTED` |
| Modbus    | `eai_connector_modbus_ops` | `localhost:502`  | `host`, `port` | Modbus TCP register read/write |
| CAN       | `eai_connector_can_ops`    | `can0`, 500000 bit/s | `interface` | SocketCAN on Linux; elsewhere logs a warning and uses loopback mode |

**Connector manager** (`eai_fw_connector_mgr_t`, up to `EAI_CONNECTOR_MAX` 16). Its implementation lives in `connector_can.c`.

```c
eai_status_t eai_fw_conn_mgr_init(eai_fw_connector_mgr_t *mgr);
eai_status_t eai_fw_conn_add(eai_fw_connector_mgr_t *mgr, const char *name,
                              const eai_connector_ops_t *ops);
eai_fw_connector_t *eai_fw_conn_find(eai_fw_connector_mgr_t *mgr, const char *name);
eai_status_t eai_fw_conn_connect_all(eai_fw_connector_mgr_t *mgr,
                                      const eai_kv_t *params, int param_count);
void         eai_fw_conn_disconnect_all(eai_fw_connector_mgr_t *mgr);
```

```c
eai_fw_connector_mgr_t conn_mgr;
eai_fw_conn_mgr_init(&conn_mgr);
eai_fw_conn_add(&conn_mgr, "mqtt",   &eai_connector_mqtt_ops);
eai_fw_conn_add(&conn_mgr, "modbus", &eai_connector_modbus_ops);
eai_fw_conn_connect_all(&conn_mgr, params, param_count);   // same params passed to every connector

eai_fw_connector_t *mqtt = eai_fw_conn_find(&conn_mgr, "mqtt");
const char *msg = "{\"value\":23.5}";
mqtt->ops->write(mqtt, "sensors/temp", msg, strlen(msg));

eai_fw_conn_disconnect_all(&conn_mgr);
```

### orchestrator.h / orchestrator.c — Workflow Engine

```c
eai_status_t eai_fw_orch_init(eai_fw_orchestrator_t *orch,
                               eai_fw_runtime_manager_t *rt_mgr,
                               eai_tool_registry_t *tools,
                               eai_fw_connector_mgr_t *connectors,
                               eai_fw_policy_t *policy);
eai_status_t eai_fw_orch_load_workflow(eai_fw_orchestrator_t *orch, eai_workflow_t *wf);
eai_status_t eai_fw_orch_run(eai_fw_orchestrator_t *orch);
eai_status_t eai_fw_orch_step(eai_fw_orchestrator_t *orch);
eai_status_t eai_fw_orch_pause(eai_fw_orchestrator_t *orch);
eai_status_t eai_fw_orch_resume(eai_fw_orchestrator_t *orch);
void         eai_fw_orch_reset(eai_fw_orchestrator_t *orch);
```

| Step Type                  | What it does |
|----------------------------|--------------|
| `EAI_STEP_INFER`           | Infers on the active runtime with the `text` param; the output is discarded |
| `EAI_STEP_TOOL_CALL`       | Runs the tool named by `target` with the step params |
| `EAI_STEP_CONNECTOR_READ`  | Reads from connector `target` at param `address` into a local buffer (discarded) |
| `EAI_STEP_CONNECTOR_WRITE` | Writes param `data` to connector `target` at param `address` |
| `EAI_STEP_CONDITION`       | No-op; always takes the success path |
| `EAI_STEP_DELAY`           | No-op in sync mode |
| `EAI_STEP_LEARN`           | Runs `eai_fw_adaptive_run_training_cycle` if `orch->adaptive` is set, otherwise skipped |
| `EAI_STEP_FEEDBACK`        | Records `score` / `context` via the adaptive engine if set |
| `EAI_STEP_PREFERENCE`      | Stores `key` / `value` in the adaptive engine's preference store if set |

There is no setter for `orch->adaptive`; `eai_fw_orch_init` sets it to NULL and callers assign an `eai_fw_adaptive_t *` directly. `eai_workflow_t.repeat` and `interval_ms` are not read by any code.

Each step has `next_on_success` / `next_on_failure`. A negative value means "next step" on success and "stop with `EAI_ORCH_ERROR`" on failure. Set them explicitly: a zero-initialised step jumps back to step 0.

```c
eai_workflow_t wf = {
    .name       = "sensor-check",
    .step_count = 3,
    .steps = {
        { .type = EAI_STEP_CONNECTOR_READ, .name = "read-temp",
          .target = "modbus", .next_on_success = -1, .next_on_failure = -1 },
        { .type = EAI_STEP_INFER,          .name = "analyze",
          .target = "llm",    .next_on_success = -1, .next_on_failure = -1 },
        { .type = EAI_STEP_TOOL_CALL,      .name = "publish-alert",
          .target = "mqtt.publish", .next_on_success = -1, .next_on_failure = -1 },
    },
};

eai_fw_orchestrator_t orch;
eai_fw_orch_init(&orch, &rt_mgr, &tools, &conn_mgr, &policy);
eai_fw_orch_load_workflow(&orch, &wf);   // stores the pointer; wf must outlive orch
eai_fw_orch_run(&orch);                  // synchronous; runs until done or failure
eai_fw_orch_reset(&orch);
```

`eai_fw_orch_run` blocks until the workflow ends, so `eai_fw_orch_pause` only succeeds while the state is `EAI_ORCH_RUNNING` (for example when driving the workflow with `eai_fw_orch_step` from another context); after `run` returns the state is `EAI_ORCH_IDLE` and `pause` returns `EAI_ERR_INVALID`.

**Policy integration**: before each step the orchestrator calls `eai_fw_policy_check(policy, "orchestrator", step->target, "exec")`. On `EAI_POLICY_DENY` the step fails with `EAI_ERR_PERMISSION` (then `next_on_failure` applies).

### memory.h / memory.c — Namespaced Memory

```c
eai_status_t eai_fw_mem_init(eai_fw_memory_t *mem, const char *storage_dir);
eai_status_t eai_fw_mem_set(eai_fw_memory_t *mem, const char *ns, const char *key,
                             const char *value, uint32_t ttl_sec);
const char  *eai_fw_mem_get(const eai_fw_memory_t *mem, const char *ns, const char *key);
eai_status_t eai_fw_mem_delete(eai_fw_memory_t *mem, const char *ns, const char *key);
int          eai_fw_mem_gc(eai_fw_memory_t *mem);
eai_status_t eai_fw_mem_save(const eai_fw_memory_t *mem);
eai_status_t eai_fw_mem_load(eai_fw_memory_t *mem);
```

```c
eai_fw_memory_t mem;
eai_fw_mem_init(&mem, "/data/eai/memory");
eai_fw_mem_set(&mem, "sensors", "temp_1", "23.5", 300);    // expires after 300 s
eai_fw_mem_set(&mem, "config",  "threshold", "40.0", 0);   // ttl 0 = never expires
const char *val = eai_fw_mem_get(&mem, "sensors", "temp_1");  // NULL once expired
int cleaned = eai_fw_mem_gc(&mem);
eai_fw_mem_save(&mem);   // writes <storage_dir>/memory.dat
eai_fw_mem_load(&mem);
```

When the store is full, `set` runs GC first and returns `EAI_ERR_NOMEM` if nothing expired.

| Feature        | memory_lite (Min)       | memory (Framework)           |
|----------------|-------------------------|------------------------------|
| Max entries    | 128                     | 1024                         |
| Key size       | 64 bytes                | 128 bytes                    |
| Value size     | 512 bytes               | 2048 bytes                   |
| Namespaces     | No                      | Yes (32-char namespace)      |
| TTL            | No                      | Yes (seconds, 0 = permanent) |
| When full      | Evict oldest non-persistent | GC expired, else `EAI_ERR_NOMEM` |

### policy.h / policy.c — Policy Engine

```c
eai_status_t        eai_fw_policy_init(eai_fw_policy_t *policy);
eai_status_t        eai_fw_policy_add_rule(eai_fw_policy_t *policy, const eai_policy_rule_t *rule);
eai_policy_action_t eai_fw_policy_check(const eai_fw_policy_t *policy,
                                         const char *subject,
                                         const char *resource,
                                         const char *operation);
void                eai_fw_policy_dump(const eai_fw_policy_t *policy);
```

```c
eai_fw_policy_t policy;
eai_fw_policy_init(&policy);

eai_policy_rule_t deny_can_write = {
    .subject = "*", .resource = "can", .operation = "write", .action = EAI_POLICY_DENY,
};
eai_fw_policy_add_rule(&policy, &deny_can_write);

eai_policy_action_t act = eai_fw_policy_check(&policy, "orchestrator", "can", "write");
// -> EAI_POLICY_DENY
```

Rules are evaluated in insertion order and the first match wins. Each field matches exactly or by the literal pattern `"*"` (no partial wildcards). With no matching rule, or a NULL policy, the result is `EAI_POLICY_ALLOW`. `EAI_POLICY_AUDIT` is logged and returned; the orchestrator treats it as allowed. Up to 32 rules.

Other fields of `eai_fw_policy_t`: `cloud_fallback`, `allow_external_tools`, `max_inference_ms`, `max_memory_mb`, `allow_on_device_learning`, `max_training_steps_per_cycle`, `user_data_retention_days`, `allow_adapter_updates`. Of these, `max_training_steps_per_cycle` is read by `framework/src/adaptive.c`.

### observability.h / observability.c — Metrics and Tracing

```c
eai_status_t eai_fw_obs_init(eai_fw_observability_t *obs, bool enabled);
eai_status_t eai_fw_obs_counter_inc(eai_fw_observability_t *obs, const char *name, double val);
eai_status_t eai_fw_obs_gauge_set(eai_fw_observability_t *obs, const char *name, double val);
eai_status_t eai_fw_obs_span_start(eai_fw_observability_t *obs, const char *name, const char *parent);
eai_status_t eai_fw_obs_span_end(eai_fw_observability_t *obs, const char *name);
void         eai_fw_obs_dump_metrics(const eai_fw_observability_t *obs);
void         eai_fw_obs_dump_spans(const eai_fw_observability_t *obs);
```

Up to 128 metrics and 256 spans. Timestamps use `QueryPerformanceCounter` on Windows and `gettimeofday` elsewhere (microseconds).

### Other framework modules

| Header | Main API | Notes from the source |
|--------|----------|----------------------|
| `adaptive.h` | `eai_fw_adaptive_init(adaptive, runtime, policy)`, `_shutdown`, `_should_train(adaptive, available_ram_mb, cpu_temp_c)`, `_run_training_cycle`, `_update_preferences`, `_record_feedback(adaptive, score, context, input, output)` | See [Adaptive module](#adaptive--personalized-ai-module) |
| `federated.h` | `eai_fw_fed_init`, `_set_runtime`, `_add_participant`, `_remove_participant`, `_start_round`, `_submit_update`, `_aggregate`, `_apply_privacy`, `_round_complete`, `_training_complete`, `_report` | Round bookkeeping only: aggregation is a sample-weighted average of reported losses; no transport. `_apply_privacy` adds Gaussian noise generated with `rand()` |
| `update_manager.h` | `eai_fw_updmgr_init`, `_set_authenticator`, `_set_partitions`, `_check_update`, `_stage`, `_verify`, `_apply`, `_rollback`, `_confirm_boot`, `_in_maintenance_window`, `_report` | A/B state machine; verification delegates to the caller's `eai_updmgr_verify_fn`; `apply` swaps partition fields in the struct and writes no files |
| `secure_boot.h` | `eai_fw_secboot_init`, `_add_chain_entry`, `_verify_chain`, `_add_key`, `_revoke_key`, `_generate_attestation`, `_check_integrity`, `_is_verified`, `_report` | Development stub (banner in the source): `verify_chain` hashes the component *name string*, not firmware bytes, and checks no signatures. Not a cryptographic attestation |
| `supply_chain.h` | `eai_fw_sc_init`, `_add_component`, `_set_vendor_trust`, `_verify_component`, `_verify_all`, `_flag_vulnerability`, `_count_by_trust`, `_license_compatible`, `_report` | In-memory SBOM of up to 64 components |
| `sensor_fusion.h` | `eai_fw_fusion_init`, `_create_group`, `_add_source`, `_update_source`, `_fuse`, `_get`, `_set_stale_timeout`, `_active_sources`, `_report` | 8 groups x 8 sources; algorithms `EAI_FUSION_WEIGHTED_AVG`, `_KALMAN`, `_VOTE_MAJORITY`, `_VOTE_UNANIMOUS`, `_MAX_VALUE`, `_MIN_VALUE` |
| `ekf.h` | `eai_ekf_init`, `eai_ekf_predict`, `eai_ekf_update`, `eai_ekf_state`, `eai_ekf_variance`, `eai_ekf_const_velocity_F` | State up to 6, measurement up to 3. Not included by `eai_framework.h` |
| `network_security.h` | `eai_fw_netsec_init`, `_add_cert`, `_replace_cert`, `_pin_cert`, `_revoke_cert`, `_check_cert`, `_open_session`, `_close_session`, `_rotate_keys`, `_key_rotation_due`, `_expiring_certs`, `_expired_certs`, `_report` | Certificate/session records and policy checks only; it performs no TLS handshake and opens no sockets |
| `guardrails.h` | `eai_fw_guard_init`, `_add_rule`, `_check_input`, `_check_output`, `_set_autonomy`, `_set_rate_limit`, `_check_rate`, `_kill_switch`, `_is_operational`, `_report` | Case-insensitive substring matching against up to 32 patterns |

---

## Platform Adapters

**Library**: `libeai_platform.a`
**Headers**: `platform/include/eai/`

Two interfaces coexist: the legacy flat vtable `eai_platform_ops_t`, which `eai_platform_detect` uses, and the composed HAL `eai_platform_hal_t`, which callers must assemble themselves. See [docs/porting-guide.md](docs/porting-guide.md) for the porting procedure.

### platform.h — Interface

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

typedef struct {
    const char                 *name;
    const eai_hal_core_ops_t   *core;     /* Required */
    const eai_hal_memory_ops_t *memory;   /* Required */
    const eai_hal_gpio_ops_t   *gpio;     /* Nullable */
    const eai_hal_thread_ops_t *thread;   /* Nullable */
    const eai_hal_fs_ops_t     *fs;       /* Nullable */
    const eai_hal_net_ops_t    *net;      /* Nullable */
    const eai_hal_timer_ops_t  *timer;    /* Nullable */
    const eai_hal_accel_ops_t  *accel;    /* Nullable */
} eai_platform_hal_t;

eai_status_t eai_platform_init(eai_platform_t *plat, const eai_platform_ops_t *ops);
eai_status_t eai_platform_init_hal(eai_platform_t *plat, const eai_platform_hal_t *hal);
eai_status_t eai_platform_detect(eai_platform_t *plat);
void         eai_platform_shutdown(eai_platform_t *plat);
bool         eai_platform_is_container(void);   // not declared on _WIN32
```

Macros `eai_hal_has_gpio/thread/fs/net/timer/accel(plat)` test the composed HAL. Exported flat vtables: `eai_platform_linux_ops`, `eai_platform_windows_ops`, `eai_platform_container_ops`, `eai_platform_eos_ops` (the last is defined only with `EAI_PLATFORM_EOS=ON`).

### Auto-Detection (`eai_platform_detect`)

| Build | Vtable chosen |
|-------|---------------|
| `_WIN32` | `eai_platform_windows_ops` |
| `__APPLE__` | `eai_platform_linux_ops` (macOS fallback) |
| `__ANDROID__` | `eai_platform_linux_ops` |
| `EAI_PLATFORM_EOS_ENABLED` | `eai_platform_eos_ops` |
| otherwise | `eai_platform_container_ops` if `eai_platform_is_container()`, else `eai_platform_linux_ops` |

### Flat vtable implementations

| Operation       | Linux (`platform_linux.c`)           | Windows (`platform_windows.c`) |
|-----------------|--------------------------------------|--------------------------------|
| device_info     | Reads `/etc/os-release`              | `RtlGetVersion` (fallback if unavailable) |
| read/write_gpio | sysfs `/sys/class/gpio/gpioN/value` (unsupported on macOS) | `EAI_ERR_UNSUPPORTED` |
| memory_info     | `sysinfo()` (macOS: `hw.memsize` path) | `GlobalMemoryStatusEx()` |
| cpu_temp        | `/sys/class/thermal/thermal_zone0/temp` | `EAI_ERR_UNSUPPORTED` |

Each flat-vtable file provides a stub definition when compiled for the other OS so the symbol always links; the stubs set only `.name`.

### HAL sources and what is built

`platform/CMakeLists.txt` adds `hal/windows/*.c` on `WIN32`, and `hal/linux/{core,memory,gpio}_linux.c` + `hal/posix/timer_posix.c` (+ `thread_posix.c`, `fs_posix.c`, `net_posix.c` when `EAI_HAL_THREAD/FS/NET` are ON) on `UNIX`. The `macos/`, `android/`, `ios/`, `container/`, `zephyr/`, `freertos/` and `baremetal/` HAL files are in the tree but not compiled by any CMake file. Each file exports a `const eai_hal_<sub>_ops_t eai_hal_<platform>_<sub>_ops`; no header declares these, and no `eai_platform_hal_t` instance is defined in the library.

---

## Accelerator Module

**Library**: `libeai_accel.a` (`EAI_BUILD_ACCEL`, default ON)
**Header**: `accel/include/eai/accel.h`

- **Tensors**: `eai_tensor_t` (dtype, up to 8 dims, shape/strides, data, `owns_data`); `eai_tensor_create`, `eai_tensor_create_view`, `eai_tensor_destroy`, `eai_dtype_size`, `eai_tensor_numel`. Dtypes: F32, F16, BF16, INT8, INT4, Q4_0, Q4_1, Q8_0, INT32.
- **Graph**: `eai_op_t` (`EAI_OP_MATMUL`, `CONV2D`, `RELU`, `SOFTMAX`, `LAYERNORM`, `EMBEDDING`, `ATTENTION`, `ADD`, `MUL`, `RESHAPE`, `TRANSPOSE`, `CUSTOM`), `eai_compute_graph_t`, `eai_compute_graph_destroy`.
- **Backends**: `eai_accel_backend_ops_t` (`init`, `can_handle`, `prepare`, `execute`, `get_info`, `shutdown`); global registry of up to `EAI_MAX_ACCEL_BACKENDS` (8): `eai_accel_register`, `eai_accel_find`, `eai_accel_find_by_type`, `eai_accel_list`, `eai_accel_dispatch`, `eai_accel_reset` (testing). The registry is a process global without locking.
- `eai_accel_dispatch` requires a registered CPU backend (`EAI_ERR_DELEGATE` otherwise) and always executes the whole graph on it; non-CPU backends are only queried with `can_handle`.
- `backend_cpu.c` exports `eai_accel_cpu_ops` (not declared in `accel.h`; callers use `extern`, as the tests do). It executes MATMUL, ADD, MUL, RELU, SOFTMAX and LAYERNORM. Nothing registers it automatically.
- `backend_vulkan.c` (`eai_accel_vulkan_ops`), `backend_qnn.c` (`eai_accel_qnn_ops`) and `backend_coreml.m` (`eai_accel_coreml_ops`) are placeholders whose operations return `EAI_ERR_NOT_IMPLEMENTED`.

---

## Model Formats

**Library**: `libeai_formats.a` (`EAI_BUILD_FORMATS`, default ON; links `eai_accel`)

| Header | API | Notes |
|--------|-----|-------|
| `formats/include/eai/gguf.h` | `eai_gguf_load(path, ctx)`, `eai_gguf_free`, `eai_gguf_get_str`, `eai_gguf_get_int`, `eai_gguf_get_tensor` | Reads GGUF header, KV pairs and tensor infos (`GGUF_MAGIC` 0x46554747) |
| `formats/include/eai/onnx.h` | `eai_onnx_load(path, ctx)`, `eai_onnx_free`, `eai_onnx_to_graph` | Validates protobuf structure and reads top-level fields; `eai_onnx_to_graph` returns `EAI_ERR_NOT_IMPLEMENTED` |
| (none) | `eai_format_detect`, `eai_format_load`, `eai_format_t` | Defined in `format_registry.c` with no public header |

---

## Model Catalog

**Library**: `libeai_models.a` (always built), files `models/models.h`, `models/models.c`.

A static table `EAI_MODELS[]` of 12 entries (`EAI_MODEL_COUNT`), from `tinyllama-1.1b-q2k` to `qwen2.5-7b-q4`, each an `eai_model_info_t` with tier (`EAI_MODEL_TIER_MICRO` .. `EAI_MODEL_TIER_LARGE`) and quantisation (`eai_quant_t`). API: `eai_model_find`, `eai_model_find_by_tier`, `eai_model_find_best_fit(ram_mb, storage_mb)`, `eai_model_list`. The catalog holds metadata only; no model files ship with the repository.

---

## EAI-BCI

**Library**: `libeai_bci.a` (`EAI_BUILD_BCI`, default ON; links `eai_common`, `eai_platform`)
**Headers**: `bci/include/eai_bci/` (umbrella `eai_bci.h`; `api.h` is not included by it)

| Area | Header | Main API / symbols |
|------|--------|--------------------|
| Simple handle API | `api.h` | `eai_bci_create(device_name, decoder_name, output_name)`, `_start`, `_stop`, `_poll`, `_get_intent`, `_get_signal`, `_get_channel_count`, `_get_sample_rate`, `_get_samples_processed`, `_destroy`, `eai_bci_version` |
| Devices | `device.h` | `eai_bci_device_init/start/stop/read/shutdown`; `eai_bci_device_simulator_ops`, `_openbci_ops`, `_emotiv_ops`, `_muse_ops` |
| Device manager | `device_manager.h` | `eai_bci_dev_mgr_*`, up to 8 devices |
| Signal | `signal.h` | Ring buffer (`EAI_BCI_RING_SIZE` 256, 8 channels), `eai_bci_preprocess_*`, `eai_bci_band_power` |
| Decoders | `decoder.h` | `eai_bci_decoder_init/decode/reset/shutdown`; `eai_bci_decoder_threshold_ops`, `eai_bci_decoder_snn_ops` |
| Outputs | `output.h` | `eai_bci_output_log_ops`, `eai_bci_output_gpio_ops` |
| Pipeline | `pipeline.h` | `eai_bci_pipeline_init(pipe, device, decoder, output, low_hz, high_hz, notch_hz)`, `_start`, `_step`, `_stop`, `_shutdown`, `_set_observer`, `_last_intent` |
| Plugins | `plugin.h` | `eai_bci_plugin_registry_init/register/find/list/count`, up to 16 |
| Config | `config.h` | `eai_bci_config_defaults/load/validate/dump` |
| EIPC bridge | `eipc.h` | `eai_bci_eipc_init/send_intent/stream_signal/receive_command/shutdown` |

Build-dependent behaviour:

- The simulator is always compiled. `device_openbci.c`, `device_emotiv.c` and `device_muse.c` compile to nothing unless `EAI_BCI_OPENBCI/EMOTIV/MUSE` are ON. The Emotiv and Muse adapters are acquisition stubs that return zero-filled samples; `eai_bci_create` deliberately does not offer them. OpenBCI serial I/O returns `EAI_ERR_UNSUPPORTED` on Windows.
- `eai_bci_decoder_tinyml_ops` is declared when `EAI_BCI_TINYML` is ON but defined nowhere; `eai_bci_create` maps `"tinyml"` to NULL.
- `bci_eipc.c` is compiled only with `EAI_EIPC_ENABLED`.
- `connector_bci.c` is wrapped in `#ifdef EAI_BUILD_BCI` / `#ifdef EAI_BUILD_FRAMEWORK`, which are CMake options, not compile definitions, so the file currently compiles to an empty object.

---

## CLI

**Source**: `cli/src/main.c`
**Binary**: `eai` (or `eai.exe` on Windows); links `eai_common`, `eai_min`, `eai_framework`, `eai_platform`.

### Commands

| Command               | Description |
|-----------------------|-------------|
| `eai run`             | Run with the default config (EAI-Min) |
| `eai run --profile X` | Start from built-in preset X (repeatable) |
| `eai run --config F`  | Layer config file F (repeatable) |
| `eai serve --port P --hmac-key K` | EIPC listener on `127.0.0.1:P` (default port 9090; `--hmac-key` required). Only with `EAI_EIPC_ENABLED`; otherwise prints a rebuild hint and exits 1. It is not an HTTP server |
| `eai status`          | Platform name, device info, memory, version |
| `eai tools`           | List the built-in tools |
| `eai profile <name>`  | Load and dump a built-in preset |
| `eai config <file>`   | Load and dump a config file |
| `eai version` (`--version`, `-v`) | Version string and a fixed summary |
| `eai help` (`--help`, `-h`) | Usage |
| `eai bench`, `eai convert`, `eai profiler` | Only with `EAI_BUILD_TOOLS`; see [Developer Tools](#developer-tools) |

When both `--profile` and `--config` are passed to `eai run`, all `--profile` options are validated and applied in `argv` order first, and all `--config` files then layer on top in `argv` order — so `--config` overrides `--profile` regardless of flag position (and any invalid `--profile` or `--config` fails with exit `1`). Because `eai_config_load_profile` resets the config, a later `--profile` replaces an earlier one.

### How `eai run` Works

```
1. Parse --profile / --config (as above) into an eai_config_t
2. Register built-in tools
3. cfg.variant:
   ├── EAI_VARIANT_MIN:
   │   ├── eai_min_runtime_create(..., EAI_RUNTIME_LLAMA_CPP)   (stub unless EAI_LLAMA_CPP)
   │   ├── eai_min_runtime_load("models/phi-mini-q4.gguf")      (falls back to stub mode)
   │   ├── eai_mem_lite_init(&memory, NULL)
   │   ├── eai_min_agent_init + eai_min_agent_run (3 iterations, fixed goal)
   │   └── print status and output
   └── EAI_VARIANT_FRAMEWORK:
       ├── eai_fw_runtime_manager_t + eai_runtime_stub_ops (no model loaded)
       ├── eai_fw_connector_mgr_t + connectors named in cfg.connectors, connect_all(NULL, 0)
       ├── eai_fw_policy_t, eai_fw_observability_t, eai_fw_orchestrator_t
       ├── print initialization summary ("Ready for workflow execution.")
       └── disconnect and shut down (no workflow is run)
```

The configured runtime providers are not used to pick a backend in either path.

---

## Developer Tools

Built into `eai` only when `EAI_BUILD_TOOLS=ON` (and ACCEL and FORMATS are ON).

| File | Entry point | Behaviour |
|------|-------------|-----------|
| `tools/bench/eai_bench.c` | `eai_bench_main` | Ignores its arguments; times a 128x128 F32 MatMul and prints min/max/avg/P50/P95/P99 plus a JSON line |
| `tools/convert/eai_convert.c` | `eai_convert_main` | `eai convert <input_model> [--quantize q4_0\|q8_0] [--output <path>]`. Loads GGUF or ONNX and prints a summary; it does not write an output file or quantise |
| `tools/profile/eai_profile.c` | `eai_profile_main` | Ignores its arguments; profiles a built-in 64x64 demo graph |

---

## Language Bindings

- `bindings/cpp/eai.hpp` (namespace `eai`: `Error`, `Platform`, `Tensor`) and `bindings/cpp/eai_bci.hpp` (namespace `eai::bci`: `Pipeline`) — header-only C++ wrappers.
- `bindings/python/eai/` (`EAIPlatform`, `EAIRuntime`, `Platform`, `Accelerator`, `eai_version`, `eai_status_str`) and `bindings/python/eai_bci/` (`BciHandle`, `BciPipeline`) — `ctypes` wrappers that load `libeai.so`/`.dylib` and `libeai_bci_shared.so`/`.dylib`. No CMake target in this repository produces those shared libraries, and `EAIRuntime` calls `eai_api_runtime_*` functions that are not defined.

---

## Profiles

**Location**: `profiles/<name>/profile.yaml`

The YAML files describe each deployment. `eai_config_load_profile` does not read them (it uses the presets in `config.c`); they can be loaded with `eai run --config profiles/<name>/profile.yaml` or `eai config <file>`, subject to the parser limits described under [config.h](#configh--configc--configuration-system).

Example (`profiles/industrial-gateway/profile.yaml`, abridged), with what the parser does with each key:

```yaml
ai:                            # ignored (indentation is not significant)
  variant: framework           # parsed
  mode: local-first            # parsed -> EAI_MODE_LOCAL

  runtime:
    providers:                 # parsed as a list header
      - onnxruntime
      - llama.cpp

  tools:                       # parsed list
    - mqtt.publish
    - device.read_sensor
    - http.get

  connectors:                  # parsed list
    - mqtt
    - opcua
    - modbus

  policy:
    cloud_fallback: false      # parsed
    max_inference_ms: 30000    # ignored
    max_memory_mb: 2048        # ignored

  observability: true          # parsed

  hardware:                    # ignored
    accelerator: cpu

  description: >               # ignored
    ...
```

`profiles/adaptive-edge/profile.yaml` uses a nested `adaptive:` block (`enabled:`, `learning_rate:` ...). The parser only recognises the flat keys `adaptive.enabled:` etc., so those nested values are not applied when the file is loaded; the `adaptive-edge` preset in `config.c` is unaffected.

---

## Tests

C tests are registered with CTest in `tests/CMakeLists.txt` (enable with `-DEAI_BUILD_TESTS=ON`). The file strips `NDEBUG` from Release-type flags for this directory because the tests use `assert()`.

| Group | Test sources | Built when |
|-------|-------------|------------|
| Common | `test_common.c`, `test_status.c`, `test_tool.c`, `test_config.c`, `test_adaptive.c` | always |
| Platform | `test_platform.c`, `test_hal_core.c`, `test_platform_hal.c`, `test_hal_subsystems.c`, `test_eai_api.c`, `test_api_extended.c` | always |
| Min | `test_min.c`, `test_agent.c`, `test_memory.c` | always (links `eai_min`) |
| Models | `test_models.c` | always |
| Accel | `test_accel.c`, `test_tensor.c`, `test_accel_backend.c` | `EAI_BUILD_ACCEL` |
| Formats | `test_formats.c`, `test_formats_extended.c`, `test_convert.c` | `EAI_BUILD_FORMATS` |
| Framework | `test_framework.c`, `test_ekf.c`, `test_sensor_fusion.c`; `test_modbus.c`, `test_mqtt.c` (not on `Generic`; use `test_net_util.h`) | `EAI_BUILD_FRAMEWORK` |
| BCI | `test_bci_signal.c`, `test_bci_device.c`, `test_bci_pipeline.c`, `test_bci_api.c` | `EAI_BUILD_BCI` |
| CLI | `test_cli_run_options.cmake` (drives the `eai` binary) | `EAI_BUILD_CLI` |

`tests/test_emulation_simulation.c` and `tests/test_performance_benchmarks.c` are in the tree but are not referenced by `tests/CMakeLists.txt` or any other build file.

Python suites under `tests/unit/`, `tests/functional/`, `tests/performance/` and `tests/simulation/` run with pytest (`run_all_tests.py` runs all four).

---

## Data Flow Diagrams

### EAI-Min: Edge Agent Flow

```
┌────────────┐     ┌──────────┐     ┌──────────────┐
│   Config   │────→│ Runtime  │────→│  Agent Loop   │
│  (profile) │     │ (stub/   │     │               │
│            │     │  llama)  │     │ Think→Act→    │
└────────────┘     └──────────┘     │ Observe→Done  │
                                    └───────┬───────┘
                   ┌──────────┐             │
                   │  Memory  │←────────────┤ stores context
                   │  (lite)  │             │
                   └──────────┘             │
                   ┌──────────┐             │
                   │  Tools   │←────────────┘ calls tools
                   │ Registry │
                   └──────────┘
```

### EAI-Framework: Industrial Gateway Flow

```
┌────────────┐     ┌──────────────────────────────────────────┐
│   Config   │────→│             Orchestrator                  │
│  (profile) │     │                                          │
└────────────┘     │  ┌────────┐  ┌────────┐  ┌───────────┐  │
                   │  │ Infer  │→ │ Tool   │→ │ Connector │  │
                   │  │ Step   │  │ Step   │  │ Step      │  │
                   │  └────┬───┘  └────┬───┘  └─────┬─────┘  │
                   └───────┼──────────┼────────────┼──────────┘
                           │          │            │
                   ┌───────▼───┐ ┌────▼────┐ ┌────▼──────────┐
                   │ Runtime   │ │ Tool    │ │ Connectors    │
                   │ Manager   │ │ Registry│ │               │
                   │           │ │         │ │ ┌────┐ ┌────┐ │
                   │ [stub]    │ │ [mqtt]  │ │ │MQTT│ │OPCUA││
                   │ [caller-  │ │ [sensor]│ │ │    │ │    │ │
                   │  supplied]│ │ [http]  │ │ └────┘ └────┘ │
                   └───────────┘ └─────────┘ │ ┌────┐ ┌────┐ │
                                             │ │Modb│ │CAN │ │
                   ┌───────────┐             │ │    │ │    │ │
                   │ Policy    │             │ └────┘ └────┘ │
                   │ Engine    │←── checked before each step │
                   └───────────┘             └───────────────┘

                   ┌───────────┐   ┌───────────────┐
                   │ Memory    │   │ Observability  │
                   │ (ns+TTL)  │   │ metrics+spans  │
                   └───────────┘   └───────────────┘
```

Memory and observability are standalone components; the orchestrator does not call them.

### Cross-Component Type Flow

```
eai_config_t ──→ selects variant + mode + tools + connectors
     │
     ├──→ EAI-Min path:
     │    eai_min_runtime_t → eai_runtime_t → eai_runtime_ops_t (vtable)
     │    eai_min_agent_t   → uses runtime + tool_registry + memory_lite
     │
     └──→ EAI-Framework path:
          eai_fw_runtime_manager_t → multiple eai_runtime_t instances
          eai_fw_orchestrator_t    → uses rt_mgr + tools + connectors + policy (+ optional adaptive)
          eai_fw_connector_mgr_t   → multiple eai_fw_connector_t instances
          eai_fw_policy_t          → checked before each orchestrator step
```

---

## Extension Guide

### Adding a New Runtime Backend

1. Create `my_backend.c` (for example in `min/src/`) and add it to that module's `CMakeLists.txt`.
2. Implement the ops vtable (training ops may stay NULL):

```c
static eai_status_t my_init(eai_runtime_t *rt) { ... }
static eai_status_t my_load(eai_runtime_t *rt, const eai_model_manifest_t *m, const char *p) { ... }
static eai_status_t my_infer(eai_runtime_t *rt, const eai_inference_input_t *in, eai_inference_output_t *out) { ... }
static eai_status_t my_unload(eai_runtime_t *rt) { ... }
static void my_shutdown(eai_runtime_t *rt) { ... }

const eai_runtime_ops_t my_backend_ops = {
    .name = "my-backend", .init = my_init, .load_model = my_load,
    .infer = my_infer, .unload_model = my_unload, .shutdown = my_shutdown,
};
```

3. Pass it to `eai_runtime_init()` or `eai_fw_rtmgr_add()` directly, or wire it into the `switch` in `eai_min_runtime_create()`.

### Adding a New Built-in Tool

1. Add to `common/src/tools_builtin.c`:

```c
static eai_status_t tool_my_exec(const eai_kv_t *args, int arg_count, eai_tool_result_t *result) {
    (void)args; (void)arg_count;
    snprintf(result->data, sizeof(result->data), "{\"result\":\"ok\"}");
    result->len = strlen(result->data);
    return EAI_OK;
}

eai_status_t eai_tool_my_tool_register(eai_tool_registry_t *reg) {
    eai_tool_t tool = {0};
    strncpy(tool.name, "my.tool", EAI_TOOL_NAME_MAX - 1);
    tool.description = "My custom tool";
    tool.params[0] = (eai_tool_param_t){"input", EAI_PARAM_STRING, true};
    tool.param_count = 1;
    tool.exec = tool_my_exec;
    return eai_tool_register(reg, &tool);
}
```

2. Call it from `eai_tools_register_builtins()`.
3. Declare it in `common/include/eai/tools_builtin.h` (or make it `static`, as the adaptive tools are).

### Adding a New Connector

1. Create `framework/src/connector_myproto.c`.
2. Implement `eai_connector_ops_t` (connect, disconnect, read, write; subscribe may be NULL).
3. Export `const eai_connector_ops_t eai_connector_myproto_ops` and declare it `extern` in `framework/include/eai_fw/connector.h`.
4. Add the file to `framework/CMakeLists.txt`.
5. To use it from `eai run`, add a branch to the connector loop in `cmd_run()` in `cli/src/main.c`.

### Adding a New Deployment Profile

1. Create `profiles/my-profile/profile.yaml`.
2. Add a preset entry to the `specs[]` table in `eai_config_load_profile()` in `common/src/config.c`.
3. Add it to the profile list in `print_usage()` in `cli/src/main.c`.

### Adding a New Platform Adapter

Follow [docs/porting-guide.md](docs/porting-guide.md). In short: implement HAL sub-vtables under `platform/src/hal/<os>/`, add the files to `platform/CMakeLists.txt` under a condition that actually selects them (the `EAI_PLATFORM_*` options do not do this today), and assemble an `eai_platform_hal_t` for `eai_platform_init_hal()`, or add a flat `eai_platform_ops_t` and a branch in `eai_platform_detect()`.

---

## Key Design Patterns

### Vtable Pattern

```
eai_runtime_ops_t        → runtime backends (stub, llama.cpp)
eai_connector_ops_t      → protocol connectors (MQTT, OPC-UA, Modbus, CAN)
eai_platform_ops_t       → flat OS adapters (Linux, Windows, container, EoS)
eai_hal_*_ops_t          → composed HAL sub-modules
eai_accel_backend_ops_t  → compute backends (CPU; Vulkan/QNN/CoreML placeholders)
eai_bci_device/decoder/output_ops_t → BCI pipeline stages
```

Implementations are selected at compile time or by passing a different vtable at run time; there is no dynamic loading.

### Manager Pattern

```
eai_tool_registry_t      → up to 64 tools
eai_fw_runtime_manager_t → up to 8 runtimes
eai_fw_connector_mgr_t   → up to 16 connectors
eai_bci_device_mgr_t     → up to 8 BCI devices
```

All managers are fixed-size arrays inside the struct; none allocates and none locks.

### Error Handling

Most functions return `eai_status_t`; check against `EAI_OK`:

```c
eai_status_t s = eai_some_function(...);
if (s != EAI_OK) {
    EAI_LOG_ERROR("module", "failed: %s", eai_status_str(s));
    return s;
}
```

Exceptions include lookups that return pointers (`eai_tool_find`, `eai_fw_conn_find`), boolean checks, and the BCI handle API, which returns `int`.

### Compile-Time Platform Selection

Platform-specific code uses `#ifdef _WIN32`, `__linux__`, `__APPLE__` and `EAI_HAS_HOST_SOCKETS` guards. The flat-vtable files provide a name-only stub for the other OS so both symbols always link.

---

## Adaptive / Personalized AI Module

### adaptive.h / adaptive.c (Common)

- **`eai_preference_store_t`** — 256 entries (`EAI_PREF_MAX_ENTRIES`), 64-byte keys, 512-byte values, typed (`EAI_PREF_STRING`, `_INT`, `_FLOAT`, `_BOOL`, `_JSON`) with a weight in [0, 1] and a per-entry decay rate. When full, the lowest-weight entry is evicted. `eai_pref_decay` scales weights and drops entries below 0.01. API: `eai_pref_init`, `_set(store, key, value, type, weight)`, `_get`, `_get_weight`, `_delete`, `_decay`, `_save`, `_load`, `_clear`, `_count`.
- **`eai_feedback_buffer_t`** — ring of 512 entries (`EAI_FEEDBACK_MAX`); `eai_feedback_record(buf, score, context, input_hash, output_hash)`, `_get_recent`, `_avg_score`, `_clear`.
- **`eai_training_buffer_t`** — ring of 256 samples (`EAI_TRAINING_BUF_MAX`), text up to 1024 bytes; `eai_training_buf_add(buf, input, target, score)`, `_get_batch`, `_clear`, `_count`.
- **`eai_adaptive_config_t`** — learning rate, LoRA rank, decay, memory budget, idle training; `eai_adaptive_config_defaults`.

Preference persistence format: `key|value|type|weight|decay\n`.

### adaptive.h / adaptive.c (Framework)

`eai_fw_adaptive_t` holds pointers to the stores, the runtime and the policy:

```
record_feedback(score, context, input, output)
   → feedback buffer
   → if score > 0.5 and input/output given: training buffer
run_training_cycle()
   → batch of up to min(max_training_steps_per_cycle, 32) samples
   → runtime->ops->train_step() per sample
```

`eai_fw_adaptive_should_train` gates on `available_ram_mb >= config.max_training_memory_mb` and `cpu_temp_c <= 80`. `run_training_cycle` returns `EAI_ERR_UNSUPPORTED` when the runtime has no `train_step`; it does not save checkpoints. No backend in the repository implements training today: the stub has no training ops and the llama.cpp backend's `train_step` returns `EAI_ERR_UNSUPPORTED`.

### Training Flow

```
User Feedback (score, context)
        │
        ▼
┌─────────────────┐
│ Feedback Buffer  │ ← ring buffer, 512 entries
│ (eai_feedback_t) │
└────────┬────────┘
         │ score > 0.5 with input and output text
         ▼
┌─────────────────┐
│ Training Buffer  │ ← ring buffer, 256 samples
│ (eai_training_   │
│  sample_t)       │
└────────┬────────┘
         │ batch extraction (max 32)
         ▼
┌─────────────────┐
│ Runtime vtable   │ ← train_step() op (not implemented by any in-tree backend)
└─────────────────┘
```

## Resource Limits Summary

| Resource                  | Limit  | Where Defined              |
|---------------------------|--------|----------------------------|
| Tool registry capacity    | 64     | `EAI_TOOL_REGISTRY_MAX`    |
| Tool params per tool      | 16     | `EAI_TOOL_MAX_PARAMS`      |
| Tool permissions per tool | 8      | `EAI_TOOL_MAX_PERMISSIONS` |
| Min memory entries        | 128    | `EAI_MEM_MAX_ENTRIES`      |
| Framework memory entries  | 1024   | `EAI_FW_MEM_MAX_ENTRIES`   |
| Framework runtimes        | 8      | `EAI_FW_MAX_RUNTIMES`      |
| Connectors                | 16     | `EAI_CONNECTOR_MAX`        |
| Workflow steps            | 32     | `EAI_FW_MAX_WORKFLOW_STEPS`|
| Policy rules              | 32     | `EAI_POLICY_MAX_RULES`     |
| Observability metrics     | 128    | `EAI_OBS_MAX_METRICS`      |
| Observability spans       | 256    | `EAI_OBS_MAX_SPANS`        |
| Lite observability counters | 32   | `EAI_OBS_LITE_MAX_COUNTERS`|
| Security permissions      | 32     | `EAI_PERM_MAX`             |
| Agent max iterations      | 10     | `EAI_AGENT_MAX_ITERATIONS` |
| Config max providers      | 8      | `EAI_CONFIG_MAX_PROVIDERS` |
| Config max tools          | 32     | `EAI_CONFIG_MAX_TOOLS`     |
| Config max connectors     | 16     | `EAI_CONFIG_MAX_CONNECTORS`|
| Preference entries        | 256    | `EAI_PREF_MAX_ENTRIES`     |
| Feedback entries          | 512    | `EAI_FEEDBACK_MAX`         |
| Training samples          | 256    | `EAI_TRAINING_BUF_MAX`     |
| Accelerator backends      | 8      | `EAI_MAX_ACCEL_BACKENDS`   |
| Sensors (Min)             | 32     | `EAI_SENSOR_MAX`           |
| Fusion groups / sources   | 8 / 8  | `EAI_FUSION_MAX_GROUPS` / `EAI_FUSION_MAX_SOURCES` |
| BCI devices               | 8      | `EAI_BCI_DEVICE_MAX`       |
| BCI plugins               | 16     | `EAI_BCI_PLUGIN_MAX`       |
