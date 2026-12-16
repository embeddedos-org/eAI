# eAI: execution flow

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Entry points

| Entry point | Where | Notes |
| --- | --- | --- |
| `eai version` (`--version`, `-v`), `help` (`--help`, `-h`), `status`, `tools`, `config` | `cli/src/main.c` | Informational commands |
| `eai profile <name>` | `cli/src/main.c` (`cmd_profile`) | Shows a built-in profile |
| `eai run [--profile P]... [--config F]...` | `cli/src/main.c` (`cmd_run`) | Every `--profile` is applied in order and an unknown profile stops the command; `--config` files are applied after the profiles; then EAI-Min or EAI-Framework runs by variant |
| `eai serve [--port N]` | `cli/src/main.c` | Only with `EAI_EIPC_ENABLED`; default port 9090; uses an operator-supplied session key; listens on the loopback address and feeds received intents to the agent |
| `eai bench`, `eai convert <model> [--quantize q4_0\|q8_0] [--output path]`, `eai profiler` | `cli/src/main.c`, `tools/` | Only with `EAI_BUILD_TOOLS`, `EAI_BUILD_ACCEL` and `EAI_BUILD_FORMATS` |
| Library calls | `common/include/eai/runtime_contract.h`, `common/include/eai/eai_api.h`, module headers | Primary use: eAI is linked into callers |
| BCI C API | `bci/include/eai_bci/api.h` | `eai_bci_create` to `eai_bci_destroy` |
| Python bindings | `bindings/python/eai/core.py`, `bindings/python/eai_bci/core.py` | `ctypes` loading of `libeai` and `libeai_bci_shared` |
| Tests | `tests/CMakeLists.txt` (CTest), [run_all_tests.py](../../run_all_tests.py) (pytest) | See [TESTING.md](../../TESTING.md) |
| Container | [Dockerfile](../../Dockerfile), [docker-compose.yml](../../docker-compose.yml) | Builder, test-runner and dev stages |

There is no boot entry point and no service unit: eAI does not start on its own on any target.

## Main sequences

`eai run` in EAI-Min mode, current state (`cli/src/main.c`, `min/src/runtime.c`, `min/src/agent.c`):

```mermaid
sequenceDiagram
  participant U as User
  participant CLI as eai CLI
  participant RT as eai_min runtime
  participant AG as agent loop
  participant TR as tool registry
  U->>CLI: eai run --profile P
  CLI->>TR: eai_tool_registry_init, eai_tools_register_builtins
  CLI->>RT: eai_min_runtime_create(EAI_RUNTIME_LLAMA_CPP)
  Note over RT: stub ops unless built with EAI_LLAMA_CPP
  CLI->>RT: eai_min_runtime_load(models/phi-mini-q4.gguf, manifest)
  CLI->>AG: eai_min_agent_run(task, max 3 iterations)
  loop think, act, observe
    AG->>RT: infer(prompt)
    RT-->>AG: text output
    AG->>TR: execute tool call
    TR-->>AG: tool result
  end
  AG-->>CLI: status and output
  CLI-->>U: print result
```

`eai run` in EAI-Framework mode registers `eai_runtime_stub_ops` with the runtime manager, adds the configured connectors (`mqtt`, `opcua`, `modbus`, `can`), calls `eai_fw_conn_connect_all`, initialises policy, observability and the orchestrator, prints counts and then disconnects and shuts down (`cli/src/main.c`). No workflow runs.

`eai serve`, current state (`cli/src/main.c`, `common/src/eipc_listener.c`):

```mermaid
sequenceDiagram
  participant N as eNI (client)
  participant L as eipc_listener
  participant CLI as eai serve
  participant AG as agent loop
  CLI->>L: init, start(127.0.0.1:port, key)
  N->>L: connect
  L-->>CLI: accept
  loop until receive fails
    N->>L: intent message (JSON)
    L-->>CLI: intent and confidence
    CLI->>AG: run goal built from intent
    CLI->>L: send_ack
    L-->>N: ack
  end
  CLI->>L: close
```

Tensor dispatch, current state (`accel/src/accel.c`, `accel/src/backend_cpu.c`):

