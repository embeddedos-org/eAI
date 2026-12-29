# eAI: error handling

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Error model and codes

Every public C function in the libraries returns `eai_status_t` (`common/include/eai/types.h`); `eai_status_str` maps a code to text (`common/src/runtime_contract.c`). The enum has 26 values:

| Group | Codes |
| --- | --- |
| Success | `EAI_OK` |
| Generic | `EAI_ERR_NOMEM`, `EAI_ERR_INVALID`, `EAI_ERR_NOT_FOUND`, `EAI_ERR_IO`, `EAI_ERR_TIMEOUT`, `EAI_ERR_PERMISSION`, `EAI_ERR_CONFIG` |
| Runtime and model | `EAI_ERR_RUNTIME`, `EAI_ERR_UNSUPPORTED`, `EAI_ERR_NOT_IMPLEMENTED`, `EAI_ERR_STALE_MODEL`, `EAI_ERR_RESOURCE_BUDGET`, `EAI_ERR_FORMAT`, `EAI_ERR_SIGNATURE` |
| Learning | `EAI_ERR_LEARNING`, `EAI_ERR_ADAPTER` |
| Transport and field | `EAI_ERR_CONNECT`, `EAI_ERR_PROTOCOL` |
| BCI | `EAI_ERR_BCI_SIGNAL`, `EAI_ERR_BCI_CALIBRATION`, `EAI_ERR_BCI_DECODE` |
| Platform and accelerator | `EAI_ERR_PLATFORM`, `EAI_ERR_ACCEL`, `EAI_ERR_DELEGATE`, `EAI_ERR_HW_UNAVAILABLE` |

The BCI C API (`bci/include/eai_bci/api.h`) returns `int` (0 or -1) and NULL handles instead of `eai_status_t`; for example `eai_bci_poll` maps a non-`EAI_OK` pipeline step to -1 (`bci/src/api.c`). The CLI maps failures to exit code 1 and prints `eai_status_str` text (`cli/src/main.c`).

Documented behaviour of the runtime contract (`common/include/eai/runtime_contract.h`): `EAI_ERR_INVALID` for NULL arguments, `EAI_ERR_UNSUPPORTED` when a backend operation is NULL, `EAI_ERR_RUNTIME` when inference is requested without a loaded model, otherwise the backend's status.

| Module | Status behaviour | Path |
| --- | --- | --- |
| Tensor dispatch | `EAI_ERR_INVALID` for an empty graph; `EAI_ERR_DELEGATE` when no CPU backend is registered; otherwise the CPU backend's status | `accel/src/accel.c` |
| CPU backend | `EAI_ERR_UNSUPPORTED` for ops or dtypes it does not implement; `EAI_ERR_INVALID` for bad indices or shapes | `accel/src/backend_cpu.c` |
| Optional accelerator backends | `EAI_ERR_NOT_IMPLEMENTED` from compute | `accel/src/backend_vulkan.c`, `accel/src/backend_qnn.c`, `accel/src/backend_coreml.m` |
| Accelerator registry | `EAI_ERR_NOMEM` when 8 backends are registered | `accel/src/accel.c` |
| ONNX graph conversion | `EAI_ERR_NOT_IMPLEMENTED` | `formats/src/onnx_loader.c` |
| Modbus connector | Protocol errors (`EAI_ERR_PROTOCOL`) separate from connection loss (`EAI_ERR_CONNECT`) | `framework/src/connector_modbus.c`; [CHANGELOG.md](../../CHANGELOG.md), Unreleased |
| Profile loading | `EAI_ERR_NOT_FOUND` for an unknown profile name; `eai run` stops with exit code 1 | `common/src/config.c`, `cli/src/main.c` |
| Adaptive store | `EAI_ERR_INVALID` for values that cannot be stored or a NaN decay; `EAI_ERR_IO` when a save fails | `common/include/eai/adaptive.h`, `common/src/adaptive.c` |
| BCI device read | `EAI_ERR_BCI_SIGNAL` when not streaming | `bci/src/device_*.c` |

State enums that carry failure information besides the return code:

