# eAI: architecture document set

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This directory holds the architecture of eAI in the eight-file layout of the organisation [architecture template](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/architecture-template.md). The [adoption map](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/adoption-map.md) assigns eAI the **full set**. The adoption map names no section of `architecture.md` as a seed for eAI, so every file is written from the repository's own code at commit `f90c374`, and the target state is taken from the organisation ownership table (`architecture.md` §2), the runtime layers (§1.2), the minimal deployment table (§5.1), the zone table (§5.3), the model, context, media and agent lifecycle (§5.4), the [component catalog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/component-catalog.md), the [capability register](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/capability-register.md), the [flow matrix](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/flow-matrix.csv), the ecosystem diagrams, ADR-205, ADR-206, ADR-207, ADR-208, the contract index and the backlog.

In one sentence: eAI is a C11 CMake project (`EAI`, version 0.2.0 in [CMakeLists.txt](../../CMakeLists.txt)) of about 22 000 lines of C sources and headers in eight static libraries (common contracts, platform adapters and HAL, the EAI-Min and EAI-Framework runtimes, a BCI module, a model catalogue, a tensor and accelerator module and model-format parsers) plus an `eai` command-line tool ([README.md](../../README.md), "What it does"; line count from `wc -l` over the `.c`, `.h` and `.m` files in `common/`, `min/`, `framework/`, `accel/`, `formats/`, `models/`, `cli/`, `tools/`, `platform/`, `bci/` and `bindings/`).

## Role in the ecosystem

