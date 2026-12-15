# eAI: component design

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Component table

Each component is a CMake target or a directory at `f90c374`. "Owner" is the current maintainer set and the target owner from the organisation design. The only ownership record in the repository is the default rule `*` in [CODEOWNERS](../../CODEOWNERS); named owners and backups are open decision OD-7.

| Component | Path | Responsibility (current) | Owner: current / target |
| --- | --- | --- | --- |
| `eai_common` | `common/` | Status codes and types (`types.h`), runtime contract vtable (`runtime_contract.h`), model manifest (`manifest.h`), config and profile loading (`config.h`), logging (`log.h`), tool registry (`tool.h`), built-in agent tools (`tools_builtin.h`), permission context (`security.h`), adaptive preference store (`adaptive.h`), exported C API (`eai_api.h`); optional eIPC listener (`eipc_listener.h`, only with `EAI_EIPC_ENABLED`) | eAI / eAI for runtime contract, manifest, status and logging; tool registry and built-in tools follow the agent code to eFlow (EI20) |
| `eai_platform` | `platform/` | Platform detection and adapters (`platform.h`; `platform_linux.c`, `platform_windows.c`, `platform_container.c`, optional `platform_eos.c`) and HAL interfaces for core, memory, thread, fs, net, timer, GPIO and accelerator (`platform/include/eai/hal_*.h`) | eAI / eAI (host adapters); device HAL authority is eos |
| `eai_min` | `min/` | Default runtime and stub backend (`src/runtime.c`), optional llama.cpp runtime (`src/runtime_llama.c`), agent loop (`src/agent.c`), local-or-cloud inference router (`src/router.c`, `eai_route_target_t`), KV memory (`src/memory_lite.c`), sensor, power, compression, observability and lightweight security helpers, update helper (`src/update.c`) | eAI / runtime stays in eAI; agent to eFlow; update to eFirmware; llama.cpp runtime to eLLM (EI20); the router has no recorded target (see Gaps) |
| `eai_framework` | `framework/` | Runtime manager, orchestrator, policy engine, guardrails, observability, memory, adaptive and federated learning hooks, sensor fusion and EKF, SBOM tracking, network-security helpers, update manager, secure-boot module, and MQTT, OPC UA, Modbus and CAN connectors (`framework/src/*.c`) | eAI / connectors behind the actuator owner, orchestrator to eFlow, secure boot to eBoot, update manager to eFirmware (EI20); policy, guardrails, learning and fusion have no recorded target (see Gaps) |
| `eai_bci` | `bci/` | BCI device manager, signal processing, threshold and SNN decoders, pipeline, output sinks (log, GPIO), plugin registry, simulator, OpenBCI adapter, optional eIPC bridge (`bci/src/*.c`) | eAI / eNI, the single BCI owner (EI20) |
| `eai_models` | `models/` | Catalogue of 12 quantized LLM entries (name, family, quantization, tier, RAM and storage figures, licence, GGUF file name) in `models/models.c`; no weights | eAI / eLLM (LLM catalogue, EI20) |
| `eai_accel` | `accel/` | Tensor type and operations (`src/tensor.c`), backend registry and dispatch (`src/accel.c`), CPU compute backend (`src/backend_cpu.c`), optional Vulkan, CoreML and QNN backends (`src/backend_vulkan.c`, `src/backend_coreml.m`, `src/backend_qnn.c`; README calls them stubs) | eAI / eAI (tensor runtime and delegates) |
| `eai_formats` | `formats/` | Format detection and loading (`src/format_registry.c`), GGUF parser (`src/gguf_loader.c`), ONNX protobuf parser (`src/onnx_loader.c`) | eAI / eAI |
| `eai` CLI | `cli/src/main.c` | Commands `version`, `help`, `status`, `tools`, `profile`, `run`, `serve`, `config`, and with `EAI_BUILD_TOOLS` also `bench`, `convert`, `profiler` | eAI / eAI for model tooling; `run` and `serve` drive the agent and move with it |
| Developer tools | `tools/bench/`, `tools/convert/`, `tools/profile/` | Benchmark, model conversion and profiling sources linked into the CLI | eAI / eAI (optional model build and evaluation adapters, `architecture.md` §2) |
| Bindings | `bindings/cpp/`, `bindings/python/` | C++ wrapper headers; Python `ctypes` packages `eai` and `eai_bci` | eAI / eAI |
| Profiles | `profiles/*/profile.yaml` | Six deployment profiles; built-in copies also exist in `common/src/config.c` | eAI / profiles become composer inputs (embeddedos-stack, ADR-203) |
| Tests | `tests/` | 31 CTest registrations in `tests/CMakeLists.txt`; pytest suites in `tests/unit/`, `tests/functional/`, `tests/performance/`, `tests/simulation/` | eAI / eAI |

