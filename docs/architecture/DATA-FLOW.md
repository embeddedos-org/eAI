# eAI: data flow

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Data objects and formats

| Object | Format and location | Cross-repository contract |
| --- | --- | --- |
| Model manifest | `eai_model_manifest_t` (name, kind, runtime, version, inputs, outputs, RAM and storage footprint, compatible architectures, `sha256:` hash string, training metadata) in `common/include/eai/manifest.h`; read from a key-value text file by `eai_manifest_load` and checked by `eai_manifest_validate` (`common/src/manifest.c`) | EC11 model bundle and task (current schema reference "eAI `manifest.h`") |
| EAI-Min binary model | "EAIM" header, per-layer descriptors and float32 weights for dense layers, documented in the header comment of `min/src/runtime.c` | Repository-local |
| GGUF model | Header, metadata and tensor information parsed by `formats/src/gguf_loader.c`; also consumed by the optional llama.cpp runtime (`min/src/runtime_llama.c`) | External format |
| ONNX model | Protobuf parsed by `formats/src/onnx_loader.c`; conversion to a compute graph is not implemented (README, "Model formats") | External format |
| Inference input and output | `eai_inference_input_t` (text and binary buffers) and `eai_inference_output_t` (fixed 4096-byte text, confidence, tokens used, latency) in `common/include/eai/runtime_contract.h` | Part of EC11 "task" semantics (target) |
| Cloud inference request | Prompt sent to a configured cloud endpoint when the EAI-Min router selects `EAI_ROUTE_CLOUD` (`min/include/eai_min/router.h`, `min/src/router.c`) | None; cloud services are outside the local control path (ADR-207) |
| Tensor and compute graph | `eai_tensor_t`, `eai_op_t`, `eai_compute_graph_t` in `accel/include/eai/accel.h` | Repository-local |
| Configuration and profile | YAML-style files (`profiles/*/profile.yaml`) and built-in profile specifications in `common/src/config.c`; `eai_config_t` in `common/include/eai/config.h` | Profiles are composer inputs in the target (ADR-203); no EC row |
| Tool call | `eai_kv_t` arguments and `eai_tool_result_t` (`common/include/eai/tool.h`) | EC14 agent and context (target owner eFlow, EI20) |
| BCI samples, features and intents | Device to preprocessor to decoder to output, per `docs/bci/architecture.md` ("Data Flow"); intent semantics in `docs/bci/intent-decoder-contract.md` | None in the index; BCI moves to eNI (EI20) |
| eIPC intent and chat messages | Received and acknowledged through the eIPC C SDK server API in `common/src/eipc_listener.c` (message types intent and chat); BCI bridge in `bci/src/bci_eipc.c` | eIPC framing is the interim EC10 framing authority; eAI is not listed as an EC10 consumer |
| Field data | Connector `read`, `write` and `subscribe` buffers (up to `EAI_CONNECTOR_BUF_MAX`, 4096 bytes) in `framework/include/eai_fw/connector.h` | Field writes move behind the actuator owner (EI20) |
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
  ENI["eNI over eIPC"] -->|"intent message"| LIS["eipc_listener.c"]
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

## Persistence

| Data | Where it is written | Path |
| --- | --- | --- |
| Adaptive preferences | File named by the caller, written through a temporary file and rename | `common/src/adaptive.c` |
| Framework memory entries marked persistent | File named by the caller | `framework/src/memory.c` |
| Pending update image | File named by the caller | `min/src/update.c` |
| Training checkpoints and adapters | Through the nullable `save_checkpoint` and `load_adapter` operations of the runtime contract | `common/include/eai/runtime_contract.h` |
| Logs | `stderr` by default, or a `FILE *` set with `eai_log_set_output` | `common/src/log.c` |
| Metrics and spans | In memory; printed by `eai_fw_obs_dump_metrics` and `eai_fw_obs_dump_spans` | `framework/src/observability.c` |

No database, no outbox and no durable event store exist in eAI. Host storage, events and provenance are eDB's role (ADR-207 decision 3).

## Provenance and evidence records produced

| Record | Producer | State at `f90c374` |
| --- | --- | --- |
| CTest results and logs | `ci.yml` job `test-c` | Job output only; no stored receipt |
| Python coverage report | `ci.yml` job `test-python` uploads `coverage.xml` to Codecov | No coverage figure is claimed in this document |
| Cortex-M4 static libraries | `ci.yml` job `build-arm` uploads `build/arm/**/*.a` (retention 90 days) | Artifact, no digest record |
| Release checksums, SBOMs and signatures | `release.yml` job `release`: `SHA256SUMS.txt`, CycloneDX and SPDX SBOMs, cosign keyless signature bundles | The five most recent `release.yml` runs (tags v1.3.0 to v1.9.0) concluded "failure" (`gh run list --workflow release.yml`), so no signed release from this workflow is verified |
| EC06 test receipts (ADR-208) | none | Not produced |
| Model provenance (ADR-205) | none | The manifest carries a hash string; no signed model bundle, rights record or evaluation reference is produced |

## Current state

- EC11 exists only as the C struct and key-value loader above; the manifest is a repository-local format.
- The default runtime returns placeholder output for most backend selections (see [ERROR-HANDLING.md](ERROR-HANDLING.md#gaps)), so inference output at this commit is not model evidence.
- eAI produces no typed evidence records of the kind ADR-208 defines.

## Target state (v10.2.1)

- EC11 carries digest, format, preprocessing, runtime, backend and driver, operators, resource and evaluation budgets and rights, with a signature verified on load; eLLM implements the same contract through an adapter (contract index EC11; EI20).
- EC19 media buffers reach perception with format, size, DMA ownership, timestamps, backpressure, release and privacy fields; high-rate streams never travel over MCP unless a contract allows it (EI26).
- Inference outputs reach the controller only as typed observations or proposals (EC10, ADR-207 decision 2; `architecture.md` §5.1 diagram "typed observation").
- Each evidence dimension (build, host test, simulation, hardware) is recorded per target, operation and artifact (ADR-208); model admission produces a record of digest, signature, rights, budget and evaluation (ADR-205, EI20).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| The EC11 reference type lacks most fields of the baseline model-bundle draft (for example rights, preprocessing digest, backend digest, runtime ABI, latency and peak-memory limits, evaluation reference, fallback bundle, intended use), and uses a key-value text file rather than the draft's JSON | `common/include/eai/manifest.h`; `docs/ecosystem/baseline/contracts/model-bundle-draft.json` in `.github` | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| No eLLM adapter or binding; the runtime design note names `eosllm` as the first implementation | `rg -i ellm` over `common/`, `min/`, `framework/`, `accel/`, `formats/`, `models/` and the CMake files finds no reference; `docs/track1/runtime-api.md` cross-links | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| EC19 consumer side absent: no media-buffer type, although the `smart-camera` profile declares a camera and an NPU | `profiles/smart-camera/profile.yaml`; no media or frame-buffer type under `common/`, `accel/` or `min/` | EI26 ([eos#639](https://github.com/embeddedos-org/eos/issues/639)) |
| eAI consumes eIPC intent and chat messages but the contract index does not list eAI as an EC10 consumer, and the design is silent on whether this path survives the BCI move | `common/src/eipc_listener.c`; contract index row EC10 | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| No typed evidence records (EC06, ADR-208) are produced for build, test or release | `.github/workflows/ci.yml`, `.github/workflows/release.yml` | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
