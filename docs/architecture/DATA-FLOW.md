# eAI: data flow

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Data objects and formats

| Object | Format and location | Cross-repository contract |
| --- | --- | --- |
| Model manifest | `eai_model_manifest_t` (`common/include/eai/manifest.h`): `name[64]`, `kind`, `runtime`, `version[16]`, up to 8 input and 8 output names, `footprint` (`ram_mb`, `storage_mb`), up to 4 compatible architectures, `hash[72]` (`sha256:` string), `finetune_capable`, `train_ram_mb`, `adapter_hash[72]`. Read by `eai_manifest_load` from a key-value text file (`kind` values `llm`, `vision`, `anomaly`, `classification`, `custom`; `runtime` values `llama.cpp`, `onnx`, `tflite`, `custom`) and checked by `eai_manifest_validate` (`common/src/manifest.c`) | EC11 model bundle and task (current schema reference "eAI `manifest.h`") |
| EAI-Min binary model | "EAIM" little-endian file: 32-byte header (magic, version 1, layer count, input and output dimensions, parameter count), 16-byte layer descriptors (rows, cols, bias count, activation none, ReLU or softmax), float32 weights and biases; at most 16 layers and dimension 4096 (header comment and constants in `min/src/runtime.c`) | Repository-local |
| GGUF model | Header, typed key-value metadata and tensor information parsed by `formats/src/gguf_loader.c`; also consumed by the optional llama.cpp runtime (`min/src/runtime_llama.c`) | External format |
| ONNX model | Protobuf parsed by `formats/src/onnx_loader.c`; `eai_onnx_to_graph` returns `EAI_ERR_NOT_IMPLEMENTED` | External format |
| Inference input and output | `eai_inference_input_t` (text and binary buffers) and `eai_inference_output_t` (fixed 4096-byte text, confidence, tokens used, latency) in `common/include/eai/runtime_contract.h` | Part of EC11 "task" semantics (target); not a flow F15 typed observation |
| Training input, output and state | `eai_training_input_t`, `eai_training_output_t`, `eai_training_state_t` (`common/include/eai/runtime_contract.h`) used by the nullable training operations | Repository-local |
| Tensor and compute graph | `eai_tensor_t` (dtype F32 to INT32, shape, data, optional view), `eai_op_t`, `eai_compute_graph_t` (`accel/include/eai/accel.h`) | Repository-local; register V1014 asks for a caller-owned typed tensor ABI separate from the text API |
| Cloud inference request | HTTP request to a configured endpoint when the router selects `EAI_ROUTE_CLOUD` (`min/include/eai_min/router.h`, `min/src/router.c`) | None; V1018 governs provider routing; cloud services are outside the local control path (ADR-207) |
| Configuration and profile | YAML-style `key: value` files with `tools`, `connectors` and `providers` (or `runtimes`) lists and `variant` (`min`, `framework`) and `mode` (`local`, `cloud`, `hybrid`) keys (`common/src/config.c`); six `profiles/*/profile.yaml`; built-in specifications in `common/src/config.c` | Profiles are composer inputs in the target (ADR-203); no EC row |
| Tool call | `eai_kv_t` arguments and `eai_tool_result_t` (`common/include/eai/tool.h`); built-in tool names in [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#common-eai_common) | EC14 agent and context (target owner eFlow, EI20) |
| BCI samples, signal windows and intents | `eai_bci_sample_t`, `eai_bci_signal_t`, `eai_bci_intent_t` (class ID, label up to 64 bytes, confidence) in `bci/include/eai_bci/types.h`; up to 8 channels, 256-sample ring | None in the index; EI29 lists "eNI biosignal frames, intent events"; BCI moves to eNI (EI20) |
| eIPC intent and chat messages | JSON payloads decoded with `eipc_intent_from_json` and `eipc_chat_request_from_json` in `common/src/eipc_listener.c`; BCI intents formatted as JSON in `bci/src/bci_eipc.c` | eIPC framing is the interim EC10 authority; the index does not list eAI on EC10 (gap) |
| Field data | Connector `read`, `write` and `subscribe` buffers (up to `EAI_CONNECTOR_BUF_MAX`, 4096 bytes) in `framework/include/eai_fw/connector.h` | Field writes move behind the actuator owner (EI20) |
| Fusion estimate | Fused value and error covariance per group (`framework/include/eai_fw/sensor_fusion.h`); EKF state and variance (`framework/include/eai_fw/ekf.h`) | None; Fusion/world model cluster; V1012, V1013 |
| Model catalogue entry | Static table in `models/models.c` | LLM catalogue moves to eLLM (EI20) |
| Media buffer | Not present | EC19 (eAI perception is a named consumer; EI26) |

## Flow diagram

Current state of the main inference path, as wired in `min/src/runtime.c`, `common/src/runtime_contract.c` and `common/src/manifest.c`.

```mermaid
flowchart LR
  MF["manifest file (key-value text)"] -->|"eai_manifest_load"| MAN["eai_model_manifest_t"]
  MAN -->|"eai_manifest_validate"| RT["eai_runtime_t (runtime_contract.c)"]
  MODEL["model file (EAIM, GGUF or other)"] -->|"ops.load_model"| RT
  IN["eai_inference_input_t (text or binary)"] -->|"eai_runtime_infer"| RT
  RT -->|"selected backend: stub, llama.cpp or custom"| OUT["eai_inference_output_t (text, confidence, latency)"]
  OUT --> AGENT["agent loop (min/src/agent.c)"]
  AGENT -->|"tool call"| TOOLS["tool registry (common/src/tool_registry.c)"]
  ENI["eNI over eIPC"] -->|"intent message (JSON)"| LIS["eipc_listener.c"]
  LIS -->|"intent, eai serve builds a goal (cli/src/main.c)"| AGENT
```

BCI path, current state (`bci/src/pipeline.c`):

```mermaid
flowchart LR
  DEV["BCI device (simulator, OpenBCI)"] --> PRE["preprocess (bci/src/signal.c)"]
  PRE --> DEC["decoder (threshold or SNN)"]
  DEC --> SINK["output sink (log or GPIO)"]
  DEC -.->|"optional"| BRIDGE["eIPC bridge (bci/src/bci_eipc.c)"]
```

Target placement in the runtime design (caption: target, from `diagrams/06-runtime.mmd` and the flow matrix):

```mermaid
flowchart LR
  CAP["Z0 capture: typed observation"] -->|"flow F04: granted read handle"| W["Z3 eAI model worker"]
  AID["Z2 aid manager (eos-aid, owner eAI)"] -->|"flow F14: admitted model, bounded buffer, deadline"| W
  W -->|"flow F15: typed observation, model version, quality, status, no authority"| EVT["Z2 eos-aid or eos-eventd"]
  MED["Z3 media worker"] -->|"flow F16: EC19 frame handle"| EVT
  W -.->|"flow F28, flow F33: denied"| OUTX["Z0 output or arbitrary network"]
```

## Flow-matrix rows eAI takes part in

From the baseline [flow matrix](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/flow-matrix.csv). "Mechanism today" cites the code that comes closest; none of these rows is implemented as the matrix defines it. The forbidden rows (flow F28 to flow F34) are listed as required controls in [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md#forbidden-flows-eai-must-deny).

| Flow | Source to destination | eAI role | Required authority or constraint | Negative acceptance | Mechanism today |
| --- | --- | --- | --- | --- | --- |
| flow F04 | Z0 capture to Z3 inference worker | Consumer | Scope, lifetime, no write to controller memory | Deny invalid handles and stale completion | None; caller-supplied buffers in `eai_inference_input_t` |
| flow F12 | Z2 state/context to Z3 agent | Consumer (agent code, moving to eFlow) | Data scope, access check at retrieval, redaction | Cross-tenant, stale or revoked source denied | None; local agent memory `min/src/memory_lite.c` |
| flow F13 | Z3 agent/MCP adapter to Z2 workflowd | Producer (agent code, moving) | Task, tool schema, budgets and caller identity | Injection, undeclared tool, cancel/restart | None; no typed proposal path (agent code moves to eFlow, EI20) |
| flow F14 | Z2 aid manager to Z3 model worker | Owner of `eos-aid` (`architecture.md` §5.1) | Admitted model, bounded buffer and deadline | Unsupported backend, invalid buffer, timeout | None; no worker process |
| flow F15 | Z3 model worker to Z2 aid/eventd | Producer | Model/version, quality, status, no authority | Mock or invalid output rejected | None; `eai_inference_output_t` carries no model version or status, and the stub backend answers placeholder text |
| flow F16 | Z3 media worker to Z2 aid/eventd | Consumer (perception) | Clock, format, length, owner, permissions | Stale or revoked handle, invalid codec, backpressure | None (EC19, EI26) |
| flow F17 | Z2/Z1 authorized producer to Z1 auditd | Producer of admission decisions (target) | Correlation IDs, bounded redacted record | Deny deletion and unbounded log pressure | None; in-memory ring in `min/src/security_lite.c` |
| flow F24 | Z5 CI to Z5 independent signer | Producer of candidates and evidence | Source digest, tests, role separation | Unapproved candidate rejected; no key export | Partial: `release.yml` validates, builds and signs in one workflow |
| flow F25 | Z5 independent signer to Z6 artifact service | Producer of releases | Signed manifest and actual artifact digest | Consumer verification failure | Partial: GitHub releases with `SHA256SUMS.txt` from `release.yml`; source tarball from `ci.yml` |

Rows where eAI is named by the diagrams but the matrix gives the authority to another owner: flow F19 and flow F20 (artifact to `eos-updated`, updater to boot/update path) carry model bundles under V1020; eAI supplies the bundle and eFirmware owns the path.

## Persistence

| Data | Format | Where it is written | Path |
| --- | --- | --- | --- |
| Adaptive preferences | One line per entry, `key\|value\|type\|weight\|decay_rate` (format string `%s\|%s\|%d\|%.6f\|%.6f`) | File named by the caller; written to a per-process temporary file and renamed over the destination | `common/src/adaptive.c` (`eai_pref_save`, `eai_pref_load`) |
| Framework memory entries marked persistent | One line per entry, `namespace\|key\|value` | File named by the caller | `framework/src/memory.c` (`eai_fw_mem_save`, `eai_fw_mem_load`) |
| Pending update image | Copied file; state machine IDLE to DONE, FAILED or ROLLING_BACK | File named by the caller | `min/src/update.c` |
| Training checkpoints and adapters | Backend-defined | Through the nullable `save_checkpoint` and `load_adapter` operations | `common/include/eai/runtime_contract.h` |
| Logs | Text lines with level and module tag | `stderr` by default, or a `FILE *` set with `eai_log_set_output` | `common/src/log.c` |
| Metrics and spans | In memory; printed on request | Process memory | `framework/src/observability.c`, `min/src/observability_lite.c` |
| Audit entries | In-memory ring of 256 entries | Process memory | `min/src/security_lite.c` |

No database, no outbox and no durable event store exist in eAI. Host storage, events and provenance are eDB's role (ADR-207 decision 3).

## Provenance and evidence records produced

| Record | Producer | State at `f90c374` |
| --- | --- | --- |
| CTest results and logs | `ci.yml` job `test-c` | Job output only; no stored receipt |
| Python coverage report | `ci.yml` job `test-python` uploads `coverage.xml` to Codecov | No coverage figure is claimed in this document |
| Cortex-M4 static libraries | `ci.yml` job `build-arm` uploads `build/arm/**/*.a` (retention 90 days) | Artifact, no digest record |
| Release checksums, SBOMs and signatures | `release.yml` job `release`: `SHA256SUMS.txt`, CycloneDX and SPDX SBOMs, cosign keyless signature bundles | The five most recent `release.yml` runs (tags v1.3.0 to v1.9.0) concluded "failure" (`gh run list --workflow release.yml`, read 2026-12-15), so no signed release from this workflow is verified |
| EC06 test receipts (ADR-208) | none | Not produced |
| Model provenance (ADR-205) | none | The manifest carries a hash string; no signed bundle, rights record or evaluation reference is produced |

## Current state

- EC11 exists only as the C struct and key-value loader above; the manifest is a repository-local format that lacks most of the draft's fields (see Gaps).
- The default runtime returns placeholder output for backend selections that are not built (see [ERROR-HANDLING.md](ERROR-HANDLING.md#gaps)), so inference output at this commit is not model evidence.
- None of the flow-matrix rows above is implemented; eAI runs inside its caller and exchanges data by function call.
- eAI produces no typed evidence records of the kind ADR-208 defines.

## Target state (v10.2.1)

- EC11 carries digest, format, preprocessing, runtime, backend and driver, operators, resource and evaluation budgets and rights, with a signature verified on load; eLLM implements the same contract through an adapter (contract index EC11; EI20).
- The `eos-aid` manager and Z3 model workers implement flow F14 and flow F15: an admitted model, bounded buffer and deadline go in; a typed observation with model version, quality and status and no authority comes out; mock or invalid output is rejected (`architecture.md` §5.1; diagram 06).
- EC19 media buffers reach perception with format, size, DMA ownership, timestamps, backpressure, release and privacy fields; high-rate streams never travel over MCP unless a contract allows it (EI26).
- Each evidence dimension (build, host test, simulation, hardware) is recorded per target, operation and artifact (ADR-208); model admission produces a record of digest, signature, rights, budget and evaluation (ADR-205, EI20).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| The EC11 reference type lacks most fields of the baseline model-bundle draft (`intended_use`, `artifact_digest`, `signature_ref`, `rights`, `preprocessing_digest`, `runtime_abi`, `backend_digest`, `board_rev`, `input_tensor`, `output_tensor`, `resource_limits`, `policy_digest`, `evaluation_ref`, `fallback_bundle`, `promotion_allowed`) and uses a key-value text file rather than JSON | `common/include/eai/manifest.h`; `docs/ecosystem/baseline/contracts/model-bundle-draft.json` in `.github` | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| No eLLM adapter or binding | `rg -i ellm` over `common/`, `min/`, `framework/`, `accel/`, `formats/`, `models/` and the CMake files finds no reference | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| EC19 consumer side absent, although the `smart-camera` profile declares a camera and an NPU | `profiles/smart-camera/profile.yaml`; no media type under `common/`, `accel/` or `min/` | EI26 ([eos#639](https://github.com/embeddedos-org/eos/issues/639)) |
| EC19, the contract eAI perception consumes, sits outside the "EC01-EC18" range that `architecture.md` (diagram source and package index), `diagrams/01-ecosystem.mmd`, ADR-203 and the EI02 acceptance criterion still cite, while the glossary and the contract index define EC01-EC19 | `.github` `docs/ecosystem/architecture.md` lines 186, 796 and 1164; `diagrams/01-ecosystem.mmd`; `decisions/ADR-203-one-composer-one-contract-index-domain-owned-schemas.md`; `backlog/ecosystem-backlog.yaml` (EI02); `glossary.md` | tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) (design package) |
| flow F14 and flow F15 (aid manager to model worker, typed observation out) have no mechanism in eAI, and no backlog item carries them: `architecture.md` §5.1 maps `eos-aid` to EI20, but EI20's acceptance criteria name only admission and decomposition | Flow-matrix rows above; EI20 acceptance criteria in `ecosystem-backlog.yaml` | tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) (design package) |
| The contract index does not list eAI on EC10: eAI consumes eIPC intent and chat messages today and is the flow F15 observation producer in the target | `common/src/eipc_listener.c`; contract index row EC10 (producers "eos (device); gateway units") | tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) (design package) |
| No typed evidence records (EC06, ADR-208) are produced for build, test or release | `.github/workflows/ci.yml`, `.github/workflows/release.yml` | [eAI#204](https://github.com/embeddedos-org/eAI/issues/204), EI28 |