| Item | Value | Source |
| --- | --- | --- |
| Adoption-map role | Tensor and model admission (L7) | adoption map, eAI row |
| Runtime layer | L7 Intelligence: "eAI tensor and model admission, eLLM text generation, delegates, local inference, perception" | `architecture.md` §1.2 |
| Product family | EoS Intelligence (task inference, model lifecycle, governed context, agents), with eLLM, eDB, eFlow, eVera and eNI | `architecture.md` §1.1 |
| Authoritative responsibility (target) | Model bundle semantics and admission, tensor runtime and delegates, optional model build and evaluation adapters | `architecture.md` §2 |
| Explicitly not owned (target) | General toolchain graph, direct actuator access | `architecture.md` §2 |
| Catalog clusters | Model management (with eFirmware), Accelerator worker, Fusion/world model (with eos control); family J AI (with eFlow, eDB) | component catalog |
| Register entries owned | 30 entries name eAI as owner or co-owner (see [traceability](#design-flow-traceability)) | `baseline/capability-register.json` |
| Trust zone of the optional inference workers (`eos-aid`) | Z2/Z3 (not started) | `architecture.md` §5.1, §5.3, ADR-207 |
| End-to-end stages that name eAI | 4 Native build, 6 Composition (eai-edge), 9 Deploy, 10 Operate, 12 Feedback and change | [end-to-end flow](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/end-to-end-flow.md) |
| Gates | G3 and G5 (EI09, EI20); G5 intelligence applies to the AI profile only; G9 (EI26); X1 and X2 (EB:B17); X1 to X4 (EI13); G0 (EI16, EI28, EI33, EI35); G4 (EI27) | backlog, `architecture.md` §12.1 |
| EnviroSense increment | ES06 gateway and optional smart monitor, AI profile only (EI20) | `end-to-end-flow.md`, EnviroSense walk-through |

## Audited maturity

**Experimental** (Phase 1 audit, 2026-12-15, as printed in the adoption map). The repository README also labels eAI "experimental" and states that several parts are stubs or partial implementations ([README.md](../../README.md), "Status"). This set makes no claim beyond that level.

## Document index

| File | Content |
| --- | --- |
| [SYSTEM-OVERVIEW.md](SYSTEM-OVERVIEW.md) | Purpose, scope, context diagram, build and release targets, placement in the design, current and target state |
| [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md) | One subsection per subsystem (path, responsibility, interface, structure, dependencies, tests), extension points, EI20 decomposition map |
| [DATA-FLOW.md](DATA-FLOW.md) | Data objects and formats, flow-matrix rows eAI takes part in, persistence formats, EC11, EC10 and EC19 mapping, evidence records |
| [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md) | Toolchain, action and image pins with locations, optional dependencies, organisation repositories consumed and consuming, licence notes |
| [EXECUTION-FLOW.md](EXECUTION-FLOW.md) | CLI entry points, runtime, agent, BCI and accelerator sequences, every workflow and job, place in diagrams 05, 07 and 08 and the stages |
| [ERROR-HANDLING.md](ERROR-HANDLING.md) | `eai_status_t` codes and per-module states, timeouts and retries, pass, fail and not-run rules (ADR-208), logging |
| [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md) | Assets, zones and flow rows, forbidden flows F28 to F34 as required controls, identities and signing, controls present and required |

```mermaid
flowchart LR
  R["README (this file)"] --> SO["SYSTEM-OVERVIEW"]
  R --> CD["COMPONENT-DESIGN"]
  R --> DF["DATA-FLOW"]
  R --> DG["DEPENDENCY-GRAPH"]
  R --> EF["EXECUTION-FLOW"]
  R --> EH["ERROR-HANDLING"]
  R --> SA["SECURITY-ARCHITECTURE"]
  R --> TR["Design-flow traceability (this file)"]
  SO --> CD
  CD --> DF
  CD --> EF
  EF --> EH
  DF --> SA
  TR --> DF
  TR --> SA
```

### Subsystem coverage

Subsystems listed from `git ls-files` at `f90c374`. "Before" is the first pass of this set (template-conformant, no per-subsystem subsection); "now" is this revision.

| Subsystem | Path | Where described | Status |
| --- | --- | --- | --- |
| eai_common | `common/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#common-eai_common), [DATA-FLOW](DATA-FLOW.md), [ERROR-HANDLING](ERROR-HANDLING.md) | Before: table row. Now: subsection with ten parts and diagram |
| eai_platform | `platform/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#platform-eai_platform), [SYSTEM-OVERVIEW](SYSTEM-OVERVIEW.md#deployment-build-and-release-targets) | Before: table row. Now: subsection with diagram; design placement gap recorded |
| eai_min | `min/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#min-eai_min), [EXECUTION-FLOW](EXECUTION-FLOW.md#main-sequences) | Before: table row. Now: subsection with eleven parts and diagram |
| eai_framework | `framework/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#framework-eai_framework) | Before: table row. Now: subsection with fourteen parts and diagram |
| eai_bci | `bci/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#bci-eai_bci), [DATA-FLOW](DATA-FLOW.md#flow-diagram) | Before: table row. Now: subsection with diagram |
| eai_models | `models/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#models-eai_models) | Before: table row. Now: subsection |
| eai_accel | `accel/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#accel-eai_accel), [EXECUTION-FLOW](EXECUTION-FLOW.md#main-sequences) | Before: table row. Now: subsection with dispatch diagram |
| eai_formats | `formats/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#formats-eai_formats) | Before: table row. Now: subsection |
| eai CLI | `cli/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#cli-the-eai-command), [EXECUTION-FLOW](EXECUTION-FLOW.md#entry-points) | Before: table row. Now: subsection |
| Developer tools | `tools/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#tools-developer-tools) | Before: table row. Now: subsection |
| Bindings | `bindings/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#bindings-c-and-python) | Before: table row. Now: subsection |
| Profiles | `profiles/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#profiles-deployment-profiles), [DATA-FLOW](DATA-FLOW.md#data-objects-and-formats) | Before: table row. Now: subsection |
| Tests | `tests/`, `run_all_tests.py` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#tests-test-suites), [ERROR-HANDLING](ERROR-HANDLING.md#pass-fail-and-not-run) | Before: table row. Now: subsection and per-subsystem test lists |
| CMake toolchains and presets | `cmake/`, `CMakePresets.json` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#cmake-toolchains-and-presets), [DEPENDENCY-GRAPH](DEPENDENCY-GRAPH.md) | Before: mentioned. Now: subsection |
| CI scripts and images | `ci/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#ci-scripts-and-images) | Before: mentioned. Now: subsection |
| Workflows | `.github/workflows/` | [EXECUTION-FLOW](EXECUTION-FLOW.md#build-test-and-release-flow) | Before: table. Now: every workflow with its jobs |
| Build and packaging manifests | root files | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#build-and-packaging-manifests), [DEPENDENCY-GRAPH](DEPENDENCY-GRAPH.md) | Before: mentioned. Now: subsection |
| Track 1 design notes | `docs/track1/` | [In-repository design documents](#in-repository-design-documents) | Before: mentioned. Now: reconciled; conflicts recorded |
| BCI documents | `docs/bci/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#docsbci-bci-documents), [reconciliation](#in-repository-design-documents) | Before: mentioned. Now: reconciled |
| Publication material | `docs/book/`, `docs/wiki/`, `docs/site/`, `docs/videos/`, `docs/screenshots/`, `docs/porting-guide.md` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#publication-material) | Before: not described. Now: subsection |
| Compliance and quality documents | `docs/compliance/`, `docs/qms/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#compliance-and-quality-documents), [SECURITY-ARCHITECTURE](SECURITY-ARCHITECTURE.md#gaps) | Before: gap row. Now: subsection and reconciliation |
| Promo generator | `promo/` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#promo-promotional-video) | Before: not described. Now: subsection |
| Agent scaffolding and developer reference | `.ai/`, root process files, `CODE_STRUCTURE.md`, `llms*.txt` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#agent-scaffolding-and-developer-reference) | Before: not described. Now: subsection |
| Governance and licence files | root policy files, `.reuse/`, `docs/manifest.json` | [COMPONENT-DESIGN](COMPONENT-DESIGN.md#governance-and-licence-files), [DEPENDENCY-GRAPH](DEPENDENCY-GRAPH.md#licence-notes) | Before: partly. Now: subsection |

24 subsystems; 14 had some description in the first pass (a component-table row or the workflow table); all 24 have a subsection now. No vendored third-party source is in the tree (see [DEPENDENCY-GRAPH](DEPENDENCY-GRAPH.md#licence-notes)).

## Design-flow traceability

One row per design element that places a responsibility on eAI, or that eAI code touches. Status: implemented, partial, not implemented, not applicable. "flow Fnn" is a [flow-matrix](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/flow-matrix.csv) row; bare IDs such as J01 or V1015 are capability-register entries. Register IDs were taken from the register JSON (every entry whose owner names eAI), not from a keyword search.

| Kind | Design element | eAI role | Status | Evidence or reason |
| --- | --- | --- | --- | --- |
| Catalog | Model management (eAI/eFirmware): signed compatible model to admitted candidate | Owner with eFirmware | Partial | Manifest, loader and runtime contract exist (`common/src/manifest.c`, `common/src/runtime_contract.c`); peak load, rights, vector and task tests and explicit error are not implemented; unbuilt backends use the stub (`min/src/runtime.c`) |
| Catalog | Accelerator worker (eAI delegates): tensor and admitted resource to typed observation | Owner | Partial | Tensor runtime and CPU backend (`accel/src/accel.c`, `accel/src/backend_cpu.c`); no worker sandbox, no OS-driver delegate, no typed observation |
| Catalog | Fusion/world model (eos control/eAI): calibrated observations to estimate or proposal | Co-owner | Partial | `framework/src/sensor_fusion.c`, `framework/src/ekf.c`; no clock or frame alignment, no world model |
| Catalog | Agent/MCP (eVera/eFlow) | Not an owner; agent code present | Not applicable | Agent loop `min/src/agent.c` and orchestrator `framework/src/orchestrator.c` move to eFlow (EI20) |
| Catalog | Media/graphics/audio (eos media) | EC19 consumer ("eAI perception") | Not implemented | No media-buffer type under `common/`, `accel/` or `min/` |
| Catalog | Context fabric (eDB/eSec/eFlow; eAI named in §5.4) | Contributor | Not implemented | `framework/src/memory.c` is a namespaced key-value store, not a permission-filtered view |
| Catalog | Build/SDK/CI ("bindings") | Producer of bindings | Partial | `bindings/cpp/`, `bindings/python/`; the shared libraries the Python bindings load are not built |
| Catalog | Family footer "J AI -> eAI/eFlow/eDB"; "H industrial -> selected domain adapters" | J owner; connectors present | Partial | J entries below; field connectors (`framework/src/connector_*.c`) belong to family H domain adapters behind the actuator owner (EI20) |
| Register | G11 Background scheduler (eAI resource admission) | Co-owner | Not implemented | No admission component; `min/src/power.c` (`eai_min_power_should_infer`) gates on power state only |
| Register | S2-17 eScheduler (eAI resource admission) | Co-owner | Not implemented | As G11 |
| Register | H07 Sensor fusion (eAI/domain adapter) | Co-owner | Partial | `framework/src/sensor_fusion.c` (stale timeout per group, source states), tests `tests/test_sensor_fusion.c`, `tests/test_ekf.c`; frame alignment and calibration absent |
| Register | V1012 Time-aligned sensor fusion | Co-owner | Partial | Staleness only; no clock, frame or unit alignment or estimator/planner split |
| Register | V1013 World-model and predictive-state semantics | Co-owner with eDB | Not implemented | No world-model code |
| Register | I12 Model distribution | Owner (registry metadata) | Not implemented | Models are loaded from a file path (`eai_min_runtime_load`); no digest-resolved distribution |
| Register | J01 Model registry | Owner (metadata) | Not implemented | `eai_model_manifest_t` has name, version and hash only; `models/models.c` is an LLM catalogue moving to eLLM |
| Register | J02 Model deployment | Owner (admission) | Not implemented | No stage, test or activate path; `EAI_UPDATE_MODEL` in `min/include/eai_min/update.h` moves to eFirmware |
| Register | J03 Model conversion | Owner (engineering tools) with ebuild | Not implemented | `tools/convert/eai_convert.c` parses and prints only |
| Register | J04 Model optimization | Owner with vendor tools | Not implemented | `min/src/compression.c` estimates; no measured before-and-after |
| Register | J05 AI accelerator manager | Owner (delegate) | Partial | Registry and CPU backend; optional backends return `EAI_ERR_NOT_IMPLEMENTED`, which matches "no mock success"; no backend qualified |
| Register | J06 Inference scheduler | Owner (runtime) | Not implemented | `framework/src/runtime_manager.c` selects by name; no job bounds, cancellation or interference measurement |
| Register | J07 Feature store (eAI preprocessing) | Co-owner | Not implemented | No preprocessing definition or lineage; `bci/src/signal.c` is BCI-only |
| Register | J08 Federated learning manager (eAI research lane) | Owner | Partial | `framework/src/federated.c`; `docs/track1/federated-learning-edge.md` (external result); no isolated research lane or evaluation |
| Register | J09 AI observability (eAI metrics) | Owner | Partial | `framework/src/observability.c`, `min/src/observability_lite.c`; model version and task metrics not recorded |
| Register | J10 Agent runtime (eFlow task runtime; eAI/eVera) | Co-owner | Partial (moving) | `min/src/agent.c`; no versioned agent registry; target eFlow (EI20) |
| Register | J12 AI security (eAI + eSec + release engineering) | Co-owner | Partial | Manifest validation `common/src/manifest.c`, permission context `common/src/security.c`, guardrails `framework/src/guardrails.c`; untrusted, oversized or incompatible model rejection at load is the EI20 target |
| Register | L08 Accelerator runtime (OS drivers + eAI delegate) | Co-owner | Not implemented | No OS-driver path; host libraries only (`accel/src/backend_*.c`) |
| Register | AO01 Agent registry and package lifecycle (eFlow/eAI) | Co-owner | Not implemented | No agent registry; agent code moves to eFlow (EI20) |
| Register | AO04 Inherited task budgets (eFlow/eAI) | Co-owner | Partial | `max_iterations` (`min/include/eai_min/agent.h`); no time, tool or cost budgets |
| Register | V1014 Tensor vs conversational interface (eAI/eLLM) | Co-owner | Partial | Tensor API (`accel/include/eai/accel.h`, caller-owned views via `eai_tensor_create_view`) is separate from text inference (`eai_inference_input_t`); no eLLM side |
| Register | V1015 Model bundle resource admission and real execution | Owner | Not implemented | Stub backend returns `EAI_OK` with placeholder text (`min/src/runtime.c`) |
| Register | V1016 Accelerator delegate capability ABI | Owner | Partial | `eai_accel_backend_ops_t` with `can_handle` and `get_info`; unsupported graphs return `EAI_ERR_UNSUPPORTED` (`accel/src/backend_cpu.c`); no versioned ABI, queues, firmware or reset fields |
| Register | V1017 Heterogeneous contention and timing | Co-owner | Not implemented | No contention tests |
| Register | V1018 Cloud model provider routing and refusal/fallback (eAI/eFlow) | Co-owner | Partial | `min/src/router.c` (local, cloud, auto; timeout field); budget, privacy and approved-fallback acceptance not evidenced |
| Register | V1020 Model and weight update continuity (eAI/eFirmware) | Co-owner | Not implemented | Update helpers `min/src/update.c`, `framework/src/update_manager.c` move to eFirmware; no coherent runtime, preprocess, policy and weights trial |
| Register | V1025 Multi-accelerator/server research | Owner (research) | Not implemented | Research, never mandatory (EI13) |
| Register | V1026 EPU hypothesis and measured comparison | Co-owner with epu | Not implemented | EI13 |
| Register | V1035 Heterogeneous research capability taxonomy | Co-owner | Partial | Backend types in `accel/include/eai/accel.h` and `platform/include/eai/hal_accel.h`; `docs/track1/silicon-roster.md`; no differentiated adapters |
| Register | V1038 Token reduction and network comparison | Co-owner | Not implemented | No matched-workload measurement |
| Register (related) | CP04 Unified error codes | Implementation owner for its codes | Partial | `eai_status_t` separates `EAI_ERR_UNSUPPORTED` and `EAI_ERR_NOT_IMPLEMENTED` from `EAI_OK` (`common/include/eai/types.h`); not namespaced (EC17) |
| Register (related) | CP06 Resource accounting (refs J06) | Implementation owner for inference | Not implemented | Profiles declare `max_inference_ms` and `max_memory_mb` only (`profiles/*/profile.yaml`) |
| Flow | flow F04 Z0 capture to Z3 inference worker | Consumer | Not implemented | No granted-handle input; callers pass buffers in `eai_inference_input_t` |
| Flow | flow F12 Z2 state/context to Z3 agent | Consumer (agent code, moving) | Not implemented | No bounded authorized view; agent memory is local (`min/src/memory_lite.c`) |
| Flow | flow F13 Z3 agent/MCP to Z2 workflowd (proposal) | Producer (agent code, moving) | Not implemented | No typed proposal path exists; the agent code moves to eFlow (EI20) |
| Flow | flow F14 Z2 aid manager to Z3 model worker | Owner of `eos-aid` (`architecture.md` §5.1) | Not implemented | No worker process; libraries are linked into callers |
| Flow | flow F15 Z3 model worker to Z2 aid/eventd (typed observation) | Producer | Not implemented | Output is `eai_inference_output_t` text, confidence and latency; no model version, quality or status record |
| Flow | flow F16 Z3 media worker to Z2 aid/eventd | Consumer (perception) | Not implemented | No EC19 type |
| Flow | flow F17 authorized producer to Z1 auditd | Producer (admission decisions) | Not implemented | Only an in-memory audit ring (`min/src/security_lite.c`) |
| Flow | flow F24 Z5 CI to independent signer | Producer of candidates | Partial | `release.yml` builds, checksums, SBOMs and signs in one workflow; no independent signer (EI27, OD-11) |
| Flow | flow F25 signer to Z6 artifact service | Producer | Partial | GitHub releases (`ci.yml` job `release`, `release.yml` job `release`); recent `release.yml` runs failed |
| Flow | flow F28 to flow F34 (forbidden) | Must deny | Not implemented | Required controls in [SECURITY-ARCHITECTURE](SECURITY-ARCHITECTURE.md#forbidden-flows-eai-must-deny); no Z3 worker exists to carry them |
| Diagram | `diagrams/00-end-to-end-flow.mmd` nodes S4, S5, S6, S7, S10, S12 | Component | Partial | See stage rows |
| Diagram | `diagrams/01-ecosystem.mmd` node SW "Build: native SDKs, eos, firmware, AI, RTL" | AI build | Partial | `build.yaml` cmake backend; `ci.yml` builds |
| Diagram | `diagrams/02-ownership-and-dependencies.mmd` node AI "eAI, eLLM, eDB, eFlow, eVera" | Member | Partial | Builds through ebuild via `build.yaml`; ebuild also vendors `layers/eai` (`architecture.md` §2) |
| Diagram | `diagrams/04-hardware-authorization.mmd` | None | Not applicable | eAI produces no hardware design |
| Diagram | `diagrams/05-build-dag.mmd` node ML "Model build, optional"; library in FW and OS nodes | ML owner; library component | Not implemented (ML); partial (library) | No model build adapter; library builds in `ci.yml` and `release.yml` ([EXECUTION-FLOW](EXECUTION-FLOW.md#place-in-the-build-dag-update-loop-and-qualification-lanes)) |
| Diagram | `diagrams/06-runtime.mmd` node INF "eAI or eLLM optional bounded inference Z3" | Owner | Not implemented | No worker, no typed observation edge to EVT |
| Diagram | `diagrams/07-update-feedback.mmd` nodes TEST, STAGE, COMP, TRIAL | Component | Partial (TEST); not implemented (model update) | `ci.yml`; V1020 |
| Diagram | `diagrams/08-qualification-lanes.mmd` nodes G5, X, E0 | G5 owner; X contributor; G0 claims | Not implemented (G5, X); partial (E0) | No `admission-negative` job; EI13, EB:B17; EI16 |
| Diagram | `diagrams/09-storage-and-silicon.mmd` | Indirect (accelerators behind BSP drivers) | Not applicable | eAI owns no storage or silicon node |
| Diagram | `baseline/diagrams/01-system.mmd` node I "Optional bounded inference Z3" | Owner | Not implemented | As diagram 06 |
| Diagram | `baseline/diagrams/02-hardware.mmd` node NPU "NPU GPU DSP" | Delegate target | Not implemented | L08 |
| Diagram | `baseline/diagrams/04-daemon-readiness.mmd` node I "Optional eos-aid and worker" | Owner | Not implemented | `architecture.md` §5.1 "Not started" |
| Diagram | `baseline/diagrams/06-control-authority.mmd` | None | Not applicable | Controller states; eAI has no control authority |
| Diagram | `baseline/diagrams/07-engineering.mmd` node X "Parallel EPU hypothesis" | Research contributor | Not implemented | V1026, EI13 |
| Diagram | `baseline/diagrams/08-gates.mmd` node G5 "AI G5 if required" | Owner | Not implemented | EI20 |
| Stage | 4 Native build | Component; optional model bundles | Partial | Library builds; no model bundle build; stub success (EI20) |
| Stage | 5 Verification | Component | Partial | Host CTest and pytest in `ci.yml`; simulation and hardware dimensions not run |
| Stage | 6 Composition | Pinned component of eai-edge | Partial | embeddedos-stack `manifests/eai-edge.yml`; pin authority OD-2 |
| Stage | 7 Release | Producer | Partial | `release.yml` recent runs failed; `ci.yml` source tarball (EI27) |
| Stage | 9 Deploy | `eos-aid` owner | Not implemented | `architecture.md` §5.1 |
| Stage | 10 Operate | Optional bounded inference | Not implemented | No worker; G5 lane absent |
| Stage | 11 Update and recovery | Model and weight update continuity (V1020) | Not implemented | Helpers move to eFirmware |
| Stage | 12 Feedback and change | Claims cleanup (EAI-01) | Partial | Issues [eAI#199](https://github.com/embeddedos-org/eAI/issues/199) to [eAI#205](https://github.com/embeddedos-org/eAI/issues/205); EI16 |
| Contract | EC11 Model bundle and task | Producer and consumer | Partial | `common/include/eai/manifest.h`; draft fields missing ([DATA-FLOW](DATA-FLOW.md#gaps)) |
| Contract | EC19 Media buffer | Consumer | Not implemented | No media-buffer type (EI26) |
| Contract | EC08 Stack lock | Pinned component | Partial | OD-2 |
| Contract | EC17 Status/error | Producer | Partial | `eai_status_t`, not namespaced |
| Contract | EC10 Observation/request/result | Not listed; eAI consumes eIPC intent and chat messages and would produce flow F15 observations | Not implemented (unlisted) | `common/src/eipc_listener.c`; contract index row EC10 names neither role |
| Contract | EC14 Agent and context | Not listed; agent code present | Not applicable | Moves to eFlow (EI20) |
| Contract | EC06 Test receipt | Producer of test evidence | Not implemented | EI28 ([eAI#204](https://github.com/embeddedos-org/eAI/issues/204)) |
| Contract | EC07 Component release | Producer | Not implemented | No EC07 manifest attached (EI27) |
| Contract | Accelerator delegate interface (V1016, L08) | Owner with eos drivers | Not implemented (no contract row) | `accel/include/eai/accel.h` and `platform/include/eai/hal_accel.h`; eos defines `eos_accel_backend_t` only in a design note |

## In-repository design documents

No repository-local ADR exists (no `decisions/`, `docs/adr/` or `adr/` directory at `f90c374`, checked with `ls`). Design-like documents and their relation to this set:

| Document | Relation | Note |
| --- | --- | --- |
| `docs/track1/runtime-api.md` (design sketch, 2026-10-05) | Conflict | Places inference as an eos service (`eos/services/ai/`) running in the TrustZone secure partition; ADR-207 places inference in Z3 with proposal-only authority and `architecture.md` §5.1 puts `eos-aid` in Z2/Z3. Its arena, signed-load and capability ideas agree with EC11 and V1015. Names `eosllm` (now eLLM) as first implementation |
| `docs/track1/accelerator-hal-delegate.md` (design, 2026-10-13) | Conflict | Fail-closed delegate, caller-owned arenas and OS-driver wrapping agree with V1016 and `architecture.md` §5.4; but it places the model registry and `model verify` in ebuild and the capability-manifest format in eosllm, while J01 gives model registry metadata to eAI, EI21 moves ebuild `model`/`quantize` to eAI, and the eLLM row excludes "general model registry authority" |
| `docs/track1/accelerator-hal-ternary-tier.md` (design, 2026-10-08) | Conflict (partial) | Ternary tier agrees with V1035 as research; it routes quantization through `ebuild quantize` (EI21 reassigns it) and promotes MCU-class LLMs, while §5.4 says a constrained MCU uses small task-specific inference, not a 0.5 to 3B LLM by default |
| `docs/track1/federated-learning-edge.md` | Agrees | A research record (J08 research lane); cites an external result, not eAI evidence |
| `docs/track1/silicon-roster.md` | Agrees | Third-party reference parts for V1035; "Shipped" refers to vendor products, not eAI support |
| `docs/bci/architecture.md` | Superseded | BCI moves to eNI (EI20); lists outputs and decoders that are not implemented |
| `docs/bci/getting_started.md` | Superseded | Moves with BCI (EI20) |
| `docs/bci/intent-decoder-contract.md` | Conflict | New BCI contract work in eAI against ADR-207 decision 4; tracked by EI20; its intent events are an EI29 interface |
| `docs/porting-guide.md` | Agrees | Matches `platform/` |
| [CODE_STRUCTURE.md](../../CODE_STRUCTURE.md) | Agrees (partial) | Covers `common/`, `min/`, `framework/`, platform, CLI and profiles; has no sections for `accel/`, `formats/`, `bci/` or `models/` |
| `docs/compliance/*`, `docs/qms/quality_management_system.md` | Conflict | Standards wording without evidence, against ADR-208 decision 6 (EAI-01, EI16) |
| `docs/manifest.json` | Conflict | Licence "Apache-2.0" against MIT [LICENSE](../../LICENSE) (EI35) |
| `.ai/architect.md`, [AGENTS.md](../../AGENTS.md), [ORCHESTRATION.md](../../ORCHESTRATION.md), [MODES.md](../../MODES.md) | Agrees | AI coding governance; not runtime design |
| `docs/book/book.md`, `docs/wiki/*.md` | Not a design document | Descriptive; claims in them are not reviewed in this pass (EI16 covers claims) |

## Organisation ADRs

The adoption map lists eAI as a reference (ref) repository for ADR-207 and ADR-208. Both ADRs are Proposed in the organisation register.

| ADR | Relation | Consequence for eAI | Status in this repository |
| --- | --- | --- | --- |
| [ADR-207](https://github.com/embeddedos-org/.github/blob/master/decisions/ADR-207-runtime-domains-trust-zones-and-local-control-authority.md) runtime domains, trust zones and local control authority | ref | eAI keeps model admission and the tensor runtime; field writes, agent, secure-boot, update, BCI and LLM-catalogue code move to their owners (decision 4); no direct path from inference to a HAL or actuator (decision 2); verification row "eAI returns an error for every unbuilt backend; a model with a wrong digest or signature fails to load" in eAI `ci.yml` | Not recorded. `decisions/RATIFY-ADR-207.md` does not exist at this commit |
| [ADR-208](https://github.com/embeddedos-org/.github/blob/master/decisions/ADR-208-typed-evidence-per-target-operation-and-artifact.md) typed evidence per target, operation and artifact | ref | A stub or a timeout is never a pass; claims follow evidence; required jobs are real | Not recorded. `decisions/RATIFY-ADR-208.md` does not exist at this commit |
| [ADR-205](https://github.com/embeddedos-org/.github/blob/master/decisions/ADR-205-separate-draft-evidence-generation-signing-and-field-authority.md) separate drafting, evidence, generation, signing and field authority | Cited | Signing and evidence lanes run only in allowlisted workflow files; independent signer (flow F24, flow F25) | No record required by the adoption map |
| [ADR-206](https://github.com/embeddedos-org/.github/blob/master/decisions/ADR-206-hardware-silicon-and-low-level-homes.md) hardware, silicon and low-level homes | Cited | HAL and drivers stay in eos; accelerator RTL in epu; eAI delegates call eos drivers | No record required; eAI's own HAL is a placement gap |

Adding both reference records is a step of the [adoption issue](https://github.com/embeddedos-org/eAI/issues/200).

## Contracts produced and consumed

From the [contract index](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/contracts/contract-index.csv).

| Contract | eAI role | Current schema reference | Current state in this repository |
| --- | --- | --- | --- |
| EC11 Model bundle and task | Producer (with eLLM) and consumer ("eAI runtime"); authority eAI/eLLM plus eSec | eAI `manifest.h`; baseline `model-bundle-draft.json` | `eai_model_manifest_t` in `common/include/eai/manifest.h`, loaded and validated by `common/src/manifest.c`. Most draft fields are absent; see [DATA-FLOW.md](DATA-FLOW.md#gaps) |
| EC19 Media buffer | Consumer ("eAI perception") | baseline `media-buffer-draft.json` (draft) | No media-buffer interface |
| EC08 Stack lock and coherent release | Pinned component of the eai-edge recipe (eNI, eIPC, eAI) | embeddedos-stack `manifests/eai-edge.yml` | Pin authority v0.1.0 versus v3.0.0 is open decision OD-2; both tags exist in this repository |
| EC17 Status/error | Producer (every runtime component) | none | `eai_status_t` in `common/include/eai/types.h`; not namespaced |
| EC10 Observation/request/result | Not listed | eIPC `protocol/*.go`; baseline observation draft | eAI consumes eIPC intent and chat messages (`common/src/eipc_listener.c`) and the design's flow F15 makes it an observation producer; the index lists neither (gap) |
| EC14 Agent and context | Not listed; EI20 moves eAI agent code to eFlow | none | Agent loop in `min/src/agent.c` |
| EC06 Test receipt, EC07 Component release | Producer of evidence and releases | none; embeddedos-stack `schemas/component-v1.md` | Neither produced (EI28, EI27) |

## Backlog items owned

| Item | Title | eAI role | GitHub issue |
| --- | --- | --- | --- |
| EI20 | eAI model admission and decomposition | Primary owner | [embeddedos-org/eAI#199](https://github.com/embeddedos-org/eAI/issues/199) |
| EI09 | Authenticated runtime events, model admission, context | Co-owner | [embeddedos-org/eSec#21](https://github.com/embeddedos-org/eSec/issues/21) |
| EI16 | Claims and evidence cleanup | Co-owner | [embeddedos-org/.github#57](https://github.com/embeddedos-org/.github/issues/57) |
| EB:B17 | Silicon and model compilation adapters | Co-owner | [embeddedos-org/ebuild#567](https://github.com/embeddedos-org/ebuild/issues/567) |
| EI13 | Silicon and accelerator research interface | Co-owner | [embeddedos-org/epu#3](https://github.com/embeddedos-org/epu/issues/3) |
| EI26 | Media-buffer contract | Co-owner | [embeddedos-org/eos#639](https://github.com/embeddedos-org/eos/issues/639) |
| EI27 | Component release-lane conformance | Co-owner | [embeddedos-org/.github#60](https://github.com/embeddedos-org/.github/issues/60) |
| EI28 | Typed results and not-run reporting in component repositories | Co-owner | [embeddedos-org/.github#61](https://github.com/embeddedos-org/.github/issues/61) |
| EI33 | Owners for unassigned components and tracks | Co-owner | [embeddedos-org/.github#63](https://github.com/embeddedos-org/.github/issues/63) |
| EI35 | Licence and version metadata consistency | Co-owner | [embeddedos-org/eOffice#142](https://github.com/embeddedos-org/eOffice/issues/142) |

Related, not owned: EI15 (G0 security track via private advisories, [embeddedos-org/.github#56](https://github.com/embeddedos-org/.github/issues/56)), EI18 (evidence store and CI hygiene), EI21 (component boundary migrations; moves ebuild `model`/`quantize` and eOffice AI providers towards eAI) and EI29 (contract index coverage).

## Repository-local ADRs

None. The repository has no `decisions/`, `docs/adr/` or `adr/` directory at this commit. Design notes that read like decisions are reconciled in [In-repository design documents](#in-repository-design-documents); none is an ADR.

## Organisation design

- Package: [docs/ecosystem](https://github.com/embeddedos-org/.github/tree/master/docs/ecosystem)
- End-to-end flow: [end-to-end-flow.md](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/end-to-end-flow.md)
- Adoption issue: [embeddedos-org/eAI#200](https://github.com/embeddedos-org/eAI/issues/200)
- Backlog issues: [EI20 eAI#199](https://github.com/embeddedos-org/eAI/issues/199), [EI09 eSec#21](https://github.com/embeddedos-org/eSec/issues/21), [EI16 .github#57](https://github.com/embeddedos-org/.github/issues/57), [EB:B17 ebuild#567](https://github.com/embeddedos-org/ebuild/issues/567), [EI13 epu#3](https://github.com/embeddedos-org/epu/issues/3), [EI26 eos#639](https://github.com/embeddedos-org/eos/issues/639), [EI27 .github#60](https://github.com/embeddedos-org/.github/issues/60), [EI28 .github#61](https://github.com/embeddedos-org/.github/issues/61), [EI33 .github#63](https://github.com/embeddedos-org/.github/issues/63), [EI35 eOffice#142](https://github.com/embeddedos-org/eOffice/issues/142)

## How to keep the set current

1. When a pull request changes a library boundary, a public header, a CMake option, a workflow file or a profile, update the matching subsection in [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md) and the traceability row in the same pull request, and refresh "Last verified against".
2. Every current-state statement cites a path that exists at the recorded commit; re-check paths with `ls` or `rg` before changing the commit SHA.
3. When an EI20 move lands, move the component from "current" to "moved" in the decomposition map and change its traceability rows.
4. When the design package changes a register owner, a flow row or a contract row that names eAI, update the traceability table.
5. Do not add compliance, certification, maturity or release wording without the evidence ADR-208 requires.
6. Security findings never go into these files (EI15).

## Gap tracking

The first-pass gaps that no backlog item covered are in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) (checklist; P1 gaps have their own issues [eAI#201](https://github.com/embeddedos-org/eAI/issues/201) to [eAI#204](https://github.com/embeddedos-org/eAI/issues/204)). Gaps found in the second pass (2026-12-16, design-flow traceability) are in the "Second pass" section of [eAI#205](https://github.com/embeddedos-org/eAI/issues/205); those whose fix belongs in the organisation design are tracked there by EI36 to EI40 in the [ecosystem backlog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/backlog/ecosystem-backlog.yaml) or by open decisions OD-13 to OD-16 ([open decisions](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/open-decisions.md)).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No ADR directory and no reference records for ADR-207 and ADR-208 | No `decisions/` or `docs/adr/` directory at `f90c374` | [eAI#200](https://github.com/embeddedos-org/eAI/issues/200) |
| Register entries owned by eAI are not allocated to any backlog item except where they partly overlap EI20, EB:B17, EI21 or EI13 (V1015, J02, J05, J12; J03, J04; V1025, V1026, V1035): I12, J01, J06, J07, J09, L08, H07, V1012, V1013, V1014, V1016, V1017, V1038, G11 and S2-17 have no item and no acceptance lane | Traceability table; `ecosystem-backlog.yaml` (no item cites these IDs; EI31 allocates only H11 and V1029) | tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) (design package) |
| Track 1 design notes conflict with ADR-207 (inference in the secure partition as an eos service), with J01 and EI21 (model registry, verify and quantize in ebuild) and with §5.4 (MCU-class LLM by default) | [In-repository design documents](#in-repository-design-documents) | tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
| Gaps in the other seven files | See the Gaps section of each file | Per row |
