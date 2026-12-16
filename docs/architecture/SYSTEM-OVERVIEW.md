# eAI: system overview

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Purpose and scope

eAI is the on-device AI layer of the EmbeddedOS ecosystem ([README.md](../../README.md)). At this commit it is a C11 library set built with CMake 3.16 or newer ([CMakeLists.txt](../../CMakeLists.txt)) that provides:

- a backend-neutral runtime contract for model load, inference and unload, with optional adapter-training operations (`common/include/eai/runtime_contract.h`);
- a model manifest type and loader (`common/include/eai/manifest.h`, `common/src/manifest.c`);
- two runtimes: EAI-Min, a think-act-observe agent runtime for small devices (`min/`), and EAI-Framework, a workflow-orchestration layer for gateways with field connectors, policy, guardrails, learning hooks and sensor fusion (`framework/`);
- model-format parsers for GGUF and ONNX (`formats/`) and a tensor module with a CPU compute backend and optional accelerator backends (`accel/`);
- a brain-computer-interface (BCI) pipeline (`bci/`);
- platform adapters and a host hardware abstraction (HAL) (`platform/`);
- a catalogue of quantized LLM metadata (`models/models.c`);
- the `eai` command-line tool (`cli/src/main.c`), developer tools (`tools/`), C++ headers and Python `ctypes` bindings (`bindings/`), and six deployment profiles (`profiles/`).