## Public interfaces

| Interface | Header | Notes |
| --- | --- | --- |
| Runtime contract | `common/include/eai/runtime_contract.h` | `eai_runtime_ops_t` vtable: `init`, `load_model`, `infer`, `unload_model`, `shutdown`, and nullable adaptive-training operations; wrapper functions `eai_runtime_init`, `eai_runtime_load`, `eai_runtime_infer`, `eai_runtime_unload`, `eai_runtime_shutdown` |
| Model manifest | `common/include/eai/manifest.h` | `eai_model_manifest_t`; `eai_manifest_load`, `eai_manifest_validate`, `eai_manifest_print`. Current EC11 reference |
| Status codes | `common/include/eai/types.h` | `eai_status_t` (26 values) and `eai_status_str` |
| Exported C API | `common/include/eai/eai_api.h` | `EAI_API`-decorated functions for platform detection, runtime create, load and infer, accelerator names and status strings; the Python bindings target this surface |
| EAI-Min runtime and agent | `min/include/eai_min/*.h` | `eai_min_runtime_create`, `eai_min_runtime_load`, agent and router APIs |
| EAI-Framework | `framework/include/eai_fw/*.h` | Runtime manager, connector manager (`connector.h`), orchestrator, policy and others |
| Tensor and accelerator | `accel/include/eai/accel.h` | `eai_tensor_t`, `eai_compute_graph_t`, `eai_accel_backend_ops_t`, `eai_accel_register`, `eai_accel_dispatch` |
| Formats | `formats/include/eai/gguf.h`, `formats/include/eai/onnx.h` | GGUF and ONNX parse APIs |
| BCI | `bci/include/eai_bci/*.h` | Device, decoder, output and pipeline APIs; contract text in `docs/bci/intent-decoder-contract.md` |
| HAL | `platform/include/eai/hal_*.h`, `platform/include/eai/platform.h` | `eai_platform_ops_t`, `eai_platform_hal_t` |
| Installed package | [CMakeLists.txt](../../CMakeLists.txt) `install(EXPORT eai-targets ...)` | Installs and exports `eai_common`, `eai_platform`, and when enabled `eai_accel` and `eai_formats` as `eai::` targets; `eai_min`, `eai_framework`, `eai_bci` and `eai_models` are not installed |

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

## Extension points

| Extension point | Type | Where registered |
| --- | --- | --- |
| Inference backend | `eai_runtime_ops_t` | Passed to `eai_runtime_init` (`common/src/runtime_contract.c`); selected by `eai_min_runtime_create` (`min/src/runtime.c`); EAI-Framework adds backends with `eai_fw_rtmgr_add` (`framework/src/runtime_manager.c`) |
| Accelerator backend | `eai_accel_backend_ops_t` | `eai_accel_register` (`accel/include/eai/accel.h`) |
| Field connector | `eai_connector_ops_t` (`connect`, `disconnect`, `read`, `write`, `subscribe`) | `eai_fw_conn_add` (`framework/include/eai_fw/connector.h`) |
| Agent tool | `eai_tool_t` | `eai_tool_register` (`common/include/eai/tool.h`) |
| BCI device, decoder, output | `eai_bci_device_ops_t`, `eai_bci_decoder_ops_t`, `eai_bci_output_ops_t` | `bci/include/eai_bci/device.h`, `decoder.h`, `output.h`; plugins through `eai_bci_plugin_register` (`bci/include/eai_bci/plugin.h`) |
| Platform adapter | `eai_platform_ops_t` | `platform/include/eai/platform.h`; porting steps in `docs/porting-guide.md` |
| Deployment profile | Built-in profile specification or YAML-style config file | Built-in specifications in `common/src/config.c`, selected by `eai_config_load_profile`; files such as `profiles/<name>/profile.yaml` are read by `eai_config_load_file` (`common/include/eai/config.h`; `eai run --profile` and `--config` in `cli/src/main.c`) |

## EI20 decomposition map