```mermaid
sequenceDiagram
  participant C as caller
  participant D as eai_accel_dispatch
  participant B as non-CPU backend
  participant CPU as CPU backend
  C->>D: graph
  D->>D: find CPU backend, else EAI_ERR_DELEGATE
  loop each op
    D->>B: can_handle(op)
    B-->>D: yes or no (no execution)
  end
  D->>CPU: execute(whole graph)
  CPU-->>D: EAI_OK or EAI_ERR_UNSUPPORTED or EAI_ERR_INVALID
  D-->>C: status
```

BCI pipeline step (`bci/src/pipeline.c`): `eai_bci_pipeline_step` reads a batch of samples from the device, preprocesses each sample, pushes it into the signal ring, decodes the buffered window to an intent and calls the output sink; `eai_bci_poll` (`bci/src/api.c`) drives the same step through the C API.

## Build, test and release flow

Workflow files at `f90c374` (`.github/workflows/`). The organisation allows `ci.yml`, `pr-policy.yml`, `codeql.yml`, `scorecard.yml`, `scheduled.yml`, `release.yml` and `docs.yml`; the "Allowlisted" column applies that list.

| Workflow | Trigger | Jobs | Allowlisted |
| --- | --- | --- | --- |
| `ci.yml` | push to master and `v*` tags; pull requests to master | `test-c` (CTest with `--no-tests=error`, plus an `EAI_BCI_OPENBCI=ON` build and BCI tests), `build-eipc` (eIPC at a pinned commit), `test-python` (pytest and Codecov upload), `build-arm` (Cortex-M4 cross build, needs `test-c` and `test-python`), `release` (source tarball on `v*` tags, needs `test-c`, `test-python` and `build-arm`) | Yes |
| `codeql.yml` | push and pull request to main, master, develop; weekly schedule | `analyze` (CodeQL init, build, analyze steps) | Yes |
| `scorecard.yml` | weekly schedule, push to main or master, dispatch | `analysis` (OSSF Scorecard and SARIF upload) | Yes |
| `release.yml` | `v*.*.*` tags | `validate` (build and CTest), `linux-build` (four architectures), `macos-build` (x86_64, arm64), `windows-build`, `android-build` (two ABIs), `release` (checksums, CycloneDX and SPDX SBOMs, cosign keyless signatures, optional GPG, GitHub release) | Yes |
| `nightly.yml` | daily schedule, dispatch | `native-build`, `profile-builds`, `sanitizers`, `report` | No |
| `weekly.yml` | weekly schedule, dispatch | `full-build`, `profile-builds`, `valgrind`, `report` | No |
| `cross-platform-hal.yml` | dispatch; push and pull request on paths `platform/**`, `accel/**` and others | `hal-native`, `hal-qemu-arm64`, `hal-android`, `hal-android-ftl`, `hal-docker` (uses `ci/docker/`), `hal-container`, `hal-mcu`, `hal-gate` | No |
| `qemu-test.yml` | daily schedule, dispatch | `simulate`, `cross-platform-verify`, `sanity-gate` (EoSim 3.0.2) | No |
| `simulation-test.yml` | daily schedule, dispatch | `simulate`, `cross-platform`, `sanity-gate` (EoSim 3.0.2) | No |
| `eosim-sanity.yml` | daily schedule, dispatch | `install-validate`, `nested-simulation`, `nested-guest-install`, `windows-sanity`, `macos-sanity`, `sanity-gate` | No |
| `book-build.yml` | push and pull request on `docs/book/**`, `v*` tags, release, dispatch | `validate`, `build-pdf`, `attach-to-release`, `dev-release`, `summary` | No |
| `video-build.yml` | push on `promo/**`, published release | `render-video` | No |
| `deploy-pages.yml` | push on `docs/site/**`, dispatch | `deploy` | No |
| `sync-release-branch.yml` | version tags | `sync` | No |
| `auto-assign.yml` | pull request opened | `assign` | No |
| `linked-issue.yml` | pull request events | `policy` (calls the `.github` linked-issue policy at a pinned commit) | No |

