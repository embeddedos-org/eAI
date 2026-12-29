# eAI: component design

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This file has one subsection per top-level subsystem of the repository at `f90c374` (template rule 9). Subsystems were listed from `git ls-files`; the three largest code modules (`common/`, `min/`, `framework/`) are broken down one level further because each holds several independent parts. The [README coverage table](README.md#subsystem-coverage) maps every subsystem to the place it is described.

## Component table

"Owner" is the current maintainer set and the target owner from the organisation design. The only ownership record in the repository is the default rule `*` in [CODEOWNERS](../../CODEOWNERS); named owners and backups are open decision OD-7. "Design home" names the [component catalog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/component-catalog.md) cluster or capability-register entry that places the part; "none" means the design does not place it (see [Gaps](#gaps)).

| Component | Path | Responsibility (current) | Owner: current / target | Design home |
| --- | --- | --- | --- | --- |
| `eai_common` | `common/` | Status codes, runtime contract, model manifest, config and profiles, logging, tool registry and built-in tools, permission context, adaptive preference store, exported C API, optional eIPC listener | eAI / eAI for contract, manifest, status and log; tools follow the agent to eFlow (EI20) | Model management (manifest, contract); EC11; EC17 |
| `eai_platform` | `platform/` | Platform detection, platform adapters, host HAL (core, memory, thread, fs, net, timer, GPIO, accelerator enumeration) | eAI / none for the HAL (catalog gives BSP/HAL to eos) | none (see Gaps) |
| `eai_min` | `min/` | EAI-Min runtime and stub backend, optional llama.cpp backend, agent loop, local-or-cloud router, KV memory, sensor, power, compression advisor, lite observability, lite security, update helper | eAI / runtime stays; agent to eFlow, update to eFirmware, llama.cpp to eLLM (EI20); others per Gaps | Model management; J06, J10, V1018, AO04 |
| `eai_framework` | `framework/` | Runtime manager, orchestrator, four field connectors, namespaced memory, policy, guardrails, observability, adaptive and federated learning, update manager, secure-boot module, SBOM tracking, sensor fusion and EKF, network-security helpers | eAI / connectors behind the actuator owner, orchestrator to eFlow, secure boot to eBoot, update to eFirmware (EI20); others per Gaps | Fusion/world model (H07, V1012); J08; J09; J12 |
| `eai_bci` | `bci/` | BCI devices, signal processing, decoders, pipeline, output sinks, plugin registry, config, eIPC bridge, C API | eAI / eNI (EI20) | eNI row of `architecture.md` §2 |
| `eai_models` | `models/` | Static catalogue of 12 quantized LLM entries | eAI / eLLM (EI20) | eLLM row of `architecture.md` §2 |
| `eai_accel` | `accel/` | Tensor type, compute graph, backend registry and dispatch, CPU backend, optional Vulkan, CoreML and QNN backends | eAI / eAI | Accelerator worker; J05, L08, V1014, V1016 |
| `eai_formats` | `formats/` | Format detection, GGUF parser, ONNX protobuf parser | eAI / eAI | Model management |
| `eai` CLI | `cli/` | Commands `version`, `help`, `status`, `tools`, `profile`, `run`, `serve`, `config`; `bench`, `convert`, `profiler` with `EAI_BUILD_TOOLS` | eAI / eAI for model tooling; `run` and `serve` move with the agent | Model management (tools); J03 |
| Developer tools | `tools/` | Benchmark, conversion and profiling sources linked into the CLI | eAI / eAI ("optional model build and evaluation adapters", `architecture.md` §2) | J03, J04 |
| Bindings | `bindings/` | C++ wrapper headers; Python `ctypes` packages `eai` and `eai_bci` | eAI / eAI (`eai_bci` follows BCI to eNI) | Build/SDK/CI ("bindings") |
| Profiles | `profiles/` | Six deployment profiles (`profile.yaml`) | eAI / composer inputs (embeddedos-stack, ADR-203) | Specifications/composer |
| Tests | `tests/`, [run_all_tests.py](../../run_all_tests.py) | 31 CTest registrations; four pytest suites | eAI / eAI | Build/SDK/CI |
| CMake toolchains and presets | `cmake/`, [CMakePresets.json](../../CMakePresets.json) | Eight cross toolchain files and ten configure presets | eAI / eAI | Build/SDK/CI |
| CI scripts and images | `ci/` | Local build and test scripts, four CI Dockerfiles | eAI / eAI | Build/SDK/CI |
| Workflows | `.github/workflows/` | 16 workflow files (4 allowlisted) | eAI / eAI under the `.github` allowlist (EI18) | Build/SDK/CI |
| Build and packaging manifests | root `CMakeLists.txt`, [build.yaml](../../build.yaml), [conanfile.py](../../conanfile.py), [vcpkg.json](../../vcpkg.json), [Dockerfile](../../Dockerfile), [docker-compose.yml](../../docker-compose.yml), [Doxyfile](../../Doxyfile), [codecov.yml](../../codecov.yml) | Build entry, ebuild descriptor, package-manager manifests, container images, API docs, coverage config | eAI / eAI | Build/SDK/CI |
| Track 1 design notes | `docs/track1/` | Five design notes (runtime service, accelerator delegate, ternary tier, federated learning, silicon roster) | eAI / eAI | Reconciled in [README](README.md#in-repository-design-documents) |
| BCI documents | `docs/bci/` | BCI architecture, getting started, intent-decoder contract | eAI / eNI (EI20) | eNI |
| Publication material | `docs/book/`, `docs/wiki/`, `docs/site/`, `docs/videos/`, `docs/screenshots/`, `docs/porting-guide.md` | Book, wiki pages, project site, video, screenshots, porting guide | eAI / eAI | none (documentation) |
| Compliance and quality documents | `docs/compliance/`, `docs/qms/` | Standards and QMS statements | eAI / EI16 cleanup | none (claims, EI16) |
| Promo generator | `promo/` | Python scripts that render a promotional video | eAI / eAI | none (documentation) |
| Agent scaffolding | `.ai/`, [AGENTS.md](../../AGENTS.md), [CLAUDE.md](../../CLAUDE.md), [MEMORY.md](../../MEMORY.md), [HANDOFF.md](../../HANDOFF.md), [MODES.md](../../MODES.md), [ORCHESTRATION.md](../../ORCHESTRATION.md), [TASKS.md](../../TASKS.md), [QUALITY.md](../../QUALITY.md), [VERIFY.md](../../VERIFY.md), [TESTING.md](../../TESTING.md), [CODE_STRUCTURE.md](../../CODE_STRUCTURE.md), [llms.txt](../../llms.txt), [llms-full.txt](../../llms-full.txt) | Coding-agent role prompts, process rules and developer reference | eAI / eAI | Engineering plane (AI coding governance, `architecture.md` §5.4 "Agents") |
| Governance and licence files | [README.md](../../README.md), [CHANGELOG.md](../../CHANGELOG.md), [SECURITY.md](../../SECURITY.md), [SECURITY-STANDARDS.md](../../SECURITY-STANDARDS.md), [CONTRIBUTING.md](../../CONTRIBUTING.md), [CODE_OF_CONDUCT.md](../../CODE_OF_CONDUCT.md), [CODEOWNERS](../../CODEOWNERS), [LICENSE](../../LICENSE), [NOTICE](../../NOTICE), `.reuse/dep5`, [CITATION.cff](../../CITATION.cff), `docs/manifest.json`, `docs/ci-secrets-setup.md` | Repository policy, licence and metadata | eAI / eAI with `.github` defaults | `.github` community health |

## Public interfaces

| Interface | Header | Notes |
| --- | --- | --- |
| Runtime contract | `common/include/eai/runtime_contract.h` | `eai_runtime_ops_t` vtable (`init`, `load_model`, `infer`, `unload_model`, `shutdown`; nullable `load_adapter`, `unload_adapter`, `train_step`, `save_checkpoint`, `get_training_state`); wrappers `eai_runtime_init`, `eai_runtime_load`, `eai_runtime_infer`, `eai_runtime_unload`, `eai_runtime_shutdown` and the five training wrappers |
| Model manifest | `common/include/eai/manifest.h` | `eai_model_manifest_t`; `eai_manifest_load`, `eai_manifest_validate`, `eai_manifest_print`. Current EC11 reference |
| Status codes | `common/include/eai/types.h` | `eai_status_t` (26 values) and `eai_status_str`; `eai_variant_t` (`EAI_VARIANT_MIN`, `EAI_VARIANT_FRAMEWORK`); `eai_mode_t` (`EAI_MODE_LOCAL`, `EAI_MODE_CLOUD`, `EAI_MODE_HYBRID`) |
| Exported C API | `common/include/eai/eai_api.h` | `EAI_API` functions: `eai_version_major/minor/patch`, `eai_api_platform_detect`, `eai_api_platform_get_info`, `eai_api_platform_get_memory`, `eai_api_platform_shutdown`, `eai_api_runtime_create`, `eai_api_runtime_load_model`, `eai_api_runtime_infer`, `eai_api_runtime_destroy`, `eai_api_accel_count`, `eai_api_accel_get_name`; implemented in `common/src/eai_api.c` and `platform/src/eai_api_platform.c` |
| EAI-Min | `min/include/eai_min/*.h` | `eai_min_runtime_create`, `eai_min_runtime_load`, `eai_min_runtime_infer`, `eai_min_runtime_destroy`; `eai_min_agent_*`; `eai_min_router_*`; see [`min/`](#min-eai_min) |
| EAI-Framework | `framework/include/eai_fw/*.h` | `eai_fw_rtmgr_*`, `eai_fw_conn_*`, `eai_fw_orch_*`, `eai_fw_policy_*` and others; see [`framework/`](#framework-eai_framework) |
| Tensor and accelerator | `accel/include/eai/accel.h` | `eai_tensor_t`, `eai_op_t`, `eai_compute_graph_t`, `eai_accel_backend_ops_t`; `eai_tensor_create`, `eai_tensor_create_view`, `eai_tensor_destroy`, `eai_accel_register`, `eai_accel_find`, `eai_accel_find_by_type`, `eai_accel_list`, `eai_accel_dispatch` |
| Formats | `formats/include/eai/gguf.h`, `formats/include/eai/onnx.h` | `eai_gguf_load`, `eai_gguf_free`, `eai_gguf_get_int`, `eai_gguf_get_tensor`; `eai_onnx_load`, `eai_onnx_free`, `eai_onnx_to_graph`; `eai_format_detect`, `eai_format_load` (`formats/src/format_registry.c`) |
| BCI | `bci/include/eai_bci/*.h` | C API `eai_bci_create`, `eai_bci_start`, `eai_bci_poll`, `eai_bci_get_intent`, `eai_bci_get_signal`, `eai_bci_destroy` (`api.h`); device, decoder, output, pipeline, plugin and eIPC APIs |
| HAL | `platform/include/eai/platform.h`, `platform/include/eai/hal_*.h` | `eai_platform_ops_t`, `eai_platform_hal_t`; `eai_platform_init`, `eai_platform_init_hal`, `eai_platform_detect`, `eai_platform_shutdown`, `eai_platform_is_container` |
| CLI | `cli/src/main.c` | See [`cli/`](#cli-the-eai-command) and [EXECUTION-FLOW.md](EXECUTION-FLOW.md#entry-points) |
| Installed package | root [CMakeLists.txt](../../CMakeLists.txt) `install(EXPORT eai-targets ...)` | Exports `eai_common`, `eai_platform`, and when enabled `eai_accel` and `eai_formats` as `eai::` targets in `eai-config.cmake`; `eai_min`, `eai_framework`, `eai_bci` and `eai_models` are not installed |

## Component diagram

Current state. Arrows are `target_link_libraries` relations from each module's `CMakeLists.txt`.

```mermaid
flowchart TB
  CLI["eai CLI (cli/)"] --> COMMON["eai_common"]
  CLI --> MIN["eai_min"]
  CLI --> FW["eai_framework"]
  CLI --> PLAT["eai_platform"]
  CLI -.->|"EAI_BUILD_TOOLS"| ACCEL["eai_accel"]
  CLI -.->|"EAI_BUILD_TOOLS"| FMT["eai_formats"]
  MIN --> COMMON
  FW --> COMMON
  PLAT --> COMMON
  BCI["eai_bci"] --> COMMON
  BCI --> PLAT
  MODELS["eai_models"] --> COMMON
  ACCEL --> COMMON
  FMT --> COMMON
  FMT --> ACCEL
  MIN -.->|"EAI_LLAMA_CPP"| LLAMA["llama (external)"]
  COMMON -.->|"EAI_EIPC_ENABLED"| EIPC["eipc_c (external, ../eipc/sdk/c)"]
```

## Subsystems

### `common/`: eai_common

- **Path and build:** `common/CMakeLists.txt` builds `eai_common` (`STATIC`) from nine sources; `src/eipc_listener.c` is added only with `EAI_EIPC_ENABLED`. The target exports `EAI_HAS_HOST_SOCKETS` unless `CMAKE_SYSTEM_NAME` is `Generic`, links `m` on Unix and `ws2_32` on Windows.
- **Responsibility:** the shared contracts every other module uses, plus agent tooling and the adaptive store that were placed here historically.
- **Dependencies:** C library only; optional `eipc_c`.
- **Tests:** `tests/test_common.c`, `test_status.c`, `test_config.c`, `test_tool.c`, `test_adaptive.c`, `test_eai_api.c`, `test_api_extended.c`, `test_cli_run_options.cmake` (CTest names `eai_common_tests`, `eai_status_tests`, `eai_config_tests`, `eai_tool_tests`, `eai_adaptive_tests`, `eai_api_tests`, `eai_api_extended_tests`, `eai_cli_run_options_tests`).

| Part | Files | Public interface | Notes |
| --- | --- | --- | --- |
| Status and types | `include/eai/types.h`, `include/eai/common.h` | `eai_status_t`, `eai_kv_t`, `eai_buffer_t`, `eai_variant_t`, `eai_mode_t`, `eai_log_level_t`; `EAI_VERSION_STRING` "0.2.0" | One flat enum for all modules ([ERROR-HANDLING.md](ERROR-HANDLING.md#error-model-and-codes)) |
| Runtime contract | `include/eai/runtime_contract.h`, `src/runtime_contract.c` | `eai_runtime_ops_t`, `eai_runtime_*`, `eai_status_str` | The seam every inference backend plugs into; target home of model admission (EI20) |
| Model manifest | `include/eai/manifest.h`, `src/manifest.c` | `eai_manifest_load`, `eai_manifest_validate`, `eai_manifest_print` | Key-value text file; kinds `llm`, `vision`, `anomaly`, `classification`, `custom`; runtimes `llama.cpp`, `onnx`, `tflite`, `custom`; architectures ARM64, x86-64, RISC-V 64, ARM32 |
| Config and profiles | `include/eai/config.h`, `src/config.c` | `eai_config_init`, `eai_config_load_file`, `eai_config_load_profile`, `eai_config_dump`, `eai_config_free` | Built-in specifications for `smart-camera`, `industrial-gateway`, `robot-controller`, `mobile-edge`, `adaptive-edge`, `bci-assistive`; limits `EAI_CONFIG_MAX_TOOLS` 32, `EAI_CONFIG_MAX_CONNECTORS` 16, `EAI_CONFIG_MAX_PROVIDERS` 8 |
| Logging | `include/eai/log.h`, `src/log.c` | `eai_log_set_level`, `eai_log_get_level`, `eai_log_set_output`, `eai_log_write` | Module-tagged text lines |
| Tool registry and built-ins | `include/eai/tool.h`, `src/tool_registry.c`, `include/eai/tools_builtin.h`, `src/tools_builtin.c` | `eai_tool_registry_init`, `eai_tool_register`, `eai_tool_find`, `eai_tool_exec`, `eai_tool_registry_list`; `eai_tools_register_builtins` | Built-in tools `mqtt.publish`, `device.read_sensor`, `http.get`, `preference.set`, `preference.get`, `feedback.record`, `model.status`; registry limit `EAI_TOOL_REGISTRY_MAX` 64. Agent tooling, target eFlow (EI20) |
| Permission context | `include/eai/security.h`, `src/security.c` | `eai_security_ctx_init`, `eai_security_grant`, `eai_security_check`, `eai_security_check_tool` | Up to `EAI_PERM_MAX` 32 permission strings per identity |
| Adaptive store | `include/eai/adaptive.h`, `src/adaptive.c` | `eai_pref_init`, `eai_pref_set`, `eai_pref_get`, `eai_pref_get_weight`, `eai_pref_delete`, `eai_pref_decay`, `eai_pref_save`, `eai_pref_load`, `eai_pref_clear`, `eai_pref_count`; feedback and training buffers; `eai_adaptive_config_defaults` | Persistence format in [DATA-FLOW.md](DATA-FLOW.md#persistence) |
| Exported API | `include/eai/eai_api.h`, `src/eai_api.c` | `EAI_API` functions listed above | Surface for the Python bindings |
| eIPC listener | `include/eai/eipc_listener.h`, `src/eipc_listener.c` | `eai_eipc_listener_init`, `_start`, `_accept`, `_receive_intent`, `_send_ack`, `_receive_chat`, `_send_chat_response`, `_close`, `_stats` | Wraps `eipc_server_*`; decodes intents with `eipc_intent_from_json` and chat requests with `eipc_chat_request_from_json` |

```mermaid
flowchart LR
  TYPES["types.h: eai_status_t"] --> RC["runtime_contract"]
  MAN["manifest"] --> RC
  CFG["config and profiles"] --> TOOLS["tool registry and built-ins"]
  SEC["security context"] --> TOOLS
  ADP["adaptive store"] --> TOOLS
  RC --> API["eai_api exported surface"]
  LIS["eipc_listener (EAI_EIPC_ENABLED)"] --> EIPCSDK["eipc_c SDK"]
  LOG["log"] --> RC
```

### `platform/`: eai_platform

- **Path and build:** `platform/CMakeLists.txt` builds `eai_platform` (`STATIC`) from `src/platform.c`, `platform_linux.c`, `platform_windows.c`, `platform_container.c`, `eai_api_platform.c`, plus HAL sources chosen by host: Windows (`src/hal/windows/*`), or Unix (`src/hal/linux/core_linux.c`, `memory_linux.c`, `gpio_linux.c`, `src/hal/posix/timer_posix.c`, and with options `EAI_HAL_THREAD`, `EAI_HAL_FS`, `EAI_HAL_NET` the POSIX thread, fs and net sources). `src/platform_eos.c` is added with `EAI_PLATFORM_EOS`.
- **Responsibility:** detect the host, provide an `eai_platform_ops_t` adapter (`init`, `get_device_info`, `read_gpio`, `write_gpio`, `get_memory_info`, `get_cpu_temp`, `shutdown`) and a composable HAL (`eai_platform_hal_t`) of sub-vtables.
- **Public interface:** `platform/include/eai/platform.h` and eight HAL headers: `hal_core.h`, `hal_memory.h`, `hal_thread.h`, `hal_fs.h`, `hal_net.h`, `hal_timer.h`, `hal_gpio.h` (`eai_hal_gpio_ops_t`: `configure`, `read`, `write`, `set_interrupt`, `get_capabilities`), `hal_accel.h` (`eai_hal_accel_ops_t`: `enumerate_devices`, `get_capabilities`, `get_info`; types CPU, GPU, NPU, DSP).
- **Internal structure:** adapters in `src/platform_*.c`; HAL implementations in `src/hal/<os>/`. Sources for Android, macOS, iOS, container, Zephyr, FreeRTOS and bare-metal exist under `src/hal/` but `platform/CMakeLists.txt` lists only the Windows, Linux and POSIX ones; the Android and macOS HAL files are therefore not compiled either (the Unix branch uses the Linux sources on those hosts).
- **Dependencies:** `eai_common`; `pthread` (not on Android), `ws2_32` and `ntdll` on Windows; eos headers `eos/system.h`, `eos/gpio.h`, `eos/memory.h`, `eos/thermal.h` for the EoS adapter.
- **Tests:** `tests/test_platform.c`, `test_hal_core.c`, `test_platform_hal.c`, `test_hal_subsystems.c` (CTest `eai_platform_tests`, `eai_hal_core_tests`, `eai_platform_hal_tests`, `eai_hal_subsystem_tests`).
- **Design placement:** the catalog places BSP/HAL in eos and ADR-206 keeps HAL and drivers in eos. No design row places a second HAL inside an L7 component; see [Gaps](#gaps).

```mermaid
flowchart TB
  DET["eai_platform_detect (platform.c)"] --> LNX["platform_linux.c"]
  DET --> WIN["platform_windows.c"]
  DET --> CON["platform_container.c"]
  DET -.->|"EAI_PLATFORM_EOS"| EOSAD["platform_eos.c"]
  LNX --> HALU["hal/linux and hal/posix: core, memory, gpio, timer, thread, fs, net"]
  WIN --> HALW["hal/windows: core, memory, thread, fs, net, timer"]
  EOSAD --> EOSH["eos headers: system, gpio, memory, thermal"]
  NOTB["hal/android, macos, ios, container, zephyr, freertos, baremetal: present, not compiled"]
```

### `min/`: eai_min

- **Path and build:** `min/CMakeLists.txt` builds `eai_min` (`STATIC`) from ten sources; `src/runtime_llama.c` is added with `EAI_LLAMA_CPP`, which also defines `EAI_LLAMA_CPP_ENABLED` and links `llama` when `find_package(llama QUIET)` finds it.
- **Responsibility:** a small-device runtime and agent stack ("EAI-Min").
- **Dependencies:** `eai_common`; `ws2_32` on Windows; optional `llama`.
- **Tests:** `tests/test_min.c`, `test_agent.c`, `test_memory.c` (CTest `eai_min_tests`, `eai_agent_tests`, `eai_memory_tests`).

| Part | Files | Public interface | Notes | Target (EI20, EI33) |
| --- | --- | --- | --- | --- |
| Runtime and stub backend | `include/eai_min/runtime.h`, `src/runtime.c` | `eai_min_runtime_create`, `eai_min_runtime_load`, `eai_min_runtime_infer`, `eai_min_runtime_destroy`; `eai_runtime_stub_ops` | `eai_min_runtime_create` maps `EAI_RUNTIME_LLAMA_CPP` to `eai_runtime_llama_ops` only when built with llama.cpp and every other selection to `eai_runtime_stub_ops`; the stub runs an "EAIM" dense model when the file parses and otherwise answers with placeholder text | Stays in eAI; stub success becomes an explicit error (EI20) |
| llama.cpp backend | `include/eai_min/runtime_llama.h`, `src/runtime_llama.c` | `eai_runtime_llama_ops` | Optional | eLLM; the EI20 record states whether it stays as a fallback |
| Agent loop | `include/eai_min/agent.h`, `src/agent.c` | `eai_min_agent_init`, `_set_adaptive`, `_run`, `_step`, `_reset`; `EAI_AGENT_MAX_ITERATIONS` 10, `EAI_AGENT_PROMPT_MAX` 4096 | Think, act, observe with tool calls | eFlow |
| Router | `include/eai_min/router.h`, `src/router.c` | `eai_min_router_init`, `_set_cloud`, `_decide`, `_infer_cloud`; `EAI_ROUTE_LOCAL`, `EAI_ROUTE_CLOUD`, `EAI_ROUTE_AUTO` | HTTP client over host sockets, 5000 ms default timeout field | Register V1018 places cloud routing with eAI/eFlow; EI33 lists it as unowned |
| KV memory | `include/eai_min/memory_lite.h`, `src/memory_lite.c` | `eai_mem_lite_*`; `EAI_MEM_MAX_ENTRIES` 128 | Agent memory | Not placed (AO03 gives scoped memory to eDB/eSec) |
| Sensor manager | `include/eai_min/sensor.h`, `src/sensor.c` | 14 sensor types; states `EAI_SENSOR_OK`, `_STALE`, `_FAULT`, `_OFFLINE` | Sensor registry with an 8-sample filter window and staleness | Not placed (catalog: eos sensor service, S2-56) |
| Power manager | `include/eai_min/power.h`, `src/power.c` | `eai_min_power_init`, `_update`, `_state`, `_should_infer`, `_set_battery`, `_set_cpu_temp`, `_report`; states FULL, ECO, LOW, CRITICAL | Power-gated inference | Not placed (G11 resource admission is eAI) |
| Compression advisor | `include/eai_min/compression.h`, `src/compression.c` | `eai_min_compress_recommend_quant`, `_estimate_quality`, `_estimate_speedup`, `_pruning_threshold`, `_analyze`, `_report`; quant levels F32 to Q3_K | Estimates only, no measurement | Not placed (J04 is eAI engineering tools) |
| Lite observability | `include/eai_min/observability_lite.h`, `src/observability_lite.c` | `eai_min_obs_*`; health `EAI_HEALTH_OK`, `_DEGRADED`, `_CRITICAL`, `_UNKNOWN` | Counters and latency | Not placed (J09 is eAI metrics) |
| Lite security | `include/eai_min/security_lite.h`, `src/security_lite.c` | `eai_min_sec_init`, `_verify_boot`, `_verify_model`, `_sanitize_input`, `_add_injection_pattern`, `_audit`, `_check_tool`, `_audit_count`, `_audit_dump` | In-memory audit ring (`EAI_AUDIT_MAX_ENTRIES` 256) | Not placed (Z1 audit is eSec; J12 is eAI + eSec) |
| Update helper | `include/eai_min/update.h`, `src/update.c` | `eai_min_update_init`, `_prepare`, `_verify`, `_apply`, `_rollback`, `_set_current`, `_state`, `_progress`; types MODEL, ADAPTER, FIRMWARE, CONFIG | Staged file update with rollback | eFirmware (V1020 keeps model-update continuity joint with eAI) |

```mermaid
flowchart LR
  RT["runtime.c: create, load, infer"] -->|"EAI_LLAMA_CPP"| LL["runtime_llama.c"]
  RT --> STUB["eai_runtime_stub_ops: EAIM dense or placeholder"]
  AG["agent.c"] --> RT
  AG --> MEM["memory_lite.c"]
  AG --> TR["tool registry (common)"]
  RO["router.c: local or cloud"] -.-> CLOUD["cloud endpoint"]
  PW["power.c"] -.-> RT
  SEN["sensor.c"]
  OBS["observability_lite.c"]
  SL["security_lite.c"]
  UP["update.c"]
```

### `framework/`: eai_framework

- **Path and build:** `framework/CMakeLists.txt` builds `eai_framework` (`STATIC`) from 18 sources; links `m` on Unix and `ws2_32` on Windows.
- **Responsibility:** a gateway-class orchestration layer ("EAI-Framework").
- **Dependencies:** `eai_common`.
- **Tests:** `tests/test_framework.c`, `test_ekf.c`, `test_sensor_fusion.c`, and on hosts with sockets `test_modbus.c`, `test_mqtt.c` with `tests/test_net_util.h` (CTest `eai_framework_tests`, `eai_ekf_tests`, `eai_sensor_fusion_tests`, `eai_modbus_tests`, `eai_mqtt_tests`).

| Part | Files (`framework/`) | Public functions | Target (EI20, EI33) and register entry |
| --- | --- | --- | --- |
| Runtime manager | `runtime_manager.{h,c}` | `eai_fw_rtmgr_init`, `_add`, `_load_model`, `_infer`, `_select`, `_shutdown` | Stays in eAI (J06 inference scheduler is eAI) |
| Orchestrator | `orchestrator.{h,c}` | `eai_fw_orch_init`, `_load_workflow`, `_run`, `_step`, `_pause`, `_resume`, `_reset` | eFlow |
| Connectors | `connector.h`, `connector_mqtt.c`, `connector_opcua.c`, `connector_modbus.c`, `connector_can.c` | `eai_fw_conn_mgr_init`, `eai_fw_conn_add`, `eai_fw_conn_find`, `eai_fw_conn_connect_all`, `eai_fw_conn_disconnect_all`; ops `eai_connector_{mqtt,opcua,modbus,can}_ops` | Behind the actuator owner (EI20); S2-58 domain adapters |
| Memory | `memory.{h,c}` | `eai_fw_mem_init`, `_set`, `_delete`, `_gc`, `_save`, `_load` | Not placed (AO03 eDB/eSec) |
| Policy | `policy.{h,c}` | `eai_fw_policy_init`, `_add_rule`, `_check`, `_dump` | EI33 lists it as unowned; ADR-207 gives request policy to eFlow and eSec |
| Guardrails | `guardrails.{h,c}` | `eai_fw_guard_init`, `_add_rule`, `_check_input`, `_check_output`, `_set_autonomy`, `_set_rate_limit`, `_check_rate`, `_kill_switch`, `_is_operational`, `_report` | EI33 lists it as unowned; J12 "AI security" is eAI + eSec |
| Observability | `observability.{h,c}` | `eai_fw_obs_init`, `_counter_inc`, `_gauge_set`, `_span_start`, `_span_end`, `_dump_metrics`, `_dump_spans` | Not placed in EI33; J09 is eAI metrics |
| Adaptive learning | `adaptive.{h,c}` | `eai_fw_adaptive_init`, `_shutdown`, `_should_train`, `_run_training_cycle`, `_update_preferences`, `_record_feedback` | EI33 lists it as unowned |
| Federated learning | `federated.{h,c}` | `eai_fw_fed_init`, `_set_runtime`, `_add_participant`, `_remove_participant`, `_start_round`, `_submit_update`, `_aggregate`, `_apply_privacy`, `_round_complete`, `_training_complete`, `_report` | EI33 lists it as unowned; J08 places it in the eAI research lane |
| Update manager | `update_manager.{h,c}` | `eai_fw_updmgr_init`, `_set_authenticator`, `_set_partitions`, `_check_update`, `_stage`, `_verify`, `_apply`, `_rollback`, `_confirm_boot`, `_in_maintenance_window`, `_report` | eFirmware |
| Secure-boot module | `secure_boot.{h,c}` | `eai_fw_secboot_init`, `_add_chain_entry`, `_verify_chain`, `_add_key`, `_revoke_key`, `_generate_attestation`, `_check_integrity`, `_is_verified`, `_report` | eBoot |
| SBOM tracking | `supply_chain.{h,c}` | `eai_fw_sc_init`, `_add_component`, `_set_vendor_trust`, `_verify_component`, `_verify_all`, `_flag_vulnerability`, `_count_by_trust`, `_license_compatible`, `_report` | EI33 lists it as unowned |
| Sensor fusion and EKF | `sensor_fusion.{h,c}`, `ekf.{h,c}` | `eai_fw_fusion_*` (methods weighted average, Kalman, majority and unanimous vote, max, min; source states OK, STALE, FAILED, EXCLUDED; per-group stale timeout); `eai_ekf_init`, `_predict`, `_update`, `_state`, `_variance` | EI33 lists it as unowned; H07 and V1012 place fusion with eos control and eAI |
| Network-security helpers | `network_security.{h,c}` | `eai_fw_netsec_*` (certificate store, pinning, revocation, sessions, key rotation, expiry reports) | EI33 lists it as unowned |

```mermaid
flowchart TB
  ORCH["orchestrator"] --> RTM["runtime_manager"]
  ORCH --> CM["connector manager"]
  ORCH --> POL["policy"]
  ORCH --> TOOLS["tool registry (common)"]
  CM --> MQTT["connector_mqtt"]
  CM --> OPC["connector_opcua"]
  CM --> MB["connector_modbus"]
  CM --> CAN["connector_can"]
  RTM --> OPS["eai_runtime_ops_t backends"]
  FUS["sensor_fusion"] --> EKF["ekf"]
  ADP["adaptive"] --> RTM
  FED["federated"] --> RTM
  GRD["guardrails"]
  OBS["observability"]
  MEM["memory"]
  UPD["update_manager"]
  SB["secure_boot"]
  SC["supply_chain"]
  NS["network_security"]
```

### `bci/`: eai_bci

- **Path and build:** `bci/CMakeLists.txt` builds `eai_bci` (`STATIC`) from 16 sources, linked to `eai_common` and `eai_platform`. Options: `EAI_BCI_SIMULATOR` (ON), `EAI_BCI_OPENBCI`, `EAI_BCI_EMOTIV`, `EAI_BCI_MUSE`, `EAI_BCI_TINYML` (OFF).
- **Responsibility:** acquire biosignals, preprocess, decode to intents, and deliver intents to an output sink or over eIPC.
- **Public interface:** `api.h` (`eai_bci_create`, `_start`, `_stop`, `_poll`, `_get_intent`, `_get_signal`, `_get_channel_count`, `_get_sample_rate`, `_get_samples_processed`, `_destroy`, `_version`); `device.h` (`eai_bci_device_ops_t`: `init`, `start_stream`, `stop_stream`, `read_samples`, `calibrate`, `get_impedance`, `shutdown`); `decoder.h` (`eai_bci_decoder_ops_t`: `init`, `decode`, `reset`, `shutdown`); `output.h` (`eai_bci_output_ops_t`: `init`, `execute`, `shutdown`); `pipeline.h`, `signal.h`, `plugin.h`, `config.h`, `device_manager.h`, `eipc.h`.
- **Internal structure:** devices `device_simulator.c`, `device_openbci.c`, `device_emotiv.c`, `device_muse.c`; decoders `decoder_threshold.c`, `decoder_snn.c`; outputs `output_log.c`, `output_gpio.c`; `signal.c` (ring buffer, IIR and notch preprocessing, band power); `pipeline.c`; `plugin_registry.c`; `bci_config.c`; `bci_eipc.c` (JSON intents over eIPC); `connector_bci.c` (bridge into the framework connector manager, compiled only when the preprocessor symbols `EAI_BUILD_BCI` and `EAI_BUILD_FRAMEWORK` are defined, which no CMake file does); `api.c`. The Emotiv and Muse adapters return zero-filled sample blocks; the TinyML decoder name resolves to NULL because no source defines it (`bci/src/api.c`).
- **Limits:** `EAI_BCI_MAX_CHANNELS` 8, `EAI_BCI_RING_SIZE` 256, `EAI_BCI_MAX_CLASSES` 8 (`bci/include/eai_bci/types.h`).
- **Tests:** `tests/test_bci_signal.c`, `test_bci_device.c`, `test_bci_pipeline.c`, `test_bci_api.c`; `ci.yml` also builds and runs them with `EAI_BCI_OPENBCI=ON`; pytest `tests/unit/test_unit_bci_pipeline.py`.
- **Target:** eNI is the single BCI owner (EI20, `architecture.md` §2 eNI row).

```mermaid
flowchart LR
  DEV["device: simulator, openbci, emotiv, muse"] --> SIG["signal.c: ring buffer, IIR, notch"]
  SIG --> DEC["decoder: threshold, snn"]
  DEC --> OUT["output: log, gpio"]
  DEC -.-> EIPCB["bci_eipc.c: JSON intent"]
  PIPE["pipeline.c"] --> DEV
  PIPE --> DEC
  PIPE --> OUT
  API["api.c: eai_bci_*"] --> PIPE
  PLUG["plugin_registry.c"] -.-> PIPE
```

### `models/`: eai_models

- **Path and build:** `models/CMakeLists.txt` builds `eai_models` (`STATIC`) from `models/models.c`, always (no option).
- **Responsibility and interface:** `eai_model_list` (`models/models.h`) returns a static table of 12 entries (name, family, quantization, tier, RAM and storage figures, licence string, GGUF file name). No weights are stored.
- **Dependencies:** `eai_common`. **Tests:** `tests/test_models.c` (`eai_model_tests`).
- **Target:** LLM catalogue moves to eLLM (EI20). Register J01 places "model registry metadata" with eAI; the catalogue is LLM-specific and not a registry with provenance.

### `accel/`: eai_accel

- **Path and build:** `accel/CMakeLists.txt` builds `eai_accel` (`STATIC`) from `src/tensor.c`, `src/accel.c`, `src/backend_cpu.c`; `src/backend_vulkan.c` (`EAI_ACCEL_VULKAN`), `src/backend_coreml.m` (`EAI_ACCEL_COREML` on Apple, links Foundation and CoreML) and `src/backend_qnn.c` (`EAI_ACCEL_QNN`) are optional.
- **Responsibility:** typed tensors and a backend-dispatched compute graph; the seed of the design's tensor runtime and accelerator delegates.
- **Public interface:** dtypes F32, F16, BF16, INT8, INT4, Q4_0, Q4_1, Q8_0, INT32; ops MATMUL, CONV2D, RELU, SOFTMAX, LAYERNORM, EMBEDDING, ATTENTION, ADD, MUL, RESHAPE, TRANSPOSE, CUSTOM; backend types CPU, VULKAN, COREML, QNN, CUDA; `eai_accel_backend_ops_t` (`init`, `can_handle`, `prepare`, `execute`, `get_info`, `shutdown`); registry of up to `EAI_MAX_ACCEL_BACKENDS` 8.
- **Internal structure:** `eai_accel_dispatch` requires a registered CPU backend (`EAI_ERR_DELEGATE` otherwise), asks non-CPU backends `can_handle` per op, and executes the whole graph on the CPU backend. The CPU backend accepts float32 MATMUL, ADD, MUL, RELU, SOFTMAX and LAYERNORM and returns `EAI_ERR_UNSUPPORTED` for other graphs; missing kernels are open issue [eAI#146](https://github.com/embeddedos-org/eAI/issues/146). The optional backends return `EAI_ERR_NOT_IMPLEMENTED` from compute.
- **Dependencies:** `eai_common`, `m`. **Tests:** `tests/test_accel.c`, `test_tensor.c`, `test_accel_backend.c` (`eai_accel_tests`, `eai_tensor_tests`, `eai_accel_backend_tests`).

```mermaid
flowchart LR
  G["eai_compute_graph_t"] --> D["eai_accel_dispatch"]
  D -->|"can_handle query"| NB["non-CPU backends: vulkan, coreml, qnn"]
  D -->|"execute whole graph"| CPU["backend_cpu.c: F32 matmul, add, mul, relu, softmax, layernorm"]
  NB -.->|"compute returns EAI_ERR_NOT_IMPLEMENTED"| X["no execution"]
  T["tensor.c: create, view, destroy"] --> G
```

### `formats/`: eai_formats

- **Path and build:** `formats/CMakeLists.txt` builds `eai_formats` (`STATIC`) from `src/gguf_loader.c`, `src/onnx_loader.c`, `src/format_registry.c`; links `eai_common` and `eai_accel`.
- **Responsibility and interface:** `eai_format_detect` and `eai_format_load`; GGUF header, metadata and tensor-info parsing (`eai_gguf_load`, `eai_gguf_get_int`, `eai_gguf_get_tensor`, `eai_gguf_free`); ONNX protobuf parsing (`eai_onnx_load`, `eai_onnx_free`). `eai_onnx_to_graph` returns `EAI_ERR_NOT_IMPLEMENTED`.
- **Tests:** `tests/test_formats.c`, `test_formats_extended.c` (`eai_format_tests`, `eai_format_ext_tests`); `tests/test_convert.c` with `tools/convert/eai_convert.c` (`eai_convert_tests`).

### `cli/`: the eai command

- **Path and build:** `cli/CMakeLists.txt` builds the executable `eai` from `cli/src/main.c`, linked to `eai_common`, `eai_min`, `eai_framework`, `eai_platform`; with `EAI_BUILD_TOOLS`, `EAI_BUILD_ACCEL` and `EAI_BUILD_FORMATS` it also compiles `tools/*/*.c` and links `eai_accel` and `eai_formats`. The root CMake file turns the CLI off for `Generic` (bare-metal) targets.
- **Interface:** commands and flags in [EXECUTION-FLOW.md](EXECUTION-FLOW.md#entry-points). `eai run` with variant `min` creates the EAI-Min runtime with `EAI_RUNTIME_LLAMA_CPP` and loads `models/phi-mini-q4.gguf`; with variant `framework` it registers `eai_runtime_stub_ops`, adds the connectors named in the configuration, initialises policy, observability and the orchestrator, prints a summary and exits.
- **Tests:** `tests/test_cli_run_options.cmake` (`eai_cli_run_options_tests`).

### `tools/`: developer tools

- `tools/bench/eai_bench.c` (`eai_bench_main`): times F32 MATMUL through `eai_accel_dispatch` on the CPU backend.
- `tools/convert/eai_convert.c` (`eai_convert_main`): parses a `.gguf` or `.onnx` input, prints counts and "Conversion complete."; it writes no output file and applies no `--quantize` option.
- `tools/profile/eai_profile.c` (`eai_profile_main`): repeated dispatch of a small graph for timing.
- Register J03 (model conversion) and J04 (model optimization) are eAI responsibilities; neither is implemented by these tools.

### `bindings/`: C++ and Python

- `bindings/cpp/eai.hpp`, `bindings/cpp/eai_bci.hpp`: header-only wrappers over the C APIs.
- `bindings/python/eai/` (`core.py`, `platform.py`, `accel.py`) loads `libeai.so` or `libeai.dylib` through `ctypes.CDLL`; `bindings/python/eai_bci/` (`core.py`, `pipeline.py`) loads `libeai_bci_shared`. Packaging: `bindings/python/pyproject.toml` (scikit-build-core, version 3.0.1) and `setup.py` (0.2.0).
- No CMake target produces those shared libraries (`EAI_BUILD_SHARED` is declared and unused); see [Gaps](#gaps).
- Tests: `tests/unit/test_unit_core.py` (README, "Test", states the Python suites mostly exercise reference code or a stubbed core).

### `profiles/`: deployment profiles

Six YAML-style files, `profiles/{adaptive-edge,bci-assistive,industrial-gateway,mobile-edge,robot-controller,smart-camera}/profile.yaml`, each with `ai.variant`, `ai.mode`, `runtime.providers`, `tools`, `connectors`, `policy` (`cloud_fallback`, `max_inference_ms`, `max_memory_mb`), `observability` and `hardware` keys. `eai_config_load_file` reads the keys it knows; the same six names also exist as built-in specifications in `common/src/config.c`. In the target these become composer inputs (embeddedos-stack, ADR-203), not a second profile authority.

### `tests/`: test suites

- `tests/CMakeLists.txt` registers 31 CTest tests (listed per subsystem above) and strips `NDEBUG` so assertions run in Release builds. `tests/test_emulation_simulation.c` and `tests/test_performance_benchmarks.c` are not registered and no workflow builds them.
- pytest suites: `tests/unit/` (`test_unit_core.py`, `test_unit_bci_pipeline.py`, `test_unit_conanfile.py`), `tests/functional/test_functional_e2e.py`, `tests/performance/test_performance_benchmarks.py`, `tests/simulation/test_emulation_simulation.py`; driver [run_all_tests.py](../../run_all_tests.py); coverage configuration [.coveragerc](../../.coveragerc) and [codecov.yml](../../codecov.yml).

### `cmake/`: toolchains and presets

`cmake/toolchains/` holds eight toolchain files: `toolchain-android-ndk.cmake`, `toolchain-arm-cortex-a-linux.cmake`, `toolchain-arm-cortex-m0plus.cmake`, `toolchain-arm-cortex-m33.cmake`, `toolchain-arm-cortex-m4.cmake`, `toolchain-arm-cortex-m7.cmake`, `toolchain-ios.cmake`, `toolchain-riscv32.cmake`; a second copy `cmake/toolchain-arm-cortex-m4.cmake` sits one level up. [CMakePresets.json](../../CMakePresets.json) defines `linux-x64-debug`, `linux-x64-release`, `linux-arm64-release`, `windows-x64-debug`, `windows-x64-release`, `macos-x64-release`, `macos-arm64-release`, `cortex-m4-release`, `cortex-m7-release`, `container-x64-release`. Only the Cortex-M4 toolchain is exercised in an allowlisted workflow (`ci.yml` job `build-arm`).

### `ci/`: scripts and images

`ci/build-all.sh`, `build-linux-native.sh`, `build-macos.sh`, `build-windows.bat`, `build-android.sh`, `build-arm-cross.sh`, `test-all.sh`, `test-docker-matrix.sh`, `test-qemu-arm.sh` (QEMU user-mode runs for aarch64, arm and riscv64) are developer scripts; no workflow calls them. `ci/docker/Dockerfile.{alpine,arm64,asan,clang}` are used by the `hal-docker` job of `cross-platform-hal.yml`.

### `.github/workflows/`: automation

16 workflow files; job-level detail and allowlist status are in [EXECUTION-FLOW.md](EXECUTION-FLOW.md#build-test-and-release-flow).

### Build and packaging manifests

The root [CMakeLists.txt](../../CMakeLists.txt) declares project `EAI` 0.2.0 (C11), the module options (`EAI_BUILD_MIN`, `EAI_BUILD_FRAMEWORK`, `EAI_BUILD_BCI`, `EAI_BUILD_CLI`, `EAI_BUILD_ACCEL`, `EAI_BUILD_FORMATS` ON; `EAI_BUILD_TESTS`, `EAI_BUILD_TOOLS`, `EAI_BUILD_SHARED` OFF), ten `EAI_PLATFORM_*` options, three `EAI_ACCEL_*` options, `EAI_EIPC_ENABLED`, `EAI_LLAMA_CPP` and `EAI_BUILD_ADAPTIVE`, and auto-selects Windows, macOS, Android or bare-metal adapters. [build.yaml](../../build.yaml) is the ebuild descriptor (cmake backend, nine targets). [conanfile.py](../../conanfile.py) and [vcpkg.json](../../vcpkg.json) declare no dependencies. [Dockerfile](../../Dockerfile) has stages `builder-gcc`, `builder-clang`, `builder-base`, `test-runner`, `dev`; [docker-compose.yml](../../docker-compose.yml) wires them. [Doxyfile](../../Doxyfile) generates API docs.

### `docs/track1/`: design notes

Five notes: `runtime-api.md` (inference as a service, "design sketch"), `accelerator-hal-delegate.md` (delegate interface, "design, pre-implementation"), `accelerator-hal-ternary-tier.md`, `federated-learning-edge.md`, `silicon-roster.md`. Their reconciliation with the organisation design is in the [README](README.md#in-repository-design-documents).

### `docs/bci/`: BCI documents

`docs/bci/architecture.md` (module shape), `docs/bci/getting_started.md` (simulator quick start), `docs/bci/intent-decoder-contract.md` (contract BIO2, "docs only"). The architecture note lists outputs (keyboard, cursor, prosthetic) and decoders (TinyML, ML bridge) that have enum values but no implementation in `bci/src/`. All three move to eNI with the code (EI20).

### Publication material

`docs/book/` (book source `book.md`, bibliography, images; built by `book-build.yml`), `docs/wiki/` (six pages), `docs/site/` (static site deployed by `deploy-pages.yml`), `docs/videos/eai_marketing.mp4` (built by `video-build.yml` from `promo/`), `docs/screenshots/`, and `docs/porting-guide.md` (adding a platform adapter through the HAL sub-vtables; agrees with [`platform/`](#platform-eai_platform)). These describe the project; none is a design authority.

### Compliance and quality documents

`docs/compliance/` (seven files, including `ISO_25000_SQuaRE.md`, `ISO_20243_OTTPS.md`, `ISO_15288_lifecycle.md`, `traceability_matrix.md`, `risk_register.md`, `audit_log.md`, `OSS_compliance.md`) and `docs/qms/quality_management_system.md`. The public audit lists the compliance documents as EAI-01; `traceability_matrix.md` cites source files such as `kernel/src/task.c` that do not exist in this repository. Cleanup is EI16.

### `promo/`: promotional video

`promo/promo_scene.py` (manim scene) and `promo/generate_audio.py` (edge-tts narration, mutagen); built by `video-build.yml`. Not part of any runtime or build output.

### Agent scaffolding and developer reference

`.ai/` holds ten role prompts (architect, backend, docs, frontend, performance, planner, release, reviewer, security, testing) marked "generated: eos-ai-scaffold"; [AGENTS.md](../../AGENTS.md), [CLAUDE.md](../../CLAUDE.md), [MODES.md](../../MODES.md), [ORCHESTRATION.md](../../ORCHESTRATION.md), [QUALITY.md](../../QUALITY.md), [TESTING.md](../../TESTING.md), [VERIFY.md](../../VERIFY.md), [TASKS.md](../../TASKS.md), [MEMORY.md](../../MEMORY.md) and [HANDOFF.md](../../HANDOFF.md) set coding-agent process rules; [llms.txt](../../llms.txt) and [llms-full.txt](../../llms-full.txt) are model-readable summaries; [CODE_STRUCTURE.md](../../CODE_STRUCTURE.md) (1084 lines) is a developer reference for `common/`, `min/`, `framework/`, the platform adapters, the CLI and profiles. These belong to AI coding governance, which `architecture.md` §5.4 keeps distinct from runtime agent control.

### Governance and licence files

MIT licence ([LICENSE](../../LICENSE), [NOTICE](../../NOTICE), `.reuse/dep5`), vulnerability policy ([SECURITY.md](../../SECURITY.md)), contributor rules, citation metadata ([CITATION.cff](../../CITATION.cff), version 3.0.0) and `docs/manifest.json` (organisation manifest, licence field "Apache-2.0"). Version and licence disagreements are EI35 items; see [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md#gaps).

## Extension points

| Extension point | Type | Where registered |
| --- | --- | --- |
| Inference backend | `eai_runtime_ops_t` | `eai_runtime_init` (`common/src/runtime_contract.c`); selected by `eai_min_runtime_create` (`min/src/runtime.c`); `eai_fw_rtmgr_add` (`framework/src/runtime_manager.c`) |
| Accelerator backend | `eai_accel_backend_ops_t` | `eai_accel_register` (`accel/include/eai/accel.h`) |
| Field connector | `eai_connector_ops_t` (`connect`, `disconnect`, `read`, `write`, `subscribe`) | `eai_fw_conn_add` (`framework/include/eai_fw/connector.h`) |
| Agent tool | `eai_tool_t` | `eai_tool_register` (`common/include/eai/tool.h`) |
| BCI device, decoder, output | `eai_bci_device_ops_t`, `eai_bci_decoder_ops_t`, `eai_bci_output_ops_t` | `bci/include/eai_bci/device.h`, `decoder.h`, `output.h`; plugins through `eai_bci_plugin_register` (`bci/include/eai_bci/plugin.h`) |
| Platform adapter and HAL | `eai_platform_ops_t`, `eai_platform_hal_t` | `platform/include/eai/platform.h`; porting steps in `docs/porting-guide.md` |
| Deployment profile | Built-in specification or YAML-style file | `eai_config_load_profile` and `eai_config_load_file` (`common/include/eai/config.h`); `eai run --profile` and `--config` (`cli/src/main.c`) |

## EI20 decomposition map

ADR-207 decision 4 and EI20 keep model admission and the tensor runtime in eAI and move everything else. Current location at `f90c374`:

| Responsibility | Current paths | Target owner (EI20) |
| --- | --- | --- |
| Field-protocol read and write paths | `framework/src/connector_mqtt.c`, `connector_opcua.c`, `connector_modbus.c`, `connector_can.c`; `write` operation in `framework/include/eai_fw/connector.h` | Behind the actuator owner |
| Agent loop, orchestration, built-in tools | `min/src/agent.c`, `framework/src/orchestrator.c`, `common/src/tools_builtin.c` | eFlow |
| Secure boot | `framework/src/secure_boot.c` | eBoot |
| Update | `min/src/update.c`, `framework/src/update_manager.c` | eFirmware |
| BCI | `bci/` (including `bci/src/output_gpio.c`, `bci/src/output_log.c`), `docs/bci/`, `bindings/python/eai_bci/`, `bindings/cpp/eai_bci.hpp` | eNI |
| LLM catalogue and llama runtime | `models/models.c`, `min/src/runtime_llama.c` | eLLM (the EI20 record states whether the llama.cpp backend stays as a fallback) |
| Model admission and tensor runtime | `common/src/runtime_contract.c`, `common/src/manifest.c`, `accel/`, `formats/` | Stays in eAI |
| Parts EI20 does not place | `min/src/router.c`, `framework/src/policy.c`, `guardrails.c`, `adaptive.c`, `federated.c`, `sensor_fusion.c`, `ekf.c`, `supply_chain.c`, `network_security.c`, `common/src/adaptive.c` | EI33 ([eAI#201](https://github.com/embeddedos-org/eAI/issues/201)) |
| Parts neither EI20 nor EI33 places | `platform/` HAL; `min/src/sensor.c`, `power.c`, `compression.c`, `observability_lite.c`, `memory_lite.c`, `security_lite.c`; `framework/src/memory.c`, `observability.c`; `common/src/eipc_listener.c` and `eai serve` | None (see Gaps) |

## Current state

- All eight libraries are `STATIC` (`common/CMakeLists.txt`, `platform/CMakeLists.txt`, `min/CMakeLists.txt`, `framework/CMakeLists.txt`, `bci/CMakeLists.txt`, `models/CMakeLists.txt`, `accel/CMakeLists.txt`, `formats/CMakeLists.txt`).
- `EAI_BUILD_SHARED` is declared in [CMakeLists.txt](../../CMakeLists.txt) and read by no target; `bindings/python/pyproject.toml` passes `-DEAI_BUILD_SHARED=ON`.
- The tensor runtime executes on the CPU backend only; other backends answer `can_handle` and do not execute (`accel/src/accel.c`).
- The latest commit before this set adds BCI contract documentation (`docs/bci/intent-decoder-contract.md`, commit `f90c374`).

## Target state (v10.2.1)

- eAI holds the model admission component and the tensor runtime and delegates; every other responsibility in the decomposition map has moved to its owner (EI20, ADR-207 decision 4).
- An accelerator delegate calls an approved OS driver and never maps arbitrary registers; embedded weights are authenticated, versioned data (`architecture.md` §5.4; register L08, V1016).
- EC11 is implemented by eAI and, through an adapter, by eLLM (EI20).
- ebuild's overlapping `model` and `quantize` commands are reassigned to eAI (`architecture.md` §2, EI21), which gives `tools/convert` a real conversion role (register J03, J04).
- Research adapters for silicon and model compilation (EB:B17) and the accelerator research interface (EI13) are optional (register V1025, V1026, V1035).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| Responsibilities owned elsewhere in the target design still live in eAI | Decomposition map above | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| BCI work continues in eAI while the design names eNI as the single BCI owner | `docs/bci/intent-decoder-contract.md` (commit `f90c374`); `architecture.md` §2 eNI row | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| Design names no target owner for the router, policy, guardrails, adaptive and federated hooks, fusion and EKF, SBOM tracking and network helpers | `min/src/router.c`, `framework/src/*.c` listed in the map | [eAI#201](https://github.com/embeddedos-org/eAI/issues/201), EI33 |
| The capability register already places several of those parts with eAI (H07 and V1012 fusion, J08 federated research lane, J09 AI observability, J12 AI security, V1018 cloud routing, AO04 budgets), so the ownership table (`architecture.md` §2), EI20 and EI33 disagree with the register | `baseline/capability-register.json` entries H07, V1012, J08, J09, J12, V1018, AO04; EI33 acceptance criteria | tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) (design package) |
| eAI's own HAL (`platform/include/eai/hal_*.h`, including GPIO output and accelerator enumeration) and the EAI-Min sensor, power, compression, lite observability, KV memory and lite security parts, the framework memory and observability parts and the eIPC listener have no place in the design: neither EI20 nor EI33 names them, and the catalog gives BSP/HAL to eos (ADR-206) | Parts listed in the last map row; catalog row "BSP/HAL"; EI20 and EI33 acceptance criteria | tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) (design package) |
| No model admission component exists as a separate part | Component table; `architecture.md` §1.2 L7 row ("eAI admission absent") | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| Accelerator backends are host-side libraries; no delegate goes through an approved eos driver and no non-CPU backend executes | `accel/src/accel.c`, `accel/src/backend_*.c`; `docs/track1/accelerator-hal-delegate.md` is a design note | EI13 ([epu#3](https://github.com/embeddedos-org/epu/issues/3)) |
| ebuild `model` and `quantize` commands overlap eAI `tools/convert`, and `eai convert` reports completion without producing output | `architecture.md` §2 ebuild row; `tools/convert/eai_convert.c` | EI21; EI28 ([.github#61](https://github.com/embeddedos-org/.github/issues/61)) |
| Python bindings expect shared libraries that the CMake build does not produce | `EAI_BUILD_SHARED` unused; `bindings/python/eai/core.py`; `bindings/python/eai_bci/core.py` | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
| Emotiv and Muse adapters return zero-filled samples with `EAI_OK` | `bci/src/device_emotiv.c`, `bci/src/device_muse.c` | EI28 ([.github#61](https://github.com/embeddedos-org/.github/issues/61)); moves with EI20 |
