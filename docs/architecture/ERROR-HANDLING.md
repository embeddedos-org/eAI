# eAI: error handling

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Error model and codes

Every public C function returns `eai_status_t` (`common/include/eai/types.h`); `eai_status_str` maps a code to text (`common/src/runtime_contract.c`). The enum has 26 values:

| Group | Codes |
| --- | --- |
| Success | `EAI_OK` |
| Generic | `EAI_ERR_NOMEM`, `EAI_ERR_INVALID`, `EAI_ERR_NOT_FOUND`, `EAI_ERR_IO`, `EAI_ERR_TIMEOUT`, `EAI_ERR_PERMISSION`, `EAI_ERR_CONFIG` |
| Runtime and model | `EAI_ERR_RUNTIME`, `EAI_ERR_UNSUPPORTED`, `EAI_ERR_NOT_IMPLEMENTED`, `EAI_ERR_STALE_MODEL`, `EAI_ERR_RESOURCE_BUDGET`, `EAI_ERR_FORMAT`, `EAI_ERR_SIGNATURE` |
| Learning | `EAI_ERR_LEARNING`, `EAI_ERR_ADAPTER` |
| Transport and field | `EAI_ERR_CONNECT`, `EAI_ERR_PROTOCOL` |
| BCI | `EAI_ERR_BCI_SIGNAL`, `EAI_ERR_BCI_CALIBRATION`, `EAI_ERR_BCI_DECODE` |
| Platform and accelerator | `EAI_ERR_PLATFORM`, `EAI_ERR_ACCEL`, `EAI_ERR_DELEGATE`, `EAI_ERR_HW_UNAVAILABLE` |

Documented behaviour of the runtime contract (`common/include/eai/runtime_contract.h`): `EAI_ERR_INVALID` for NULL arguments, `EAI_ERR_UNSUPPORTED` when a backend operation is NULL, `EAI_ERR_RUNTIME` when inference is requested without a loaded model, otherwise the backend's status. Optional accelerator backends return `EAI_ERR_NOT_IMPLEMENTED` from their compute operations (`accel/src/backend_vulkan.c`, `accel/src/backend_qnn.c`). The Modbus connector separates protocol errors (`EAI_ERR_PROTOCOL`) from connection loss (`EAI_ERR_CONNECT`) ([CHANGELOG.md](../../CHANGELOG.md), Unreleased, `framework/connector_modbus`).

```mermaid
flowchart TD
  CALL["caller: eai_runtime_infer"] --> ARGS{"arguments valid?"}
  ARGS -->|"no"| E1["EAI_ERR_INVALID"]
  ARGS -->|"yes"| LOADED{"model loaded?"}
  LOADED -->|"no"| E2["EAI_ERR_RUNTIME"]
  LOADED -->|"yes"| OP{"backend infer op present?"}
  OP -->|"no"| E3["EAI_ERR_UNSUPPORTED"]
  OP -->|"yes"| BE["backend status"]
  BE --> STUB["stub backend: EAI_OK with placeholder text (current)"]
  BE --> REAL["llama.cpp or custom backend: its own status"]
```

## Timeouts and retries

| Mechanism | Value | Path |
| --- | --- | --- |
| Agent iteration bound | Task `max_iterations`, default `EAI_AGENT_MAX_ITERATIONS` (10); the CLI uses 3 | `min/include/eai_min/agent.h`, `min/src/agent.c`, `cli/src/main.c` |
| Local-or-cloud inference router timeout field | 5000 ms default | `min/src/router.c` |
| Sensor staleness | 5000 ms default, settable | `min/src/sensor.c`, `framework/src/sensor_fusion.c` |
| Modbus socket send and receive timeout | 5000 ms default, `timeout_ms` parameter; TCP connect uses the operating-system default | `framework/src/connector_modbus.c` |
| Update retries | `max_retries` 3 | `min/src/update.c` |
| Inference latency budget | Profiles declare `max_inference_ms` (for example `profiles/smart-camera/profile.yaml`); enforcement is not verified by this document | `profiles/` |

No backoff or circuit-breaker logic was found in the libraries (searched with `rg` for `backoff` and `retry`).

## Pass, fail and not run

ADR-208: an unexpected timeout, a missing tool, a skipped or incomplete step, and a stub result are never a pass.