```mermaid
flowchart LR
  PR["pull request or push"] --> CI["ci.yml"]
  CI --> TC["test-c: CTest"]
  CI --> TP["test-python: pytest"]
  CI --> EB["build-eipc"]
  TC --> ARM["build-arm: Cortex-M4"]
  TP --> ARM
  TAG["tag v*"] --> CIREL["ci.yml release: source tarball"]
  TAG --> REL["release.yml: validate, builds, SBOM, cosign, GitHub release"]
  ARM --> CIREL
  SCHED["schedule"] --> NON["nightly, weekly, qemu-test, simulation-test, eosim-sanity (not allowlisted)"]
```

Two workflows react to a version tag and both publish a GitHub release (`ci.yml` job `release` and `release.yml` job `release`).

## Place in the build DAG, update loop and qualification lanes

| Ecosystem diagram | Node | eAI part | Status |
| --- | --- | --- | --- |
| `diagrams/05-build-dag.mmd` | ENV "Pinned host, tools and SDK" | Toolchain inputs | Partial: compilers come from distribution packages and runner images; only eIPC is pinned by commit |
| `diagrams/05-build-dag.mmd` | FW "Firmware native build" | Static libraries for Cortex-M (`ci.yml` job `build-arm`) | Partial: Cortex-M4 only; no board or HSI binding |
| `diagrams/05-build-dag.mmd` | OS "Linux image, optional profile" | Host libraries and CLI (`ci.yml`, `release.yml`) | Partial: not part of any image |
| `diagrams/05-build-dag.mmd` | ML "Model build, optional" | Model bundles (EC11) | Not implemented: no model build adapter; `tools/convert` parses only |
| `diagrams/05-build-dag.mmd` | VERIFY, REL, APPROVE | Test suites, release candidate, independent signature | Partial: CTest and pytest; release and signing in one workflow (EI27) |
| `diagrams/07-update-feedback.mmd` | TEST "Build, affected tests and evidence in allowlisted workflows" | `ci.yml` | Partial: twelve workflows are outside the allowlist |
| `diagrams/07-update-feedback.mmd` | STAGE, COMP, TRIAL, COMMIT, REC | Model and weight updates (V1020) | Not implemented in eAI; update helpers move to eFirmware |
| `diagrams/08-qualification-lanes.mmd` | E0 "G0: inventory, contracts, ownership, security track EI15, claims EI16" | Claims cleanup, owners | Partial: EI16, EI33, EI35 open |
| `diagrams/08-qualification-lanes.mmd` | G5 "G5: real AI, AI profile only" | Model admission evidence lane (`ci.yml:admission-negative`, proposed) | Not implemented |
| `diagrams/08-qualification-lanes.mmd` | X "X1-X4: native, epu, eFPGA research" | Accelerator research (EI13, EB:B17) | Not implemented |

```mermaid
flowchart LR
  ENV["ENV: runner images and apt toolchains"] --> FW["FW: Cortex-M4 static libraries (build-arm)"]
  ENV --> OS["OS: host libraries and eai CLI (test-c, release.yml)"]
  ENV -.-> ML["ML: model build (not implemented)"]
  FW --> VER["VERIFY: CTest, pytest"]
  OS --> VER
  ML -.-> VER
  VER --> RC["REL: release.yml checksums, SBOM, cosign"]
  RC -.-> AP["APPROVE: independent signer (not present)"]
  VER -.-> G5["G5 lane: admission-negative (proposed)"]
```

## Place in the end-to-end flow