| State model | Values | Header |
| --- | --- | --- |
| Connector | `EAI_CONN_DISCONNECTED`, `EAI_CONN_CONNECTING`, `EAI_CONN_CONNECTED`, `EAI_CONN_ERROR` | `framework/include/eai_fw/connector.h` |
| Fusion source | `EAI_FUSION_SRC_OK`, `_STALE`, `_FAILED`, `_EXCLUDED` | `framework/include/eai_fw/sensor_fusion.h` |
| Sensor | `EAI_SENSOR_OK`, `_STALE`, `_FAULT`, `_OFFLINE` | `min/include/eai_min/sensor.h` |
| Health | `EAI_HEALTH_OK`, `_DEGRADED`, `_CRITICAL`, `_UNKNOWN` | `min/include/eai_min/observability_lite.h` |
| Update | `EAI_UPDATE_IDLE`, `_DOWNLOADING`, `_VERIFYING`, `_APPLYING`, `_DONE`, `_FAILED`, `_ROLLING_BACK` | `min/include/eai_min/update.h` |
| Federated round | `EAI_FED_IDLE` to `EAI_FED_COMPLETE`, `EAI_FED_ERROR` | `framework/include/eai_fw/federated.h` |
| BCI device | `EAI_BCI_STATE_DISCONNECTED`, `_CONNECTING`, `_STREAMING`, `_ERROR`, `_CALIBRATING` | `bci/include/eai_bci/types.h` |
| Guardrail action | `EAI_GUARD_BLOCK`, `_WARN`, `_LOG`, `_ALLOW` | `framework/include/eai_fw/guardrails.h` |
| Power | FULL, ECO, LOW, CRITICAL (inference allowed or not through `eai_min_power_should_infer`) | `min/include/eai_min/power.h` |

```mermaid
flowchart TD
  CALL["caller: eai_runtime_infer"] --> ARGS{"arguments valid?"}
  ARGS -->|"no"| E1["EAI_ERR_INVALID"]
  ARGS -->|"yes"| LOADED{"model loaded?"}
  LOADED -->|"no"| E2["EAI_ERR_RUNTIME"]
  LOADED -->|"yes"| OP{"backend infer op present?"}
  OP -->|"no"| E3["EAI_ERR_UNSUPPORTED"]
  OP -->|"yes"| BE["backend status"]
  BE --> STUB["stub backend: EAIM dense result, or EAI_OK with placeholder text (current)"]
  BE --> REAL["llama.cpp or custom backend: its own status"]
```

## Timeouts and retries

| Mechanism | Value | Path |
| --- | --- | --- |
| Agent iteration bound | Task `max_iterations`, default `EAI_AGENT_MAX_ITERATIONS` (10); the CLI uses 3 | `min/include/eai_min/agent.h`, `min/src/agent.c`, `cli/src/main.c` |
| Router timeout field | 5000 ms default | `min/src/router.c` |
| Sensor staleness | 5000 ms default, settable | `min/src/sensor.c`, `framework/src/sensor_fusion.c` (`eai_fw_fusion_set_stale_timeout`) |
| Modbus socket send and receive timeout | 5000 ms default, `timeout_ms` parameter; TCP connect uses the operating-system default | `framework/src/connector_modbus.c` |
| Update retries | `max_retries` 3 | `min/src/update.c` |
| Guardrail rate limit | Settable through `eai_fw_guard_set_rate_limit` | `framework/src/guardrails.c` |
| Inference latency budget | Profiles declare `max_inference_ms` (for example 100 in `profiles/smart-camera/profile.yaml`); enforcement is not verified by this document | `profiles/` |

No backoff or circuit-breaker logic was found in the libraries (searched with `rg` for `backoff` and `retry`).

## Pass, fail and not run

ADR-208: an unexpected timeout, a missing tool, a skipped or incomplete step, and a stub result are never a pass.

| Situation | Treatment today | Evidence |
| --- | --- | --- |
| CTest with zero registered tests | Fails (`--no-tests=error`) | `.github/workflows/ci.yml` job `test-c` |
| Failing test or cross build in `ci.yml` | Fails the job; comments in the workflow state that no always-true fallback is used | `.github/workflows/ci.yml` jobs `test-c`, `build-arm` |
| Assertion-based tests in Release builds | `NDEBUG` is stripped for the test directory so assertions still run | `tests/CMakeLists.txt` |
| Inference through the stub backend | Returns `EAI_OK` with placeholder text when the model file is not EAIM; this is not model evidence | `min/src/runtime.c`; [README.md](../../README.md), "Status" |
| Accelerator stub compute | `EAI_ERR_NOT_IMPLEMENTED` (an explicit not-run, consistent with J05 "no mock success") | `accel/src/backend_vulkan.c`, `accel/src/backend_qnn.c` |
| `eai convert` | Prints "Conversion complete." and exits 0 after parsing only; not a conversion result | `tools/convert/eai_convert.c` |
| Emotiv and Muse BCI adapters | Return zero-filled samples with `EAI_OK`; not signal evidence | `bci/src/device_emotiv.c`, `bci/src/device_muse.c` |
| Test sources not registered in CTest | Not run | `tests/test_emulation_simulation.c`, `tests/test_performance_benchmarks.c` |
| Test steps in non-allowlisted workflows that tolerate failure | Not a pass under ADR-208; these workflows are not evidence lanes | `.github/workflows/cross-platform-hal.yml`, `.github/workflows/weekly.yml` |
| EoSim and QEMU scheduled runs | Not run for eAI: they do not build eAI | `.github/workflows/qemu-test.yml`, `simulation-test.yml`, `eosim-sanity.yml` |
| Python suites | Mostly exercise Python reference code or a stubbed core module, not the compiled C library (README, "Test") | `tests/unit/`, `tests/functional/` |