ADR-207 decision 4 and EI20 keep model admission and the tensor runtime in eAI and move everything else. Current location at `f90c374`:

| Responsibility | Current paths | Target owner (EI20) |
| --- | --- | --- |
| Field-protocol read and write paths | `framework/src/connector_mqtt.c`, `connector_opcua.c`, `connector_modbus.c`, `connector_can.c`; `write` operation in `framework/include/eai_fw/connector.h` | Behind the actuator owner |
| Agent loop, orchestration, built-in tools | `min/src/agent.c`, `framework/src/orchestrator.c`, `common/src/tools_builtin.c` | eFlow |
| Secure boot | `framework/src/secure_boot.c` | eBoot |
| Update | `min/src/update.c`, `framework/src/update_manager.c` | eFirmware |
| BCI | `bci/` (including the output sinks `bci/src/output_gpio.c`, `bci/src/output_log.c`) and `docs/bci/` | eNI |
| LLM catalogue and llama runtime | `models/models.c`, `min/src/runtime_llama.c` | eLLM (the EI20 record states whether the llama.cpp backend stays as a fallback) |
| Model admission and tensor runtime | `common/src/runtime_contract.c`, `common/src/manifest.c`, `accel/`, `formats/` | Stays in eAI |

## Current state

- All eight libraries are `STATIC` (`common/CMakeLists.txt`, `platform/CMakeLists.txt`, `min/CMakeLists.txt`, `framework/CMakeLists.txt`, `bci/CMakeLists.txt`, `models/CMakeLists.txt`, `accel/CMakeLists.txt`, `formats/CMakeLists.txt`).
- The option `EAI_BUILD_SHARED` is declared in [CMakeLists.txt](../../CMakeLists.txt) but no target reads it; the README says so ("Python bindings" row), and `bindings/python/pyproject.toml` passes `-DEAI_BUILD_SHARED=ON`.
- The CPU backend implements a subset of tensor operations; open issue [eAI#146](https://github.com/embeddedos-org/eAI/issues/146) tracks missing kernels.
- Most recent change at this commit adds BCI contract documentation (`docs/bci/intent-decoder-contract.md`, commit `f90c374`).

## Target state (v10.2.1)

- eAI holds the model admission component and the tensor runtime and delegates; every other responsibility in the decomposition map has moved to its owner (EI20, ADR-207).
- An accelerator delegate calls an approved OS driver and never maps arbitrary registers; embedded weights are authenticated, versioned data, not privileged code (`architecture.md` §5.4).
- EC11 is implemented by eAI and, through an adapter, by eLLM (EI20).
- ebuild's overlapping `model` and `quantize` commands are reassigned to eAI (`architecture.md` §2, EI21).
- Research adapters for silicon and model compilation (EB:B17) and the accelerator research interface (EI13) are optional and never mandatory.

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| Responsibilities owned elsewhere in the target design still live in eAI | Decomposition map above | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| BCI work continues in eAI while the design names eNI as the single BCI owner | Commit `f90c374` adds `docs/bci/intent-decoder-contract.md`; `architecture.md` §2 eNI row | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| The design is silent on the target owner of the EAI-Min local-or-cloud inference router and of the EAI-Framework policy engine, guardrails, adaptive and federated learning hooks, sensor fusion and EKF, SBOM tracking and network-security helpers; ADR-207 gives request policy to eFlow and eSec | `min/src/router.c`, `framework/src/policy.c`, `guardrails.c`, `adaptive.c`, `federated.c`, `sensor_fusion.c`, `ekf.c`, `supply_chain.c`, `network_security.c`; `common/src/adaptive.c`; EI20 acceptance criteria name none of them | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
| No model admission component exists as a separate part | Component table; `architecture.md` §1.2 L7 row ("eAI admission absent") | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| Accelerator backends are host-side libraries; no delegate goes through an approved eos driver | `accel/src/backend_*.c`; `docs/track1/accelerator-hal-delegate.md` is a design note | EI13 ([epu#3](https://github.com/embeddedos-org/epu/issues/3)) |
| ebuild `model` and `quantize` commands overlap eAI `tools/convert` | `architecture.md` §2 ebuild row; `tools/convert/eai_convert.c` | EI21 |
| Python bindings expect shared libraries that the CMake build does not produce | `EAI_BUILD_SHARED` unused in [CMakeLists.txt](../../CMakeLists.txt); `bindings/python/eai/core.py`; README "Python bindings" row | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