| Situation | Treatment today | Evidence |
| --- | --- | --- |
| CTest with zero registered tests | Fails (`--no-tests=error`) | `.github/workflows/ci.yml` job `test-c` |
| Failing test or cross build in `ci.yml` | Fails the job; comments in the workflow state that no always-true fallback is used | `.github/workflows/ci.yml` jobs `test-c`, `build-arm` |
| Assertion-based tests in Release builds | `NDEBUG` is stripped for the test directory so assertions still run | `tests/CMakeLists.txt` |
| Inference through the stub backend | Returns `EAI_OK` with placeholder text; this is not model evidence | `min/src/runtime.c`; [README.md](../../README.md), "Status" |
| Accelerator stub compute | `EAI_ERR_NOT_IMPLEMENTED` | `accel/src/backend_vulkan.c`, `accel/src/backend_qnn.c` |
| Test steps in non-allowlisted workflows that tolerate failure | Not a pass under ADR-208; these workflows are not evidence lanes | `.github/workflows/cross-platform-hal.yml`, `.github/workflows/weekly.yml` |
| EoSim and QEMU scheduled runs | Not run for eAI: they do not build eAI | `.github/workflows/qemu-test.yml`, `simulation-test.yml`, `eosim-sanity.yml` |
| Python suites | Mostly exercise Python reference code or a stubbed core module, not the compiled C library (README, "Test") | `tests/unit/`, `tests/functional/` |

## Recovery and rollback

- Runtime reload unloads the previous model first; if the backend's unload fails, the loaded state and manifest stay intact so the caller can retry (`common/include/eai/runtime_contract.h`).
- Adaptive preferences are saved through a temporary file and a rename, and loaded only after the whole file is readable (`common/src/adaptive.c`; [CHANGELOG.md](../../CHANGELOG.md), Unreleased).
- The update helper has `eai_min_update_rollback` (`min/include/eai_min/update.h`); update moves to eFirmware under EI20 and is not counted as an eAI recovery mechanism.
- On a failed connect, a connector's state is set to `EAI_CONN_ERROR` (`framework/include/eai_fw/connector.h`).
- There is no model fallback chain in the code; the design requires one as part of admission (`architecture.md` §5.4).

## Logging

- `eai_log_write` with levels TRACE to FATAL, default INFO, written to `stderr` unless `eai_log_set_output` sets a file (`common/include/eai/log.h`, `common/src/log.c`). Each module passes a module tag (for example `min-rt` in `min/src/runtime.c`).
- EAI-Framework keeps counters, gauges and spans in memory and prints them on request (`framework/include/eai_fw/observability.h`).
- No structured (machine-readable) log format and no log-rate limiting were found.

## Current state

- One flat status enum shared by all modules; no namespaces, retryability or side-effect information.
- The stub backend reports success; see the gap below.
- Bounded loops and I/O timeouts exist in the agent, sensor and Modbus paths.

## Target state (v10.2.1)

- Unbuilt or unsupported backends return an explicit error, never stub success (EI20, ADR-207 decision 4, ADR-208).
- Status and error codes are stable, namespaced and carry retryability and side-effect information; a success code is never returned on a failure path (EC17, EI09).
- Missing, corrupt or incompatible models, stub results, out-of-memory and latency-budget violations are covered by negative tests (EC11 negative-test column).
- Required jobs use no `continue-on-error` and no always-true fallback (ADR-208 decision 5, EI18).
- Health distinguishes process alive, service ready and workflow healthy for any eAI service unit (end-to-end stage 10 outputs).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| Backend selections without a real implementation (llama.cpp when not built, ONNX, TFLite, custom) use the stub backend, which returns `EAI_OK` with placeholder output instead of an explicit error | `min/src/runtime.c` (`eai_min_runtime_create`); [README.md](../../README.md), "Status" (Model inference row); `architecture.md` §5.4 | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| `eai_status_t` is not an EC17-style namespaced code set and has no retryability or side-effect fields | `common/include/eai/types.h`; contract index row EC17 | EI09 ([eSec#21](https://github.com/embeddedos-org/eSec/issues/21)) |
| Test steps in `cross-platform-hal.yml` and `weekly.yml` tolerate failures, so their results are not evidence under ADR-208 | `.github/workflows/cross-platform-hal.yml` (`continue-on-error` and always-true fallbacks), `.github/workflows/weekly.yml` | EI18 |
| No model fallback chain or latency-budget enforcement is evidenced | No fallback code found in `min/` or `framework/src/runtime_manager.c`; profiles declare budgets only | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
