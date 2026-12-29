# eAI — Embedded AI Layer

[![CI](https://github.com/embeddedos-org/eAI/actions/workflows/ci.yml/badge.svg)](https://github.com/embeddedos-org/eAI/actions/workflows/ci.yml)
[![CodeQL](https://github.com/embeddedos-org/eAI/actions/workflows/codeql.yml/badge.svg)](https://github.com/embeddedos-org/eAI/actions/workflows/codeql.yml)
[![Scorecard](https://github.com/embeddedos-org/eAI/actions/workflows/scorecard.yml/badge.svg)](https://github.com/embeddedos-org/eAI/actions/workflows/scorecard.yml)
[![Release](https://github.com/embeddedos-org/eAI/actions/workflows/release.yml/badge.svg)](https://github.com/embeddedos-org/eAI/actions/workflows/release.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

eAI (CMake project `EAI`, version 0.2.0) is the on-device AI layer of the
EmbeddedOS ecosystem. It is a C11 library set that defines a runtime contract for
loading and running models, two runtimes (**EAI-Min**, a lightweight agent
runtime for small devices, and **EAI-Framework**, a workflow-orchestration
platform for gateways and industrial systems), model-format parsers, a
CPU tensor backend with optional accelerator hooks, a brain-computer-interface
(BCI) pipeline, platform adapters, and an `eai` command-line tool.

## Status

eAI is **experimental**. The libraries build and the C unit tests pass on a
desktop host, but several parts are stubs or partial implementations and it is
not ready for production or safety-relevant use.

| Area | State |
|------|-------|
| Common contracts (types, config, manifest, tool registry, permissions, logging) | Implemented, unit-tested |
| EAI-Min agent loop, router, KV memory | Implemented, unit-tested |
| EAI-Min power, update and compression helpers | Implemented; no dedicated C unit tests yet |
| Model inference | Default runtime is a **development stub**: it can run small dense (fully connected) layers from a simple binary model file, otherwise it returns placeholder output. A llama.cpp backend is available with `-DEAI_LLAMA_CPP=ON` and an installed llama.cpp. ONNX and TFLite runtime selections route to the stub. |
| Model formats | GGUF parser (header, metadata, tensor info); ONNX protobuf parser. ONNX-to-compute-graph conversion is not implemented. |
| Accelerators | CPU backend implemented. Vulkan, CoreML/Metal and Qualcomm QNN backends are stubs. |
| Framework connectors | MQTT and Modbus TCP clients over host sockets. OPC UA covers only the HEL/ACK transport handshake; its Read and Write services are not implemented. CAN uses Linux SocketCAN and falls back to a loopback mode on other hosts. On targets without host sockets the MQTT, Modbus and OPC UA connectors register but report unsupported. |
| Framework secure boot | Development stub that checks boot-chain structure only; it is not a cryptographic verification of firmware images. No real implementation is included; defining `EAI_SECBOOT_REAL` only removes the build warning. |
| Built-in agent tools | `http.get` performs a real plain-HTTP request (HTTPS URLs are rejected). `mqtt.publish` only logs, and `device.read_sensor` returns simulated values. |
| BCI | Signal processing, threshold and SNN decoders, pipeline, simulator device. OpenBCI adapter behind `-DEAI_BCI_OPENBCI=ON` (serial backend not implemented on Windows). Emotiv and Muse adapters are acquisition stubs and are not selectable through the BCI API, even when built with `-DEAI_BCI_EMOTIV=ON` or `-DEAI_BCI_MUSE=ON`. |
| Platforms | See [Platform support](#platform-support). |
| Python bindings | `ctypes` wrappers (`eai` and `eai_bci`) that expect shared libraries (`libeai`, `libeai_bci_shared`). The CMake build currently produces static libraries only (`EAI_BUILD_SHARED` is declared but not wired to a target). |

## What it does

- **Runtime contract** (`common/`): a backend-neutral interface for model load,
  inference and unload, plus model manifests, YAML-style config and profile
  loading, a tool registry with permission checks, and adaptive/preference
  storage.
- **EAI-Min** (`min/`): a think-act-observe agent loop with a tool router,
  lightweight KV memory, sensor and power helpers, and an optional llama.cpp
  runtime.
- **EAI-Framework** (`framework/`): orchestrator, policy engine, guardrails,
  runtime manager, observability, update manager, federated and adaptive
  learning hooks, sensor fusion and an EKF, supply-chain (SBOM) tracking,
  network security helpers, and industrial connectors (MQTT, OPC UA, Modbus,
  CAN).
- **Model catalog** (`models/`): metadata for 12 curated quantized LLMs
  (about 360M to 8B parameters, from SmolLM 360M to Llama 3.2 8B and
  Qwen2.5 7B). This is a catalog only; no model weights
  are included in the repository.
- **Formats and tensors** (`formats/`, `accel/`): GGUF and ONNX parsers, a
  format registry, tensor operations and a CPU compute backend.
- **BCI** (`bci/`): device manager, signal processing, decoders, output sinks,
  plugin registry and an optional EIPC bridge for intents coming from
  [eNI](https://github.com/embeddedos-org/eNI).
- **CLI** (`cli/`): `eai` with `run`, `serve`, `status`, `tools`, `profile`,
  `config`, `version`, `bench`, `convert` and `help`. `serve` requires
  `-DEAI_EIPC_ENABLED=ON`; `bench`, `convert` and `profiler` require
  `-DEAI_BUILD_TOOLS=ON` together with the default `EAI_BUILD_ACCEL=ON` and
  `EAI_BUILD_FORMATS=ON`.
- **Deployment profiles**: `adaptive-edge`, `bci-assistive`,
  `industrial-gateway`, `mobile-edge`, `robot-controller`, `smart-camera`.
  The profiles are compiled into `common/src/config.c` and chosen at run time
  (`eai profile <name>`, `eai run --profile <name>`); `profiles/<name>/profile.yaml`
  holds a YAML description of each. There is no CMake option that selects a
  profile at build time.

## Where it fits in EoS

In the EmbeddedOS design, eAI is the intelligence (AI) layer. It is meant to own
model and tensor/text execution, model metadata and accelerator delegates, above
the platform layer ([EoS](https://github.com/embeddedos-org/eos),
[eBoot](https://github.com/embeddedos-org/eBoot)). Today eAI is a set of
libraries you link; the planned on-device inference service is a design sketch
in [docs/track1/runtime-api.md](docs/track1/runtime-api.md). When built with
`-DEAI_EIPC_ENABLED=ON` it can receive neural-intent messages from
[eNI](https://github.com/embeddedos-org/eNI) over
[eIPC](https://github.com/embeddedos-org/eIPC).

## Platform support

| Platform | What is built today |
|----------|---------------------|
| Linux | Linux platform adapter and POSIX HAL (thread, fs, net, timer, GPIO). Default on Linux hosts. |
| Container (Linux) | Container adapter, selected automatically when running inside a container. |
| Windows | Windows adapter and Windows HAL; selected automatically on Windows. |
| macOS | Uses the Linux/POSIX adapter as a fallback; a dedicated macOS HAL source exists but is not compiled. |
| Android | Uses the Linux/POSIX adapter as a fallback; a dedicated Android HAL source exists but is not compiled. |
| EoS | Optional adapter, `-DEAI_PLATFORM_EOS=ON`. |
| Bare-metal (Cortex-M4/M7) | Cross presets and toolchain files exist (`cmake/toolchains/` also has Cortex-M0+, Cortex-M33 and RISC-V 32 toolchain files without presets). The CLI is always off for bare-metal (`Generic`) targets; the Cortex-M presets also turn off the BCI, framework and formats modules and the POSIX HAL. The bare-metal HAL source is not compiled. CI cross-compiles the static libraries for Cortex-M4. |
| iOS, Zephyr, FreeRTOS | HAL source files exist under `platform/src/hal/` but are not yet wired into the build (planned). |

## Build

Requires CMake 3.16 or newer and a C11 compiler. No external dependencies are
needed for the default build.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/cli/eai status
```

`CMakePresets.json` defines configure presets for Linux (`linux-x64-debug`,
`linux-x64-release`, `linux-arm64-release`), Windows (`windows-x64-debug`,
`windows-x64-release`) and macOS (`macos-x64-release`, `macos-arm64-release`),
plus `cortex-m4-release`, `cortex-m7-release` and `container-x64-release`, each
writing to `build/<preset>`. Build presets exist only for `linux-x64-debug`,
`linux-x64-release`, `windows-x64-debug`, `windows-x64-release`,
`macos-arm64-release` and `cortex-m4-release`; for the others run
`cmake --build build/<preset>`:

```bash
cmake --preset linux-x64-release
cmake --build --preset linux-x64-release
```

### Selected build options

| Option | Default | Meaning |
|--------|---------|---------|
| `EAI_BUILD_MIN` | `ON` | Build the EAI-Min runtime |
| `EAI_BUILD_FRAMEWORK` | `ON` | Build EAI-Framework |
| `EAI_BUILD_BCI` | `ON` | Build the BCI module |
| `EAI_BUILD_ACCEL` | `ON` | Build the accelerator/tensor module |
| `EAI_BUILD_FORMATS` | `ON` | Build model-format parsers |
| `EAI_BUILD_CLI` | `ON` | Build the `eai` CLI (forced off for bare-metal targets) |
| `EAI_BUILD_TOOLS` | `OFF` | Add `bench`, `convert` and `profiler` to the CLI (also needs `EAI_BUILD_ACCEL` and `EAI_BUILD_FORMATS`) |
| `EAI_BUILD_TESTS` | `OFF` | Build the C unit tests |
| `EAI_LLAMA_CPP` | `OFF` | Use the llama.cpp runtime (needs llama.cpp; set `llama_DIR`) |
| `EAI_EIPC_ENABLED` | `OFF` | EIPC integration; expects the eIPC C SDK at `../eipc/sdk/c` |
| `EAI_ACCEL_VULKAN` / `EAI_ACCEL_COREML` / `EAI_ACCEL_QNN` | `OFF` | Compile the (currently stub) accelerator backends |
| `EAI_BCI_OPENBCI` | `OFF` | OpenBCI hardware adapter |
| `EAI_PLATFORM_EOS` | `OFF` | EoS platform adapter |
| `EAI_HAL_THREAD` / `EAI_HAL_FS` / `EAI_HAL_NET` | `ON` | POSIX HAL subsystems |

`CMakeLists.txt` also declares `EAI_BUILD_SHARED`, `EAI_BUILD_ADAPTIVE` and
per-platform `EAI_PLATFORM_*` options other than `EAI_PLATFORM_EOS`; these are
currently not used by any target (the platform adapter is chosen from the
host or toolchain).

## Test

```bash
cmake -B build -DEAI_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

With the default options this registers 31 CTest suites covering common,
platform/HAL, accel/tensor, formats, EAI-Min, EAI-Framework (including EKF,
sensor fusion, Modbus and MQTT), models, adaptive, BCI and the CLI `run`
options. All 31 passed on a macOS (Apple Silicon) host and on a Windows host
with MinGW-w64 GCC 16.2 and Ninja when this README was last updated. The exact
count depends on which modules are enabled and on the host. On pull requests,
CI builds and runs the suites on Ubuntu 22.04 with GCC 12
(`.github/workflows/ci.yml`).

Python suites live under `tests/unit`, `tests/functional`, `tests/performance`
and `tests/simulation` and are run with pytest (CI installs `pytest`,
`pytest-cov` and `numpy`):

```bash
python run_all_tests.py      # runs pytest on the four directories above
python -m pytest tests/ -v --tb=short --cov=. --cov-report=xml
                             # what the CI "Python Tests" job runs; writes coverage.xml
```

Most of the Python tests check Python reference code, the Python BCI pipeline
binding against a stubbed core module, or `conanfile.py`, rather than calling
the compiled C library, so the CTest suites are the main evidence for the C code.

## Repository layout

| Path | Contents |
|------|----------|
| `common/` | Shared contracts and utilities (`eai_common`) |
| `platform/` | Platform adapters and HAL (`eai_platform`) |
| `min/` | EAI-Min runtime (`eai_min`) |
| `framework/` | EAI-Framework (`eai_framework`) |
| `bci/` | BCI module (`eai_bci`) |
| `models/` | Curated model catalog (`eai_models`) |
| `accel/` | Tensor ops and accelerator backends (`eai_accel`) |
| `formats/` | GGUF/ONNX parsers (`eai_formats`) |
| `cli/` | `eai` command-line tool |
| `tools/` | `bench`, `convert` and `profile` sources |
| `bindings/` | C++ headers and Python `ctypes` bindings |
| `profiles/` | Deployment profile YAML files |
| `cmake/` | Cross-compilation toolchain files |
| `ci/` | Build and test helper scripts, Docker files |
| `tests/` | C unit tests and Python suites |
| `docs/` | Design notes, porting guide, BCI docs, wiki pages |

## Documentation

- [CODE_STRUCTURE.md](CODE_STRUCTURE.md) — module-by-module developer reference
- [docs/porting-guide.md](docs/porting-guide.md) — adding a platform adapter
- [docs/bci/getting_started.md](docs/bci/getting_started.md) and
  [docs/bci/architecture.md](docs/bci/architecture.md) — BCI module
- [docs/track1/runtime-api.md](docs/track1/runtime-api.md) and
  [docs/track1/accelerator-hal-delegate.md](docs/track1/accelerator-hal-delegate.md) — runtime and accelerator design notes
- [docs/wiki/](docs/wiki/) — wiki pages
- [CHANGELOG.md](CHANGELOG.md) — change history
- API reference can be generated with Doxygen from [`Doxyfile`](Doxyfile).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) and the
[Code of Conduct](CODE_OF_CONDUCT.md). Report security issues privately as
described in [SECURITY.md](SECURITY.md), not in public issues.

## License

Licensed under the [MIT License](LICENSE).
Copyright (c) 2024-2026 EmbeddedOS (EoS) Research Foundation.