| Stage | eAI part | Source |
| --- | --- | --- |
| 4 Native build (EP4) | Libraries build; optional model bundles (EC11) through ebuild adapters are not implemented; unbuilt backends return stub success (EI20) | `end-to-end-flow.md` stage 4 |
| 5 Verification (EP5) | Host tests in `ci.yml`; no simulation or hardware evidence for eAI (the EoSim workflows do not build eAI) | `.github/workflows/qemu-test.yml`, `simulation-test.yml`, `eosim-sanity.yml` |
| 6 Composition | eai-edge recipe pins eAI (EC08, OD-2) | `end-to-end-flow.md` stage 6 |
| 7 Release (EP6) | `release.yml` and `ci.yml` releases; no independent signer | `.github/workflows/release.yml` |
| 9 Deploy | Optional inference workers (`eos-aid`), not started (EI20) | `architecture.md` §5.1 |
| 10 Operate | Optional bounded inference in Z3 that only proposes; G5 for the AI profile (EI20, EI09) | `end-to-end-flow.md` stage 10 |
| 11 Update and recovery | Model and weight update continuity (V1020) with eFirmware | Register V1020 |
| 12 Feedback and change | False compliance documents corrected or removed (EAI-01, EI16) | `end-to-end-flow.md` stage 12 |

## Current state

- `ci.yml` run 49364815165 on `f90c374` concluded "success" (`gh run list --workflow ci.yml --branch master`, read 2026-12-15).
- `release.yml` runs for tags v1.3.0, v1.3.1, v1.4.0, v1.5.0 and v1.9.0 concluded "failure" (`gh run list --workflow release.yml`). GitHub releases exist for those tags and others, including titles "v1.0.0 - Production Release" and "eAI v1.4.0 — Production Ready" (`gh release list`).
- Version sources disagree (see [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md#current-state)); [SECURITY.md](../../SECURITY.md) lists 0.1.x as supported; tags run up to `v3.0.1` and `v1.9.0`.
- `ci.yml` calls neither the organisation workflow guard nor the approval gate.
- The `ci/` scripts are not called by any workflow; `tests/test_emulation_simulation.c` and `tests/test_performance_benchmarks.c` are built by none.

## Target state (v10.2.1)

- All lanes live in the allowlisted files under the `.github` reusable workflow guard and approval gate (EI18; ADR-205 decision 8 for signing and evidence lanes); [eAI#197](https://github.com/embeddedos-org/eAI/issues/197) tracks the consolidation for this repository.
- G5 evidence lane: `ci.yml:admission-negative` (proposed in `architecture.md` §12.1) runs negative tests for missing, corrupt, unsigned and incompatible models and for stub results (EC11 negative-test column, EI20; ADR-207 verification row for eAI).
- Model bundles are built in the ML node of the build DAG through ebuild adapters with the exact native commands recorded (end-to-end stage 4; EB:B17 for research adapters).
- One release path publishes only from a green workflow, with a tag that equals the package version and a title on the organisation maturity scale (ADR-208, EI16, EI27).
- At run time, `eos-aid` starts the Z3 worker (flow F14) and receives typed observations (flow F15) (`architecture.md` §5.1).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| 12 workflow files are outside the allowlist, and `ci.yml` has no workflow guard or approval gate | `.github/workflows/` listing above | [eAI#197](https://github.com/embeddedos-org/eAI/issues/197) |
| No `admission-negative` job; no negative model tests in CI | `.github/workflows/ci.yml` | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| Release workflow runs failed on recent tags while releases were published, and two workflows publish releases on a tag | `gh run list --workflow release.yml`; `ci.yml` job `release`; `release.yml` job `release` | [eAI#202](https://github.com/embeddedos-org/eAI/issues/202), EI27 |
| GitHub release titles use "Production Release" and "Production Ready"; the CHANGELOG heading for 3.0.1 says "Production Release" | `gh release list`; [CHANGELOG.md](../../CHANGELOG.md) | EI16 ([.github#57](https://github.com/embeddedos-org/.github/issues/57)) |
| Version sources disagree and tag order is not monotonic in time | [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md#current-state); `git tag --list` | [eAI#203](https://github.com/embeddedos-org/eAI/issues/203) |
| No simulation or hardware evidence for eAI code: the EoSim and QEMU workflows do not build eAI | `qemu-test.yml`, `simulation-test.yml`, `eosim-sanity.yml` have no `cmake` step | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
| No model build in the ML node of the build DAG | `tools/convert/eai_convert.c`; no ebuild model adapter for eAI | EB:B17 ([ebuild#567](https://github.com/embeddedos-org/ebuild/issues/567)), EI21 |