## Recovery and rollback

- Runtime reload unloads the previous model first; if the backend's unload fails, the loaded state and manifest stay intact so the caller can retry (`common/include/eai/runtime_contract.h`).
- Adaptive preferences are saved through a temporary file and a rename, and loaded only after the whole file is readable (`common/src/adaptive.c`; [CHANGELOG.md](../../CHANGELOG.md), Unreleased).
- The update helpers have `eai_min_update_rollback` (`min/include/eai_min/update.h`) and `eai_fw_updmgr_rollback` with `eai_fw_updmgr_confirm_boot` (`framework/include/eai_fw/update_manager.h`); update moves to eFirmware under EI20 and is not counted as an eAI recovery mechanism.
- On a failed connect, a connector's state is set to `EAI_CONN_ERROR` (`framework/include/eai_fw/connector.h`).
- Fusion excludes stale or failed sources from a fused value (source states above; `framework/src/sensor_fusion.c`).
- There is no model fallback chain in the code; the design requires one as part of admission (`architecture.md` §5.4; register V1015, J02).

## Logging

- `eai_log_write` with levels TRACE to FATAL, default INFO, written to `stderr` unless `eai_log_set_output` sets a file (`common/include/eai/log.h`, `common/src/log.c`). Each module passes a module tag (for example `min-rt` in `min/src/runtime.c`, `manifest` in `common/src/manifest.c`, `bci` in `bci/src/*.c`).
- EAI-Framework keeps counters, gauges and spans in memory and prints them on request (`framework/include/eai_fw/observability.h`); EAI-Min keeps counters, latency and a health value (`min/include/eai_min/observability_lite.h`).
- No structured (machine-readable) log format and no log-rate limiting were found.

## Current state

- One flat status enum shared by the libraries; no namespaces, retryability or side-effect information; the BCI C API uses its own integer convention.
- Several paths report success without doing the work (stub inference, `eai convert`, Emotiv and Muse adapters); the optional accelerator backends report `EAI_ERR_NOT_IMPLEMENTED` instead.
- Bounded loops and I/O timeouts exist in the agent, sensor, fusion and Modbus paths.

## Target state (v10.2.1)

- Unbuilt or unsupported backends return an explicit error, never stub success (EI20, ADR-207 decision 4, ADR-208; register V1015 "no silent mock fallback").
- Status and error codes are stable, namespaced and carry retryability and side-effect information; a success code is never returned on a failure path (EC17, CP04, EI09).
- Missing, corrupt or incompatible models, stub results, out-of-memory and latency-budget violations are covered by negative tests (EC11 negative-test column); unsupported backend, invalid buffer and timeout are rejected on flow F14, and mock or invalid output on flow F15 (flow matrix).
- Placeholder paths report not run or unsupported and are never counted as passes (EI28).
- Required jobs use no `continue-on-error` and no always-true fallback (ADR-208 decision 5, EI18).
- Health distinguishes process alive, service ready and workflow healthy for any eAI service unit (end-to-end stage 10 outputs).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| Backend selections without a real implementation (llama.cpp when not built, ONNX, TFLite, custom) use the stub backend, which returns `EAI_OK` with placeholder output instead of an explicit error | `min/src/runtime.c` (`eai_min_runtime_create`); [README.md](../../README.md), "Status"; `architecture.md` §5.4 | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| `eai convert` and the Emotiv and Muse adapters report success without doing the work | `tools/convert/eai_convert.c`; `bci/src/device_emotiv.c`, `bci/src/device_muse.c` | EI28 ([.github#61](https://github.com/embeddedos-org/.github/issues/61)) |
| `eai_status_t` is not an EC17-style namespaced code set and has no retryability or side-effect fields; the BCI C API uses a different convention | `common/include/eai/types.h`; `bci/include/eai_bci/api.h`; contract index row EC17 | EI09 ([eSec#21](https://github.com/embeddedos-org/eSec/issues/21)) |
| Test steps in `cross-platform-hal.yml` and `weekly.yml` tolerate failures, so their results are not evidence under ADR-208 | `.github/workflows/cross-platform-hal.yml`, `.github/workflows/weekly.yml` | EI18 |
| No model fallback chain or latency-budget enforcement is evidenced | No fallback code in `min/` or `framework/src/runtime_manager.c`; profiles declare budgets only | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