The organisation design narrows the target scope to **model bundle semantics and admission, the tensor runtime and delegates, and optional model build and evaluation adapters** (`architecture.md` §2, ADR-207 decision 4). The capability register adds 30 entries that name eAI as owner or co-owner, from model registry metadata (J01) and inference scheduling (J06) to accelerator delegates (J05, L08, V1016), fusion (H07, V1012) and research lanes (J08, V1025, V1026, V1035); the [README traceability table](README.md#design-flow-traceability) lists each one with its status.

## Out of scope

Target state (v10.2.1), from `architecture.md` §2 and ADR-207:

- General toolchain graph (ebuild owns it).
- Direct actuator access, and any path from inference to a HAL or actuator that bypasses the controller (ADR-207 decision 2; flow F28).
- Field-protocol writes, agent orchestration, secure boot, firmware update, BCI and the LLM catalogue and runtime. Each has a target owner (EI20): actuator owner, eFlow, eBoot, eFirmware, eNI and eLLM. At this commit all of these still live in eAI; see [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#ei20-decomposition-map).
- Identity, policy and audit authority (eSec, Z1), host storage, events and provenance (eDB), HAL and drivers (eos, ADR-206).

Out of scope today, by the repository's own statement: production or safety-relevant use ([README.md](../../README.md), "Status").

## Context diagram

Current state at `f90c374`. Solid arrows are build or link relations that exist in this repository; dashed arrows are relations recorded only in the organisation design.

```mermaid
flowchart TB
  subgraph eAIrepo["eAI repository (L7)"]
    CLI["eai CLI (cli/)"]
    LIBS["static libraries: common, platform, min, framework, bci, accel, formats, models"]
    BIND["bindings (C++ headers, Python ctypes)"]
  end
  ENI["eNI (neural intents)"] -->|"intents over eIPC, EAI_EIPC_ENABLED=ON"| CLI
  EIPC["eIPC C SDK (../eipc/sdk/c)"] -->|"add_subdirectory"| LIBS
  LLAMA["llama.cpp (optional, EAI_LLAMA_CPP=ON)"] -->|"find_package"| LIBS
  EOS["eos (optional EoS platform adapter)"] -.->|"EAI_PLATFORM_EOS=ON"| LIBS
  CLI --> LIBS
  BIND --> LIBS
  STACK["embeddedos-stack eai-edge recipe (EC08)"] -.->|"pins eAI tag"| eAIrepo
  EBUILD["ebuild (build.yaml, layers/eai)"] -.->|"cmake backend; vendored copy"| eAIrepo
  ELLM["eLLM (EC11 adapter, planned)"] -.-> LIBS
  EFLOW["eFlow, eBoot, eFirmware, eNI, eLLM (EI20 receivers)"] -.->|"target owners of moved code"| eAIrepo
  AID["eos-aid and Z3 worker (target, not started)"] -.->|"flow F14, flow F15"| LIBS
```

## Placement in the organisation design

| Design view | Where eAI sits | Status |
| --- | --- | --- |
| Runtime layer (`architecture.md` §1.2) | L7 Intelligence | Libraries exist; "eAI admission absent" |
| Component catalog | Model management, Accelerator worker, Fusion/world model | Partial (see [traceability](README.md#design-flow-traceability)) |
| Trust zones (ADR-207, `architecture.md` §5.3) | Z3 model worker, Z2 model admission and `eos-aid` | Not implemented; eAI runs in its caller's process |
| Runtime diagram (`diagrams/06-runtime.mmd`) | Node INF "eAI or eLLM optional bounded inference Z3", typed observation to eventd | Not implemented |
| Build DAG (`diagrams/05-build-dag.mmd`) | ML "Model build, optional"; libraries under FW and OS | ML not implemented; libraries partial |
| Qualification lanes (`diagrams/08-qualification-lanes.mmd`) | G5 "real AI, AI profile only"; X research | Not implemented |
| Ownership diagram (`diagrams/02-ownership-and-dependencies.mmd`) | AI group "eAI, eLLM, eDB, eFlow, eVera" feeding ebuild | Partial (cmake backend through `build.yaml`) |
| End-to-end stages | 4, 5, 6, 7, 9, 10, 11, 12 | See [EXECUTION-FLOW.md](EXECUTION-FLOW.md#place-in-the-end-to-end-flow) |

## Deployment, build and release targets

| Target | What is built | Evidence |
| --- | --- | --- |
| Linux host (default) | All modules and the CLI; POSIX HAL | [CMakeLists.txt](../../CMakeLists.txt), `platform/CMakeLists.txt`; `ci.yml` job `test-c` |
| Windows, macOS hosts | Windows adapter and HAL; macOS uses the Linux/POSIX adapter sources | `platform/CMakeLists.txt`; presets in [CMakePresets.json](../../CMakePresets.json); `release.yml` jobs `windows-build`, `macos-build` (x86_64 on `macos-15-intel`, arm64 on `macos-14`) |
| Linux cross (release) | `x86_64-linux`, `aarch64-linux`, `arm-linux-gnueabihf`, `riscv64-linux` | `release.yml` job `linux-build` |
| Android | `arm64-v8a`, `armeabi-v7a` with NDK r26d | `release.yml` job `android-build` |
| Container (Linux) | Container adapter | `platform/src/platform_container.c`; preset `container-x64-release` |
| Bare-metal Cortex-M4 and Cortex-M7 | Static libraries; the CLI is forced off for `Generic` targets | [CMakeLists.txt](../../CMakeLists.txt); `cmake/toolchains/toolchain-arm-cortex-m4.cmake`, `toolchain-arm-cortex-m7.cmake`; `ci.yml` job `build-arm` cross-compiles Cortex-M4 |
| Other toolchains | Cortex-M0+, Cortex-M33, Cortex-A Linux, RISC-V 32, iOS | `cmake/toolchains/`; no allowlisted workflow uses them |
| EoS | Optional adapter `platform/src/platform_eos.c` with `-DEAI_PLATFORM_EOS=ON` | `platform/CMakeLists.txt`; no workflow or `ci/` script enables it |
| iOS, Zephyr, FreeRTOS, bare-metal HAL | Source files exist under `platform/src/hal/` but are not compiled | `platform/CMakeLists.txt` compiles only the Windows and Linux/POSIX HAL sources |
| ebuild | `build.yaml` declares a cmake backend and a nine-entry target matrix | [build.yaml](../../build.yaml); no evidence in this repository that ebuild builds every listed target (not verified) |

No device deployment is evidenced in this repository. The design places optional inference workers (`eos-aid`) in Z2/Z3 on the gateway profile (`architecture.md` §5.1, status "Not started").

## Current state

- Version 0.2.0 in [CMakeLists.txt](../../CMakeLists.txt); other version sources disagree (see [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md#current-state)).
- The README states the libraries build and the C unit tests pass on a desktop host, and that several parts are stubs ([README.md](../../README.md), "Status"). `ci.yml` run 49364815165 on commit `f90c374` concluded "success" (read with `gh run list`, 2026-12-15); it builds and runs the CTest suites on Ubuntu with gcc-12, builds with `EAI_EIPC_ENABLED=ON`, runs pytest and cross-compiles Cortex-M4.
- The default inference runtime is a development stub for most backend selections; the tensor runtime executes on the CPU backend only (see [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#accel-eai_accel)).
- eAI is linked into its callers as static libraries (`add_library(... STATIC ...)` in each module's `CMakeLists.txt`); there is no inference service process. The planned service is a design sketch in `docs/track1/runtime-api.md`.
- Code whose target owner is another repository (EI20) is present, and further parts have no target owner in the design (EI33 and the gaps in [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#gaps)).

## Target state (v10.2.1)

- eAI owns model admission and the tensor runtime and delegates (ADR-207 decisions 3 and 4; `architecture.md` §2, §5.4).
- Model admission: unbuilt or unsupported backends return an explicit error; model load verifies digest and signature (EC11); rights, resource budget, real reference vectors, isolated load and test, authorized activation and fallback (`architecture.md` §5.4, EI20; register V1015, J02).
- Inference runs as an optional, bounded worker in Z3 under the `eos-aid` manager (flow F14, flow F15; `architecture.md` §5.1) that can only propose; the controller decides (ADR-207 decision 2).
- EC11 is implemented by eAI and by eLLM through an adapter (EI20); EC19 media buffers feed perception (EI26).
- The AI profile reaches G5 only with real model admission, task quality, budget, interference and fallback evidence (`architecture.md` §12.1, proposed evidence lane `ci.yml:admission-negative`).
- Research adapters (EB:B17, EI13) do not block a basic qualified model (`architecture.md` §12.1).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| eAI is a set of linked static libraries; the design's isolated Z3 inference worker (`eos-aid`) does not exist | Module `CMakeLists.txt` files declare `STATIC` libraries; `docs/track1/runtime-api.md` is a design sketch; `architecture.md` §5.1 lists `eos-aid` as "Not started" | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| Code owned by other repositories in the target design still lives in eAI | [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#ei20-decomposition-map); ADR-207 decision 4 | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| The eai-edge recipe pins eAI at two different versions (v0.1.0 in the manifest, v3.0.0 as the superproject default); eAI has both tags and its own version is 0.2.0 | `git tag --list` shows `v0.1.0` and `v3.0.0`; [CMakeLists.txt](../../CMakeLists.txt) says 0.2.0; OD-2 | EI01 (after OD-2) |
| The EoS platform adapter and the RTOS HAL sources are not built by any CI job, so the L7-above-eos placement has no build evidence | `platform/CMakeLists.txt`; no file under `.github/workflows/` or `ci/` sets `EAI_PLATFORM_EOS` or a Zephyr or FreeRTOS build (checked with `rg`) | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
