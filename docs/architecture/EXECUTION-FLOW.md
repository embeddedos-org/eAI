# eAI: execution flow

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Entry points

| Entry point | Where | Notes |
| --- | --- | --- |
| `eai version`, `help`, `status`, `tools`, `config` | `cli/src/main.c` | Informational commands |
| `eai profile <name>` | `cli/src/main.c` (`cmd_profile`) | Shows a built-in profile |
| `eai run [--profile P] [--config F]` | `cli/src/main.c` (`cmd_run`) | Profiles are applied first, then config files (CHANGELOG, Unreleased, `cli/run`); runs EAI-Min or EAI-Framework depending on the configured variant |
| `eai serve` (port and an operator-supplied eIPC session key) | `cli/src/main.c` | Only with `EAI_EIPC_ENABLED`; listens on the loopback address and feeds received intents to the agent |
| `eai bench`, `convert`, `profiler` | `cli/src/main.c`, `tools/` | Only with `EAI_BUILD_TOOLS` (and `EAI_BUILD_ACCEL`, `EAI_BUILD_FORMATS`) |
| Library calls | `common/include/eai/runtime_contract.h`, `common/include/eai/eai_api.h`, module headers | Primary use: eAI is linked into callers |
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
  CLI->>TR: eai_tool_registry_init, register built-ins
  CLI->>RT: eai_min_runtime_create(LLAMA_CPP)
  Note over RT: stub ops unless built with EAI_LLAMA_CPP
  CLI->>RT: eai_min_runtime_load(model path, manifest)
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
    N->>L: intent message
    L-->>CLI: intent and confidence
    CLI->>AG: run goal built from intent
    CLI->>L: send_ack
    L-->>N: ack
  end
  CLI->>L: close
```

## Build, test and release flow

Workflow files at `f90c374` (`.github/workflows/`). The organisation allows `ci.yml`, `pr-policy.yml`, `codeql.yml`, `scorecard.yml`, `scheduled.yml`, `release.yml` and `docs.yml`; the "Allowlisted" column applies that list.

| Workflow | Trigger | What it does | Allowlisted |
| --- | --- | --- | --- |
| `ci.yml` | push to master and `v*` tags; pull requests to master | `test-c` (CTest with `--no-tests=error`, plus an OpenBCI build), `build-eipc` (eIPC at a pinned commit), `test-python` (pytest and Codecov upload), `build-arm` (Cortex-M4 cross build, needs the two test jobs), `release` (source tarball on `v*` tags) | Yes |
| `codeql.yml` | push, pull request, schedule | CodeQL analysis | Yes |
| `scorecard.yml` | schedule, push, dispatch | OSSF Scorecard | Yes |
| `release.yml` | `v*.*.*` tags | Validate (build and CTest), Linux, macOS, Windows and Android builds, checksums, SBOMs, cosign keyless signatures, optional GPG signatures, GitHub release | Yes |
| `auto-assign.yml`, `book-build.yml`, `cross-platform-hal.yml`, `deploy-pages.yml`, `eosim-sanity.yml`, `linked-issue.yml`, `nightly.yml`, `qemu-test.yml`, `simulation-test.yml`, `sync-release-branch.yml`, `video-build.yml`, `weekly.yml` | various | Book, video and page builds, HAL matrix, EoSim and QEMU sanity runs, nightly and weekly regressions, policy and housekeeping | No (12 files) |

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
```

Two workflows react to a version tag and both publish a GitHub release (`ci.yml` job `release` and `release.yml` job `release`).

## Place in the end-to-end flow

| Stage | eAI part | Source |
| --- | --- | --- |
| 4 Native build (EP4) | Optional model bundles (EC11) built with native tools through ebuild adapters; current state: unbuilt backends return stub success (EI20) | `end-to-end-flow.md` stage 4 |
| 5 Verification (EP5) | Host tests in `ci.yml`; no simulation or hardware evidence for eAI (the EoSim workflows do not build eAI) | `.github/workflows/qemu-test.yml`, `simulation-test.yml`, `eosim-sanity.yml` |
| 6 Composition | eai-edge recipe pins eAI (EC08, OD-2) | `end-to-end-flow.md` stage 6 |
| 9 Deploy | Optional inference workers (`eos-aid`), not started (EI20) | `architecture.md` §5.1 |
| 10 Operate | Optional bounded inference in Z3 that only proposes; G5 for the AI profile (EI20, EI09) | `end-to-end-flow.md` stage 10 |
| 12 Feedback and change | False compliance documents corrected or removed (EAI-01, EI16) | `end-to-end-flow.md` stage 12 |

## Current state

- `ci.yml` run 49364815165 on `f90c374` concluded "success" (`gh run list --workflow ci.yml --branch master`, read 2026-12-15).
- `release.yml` runs for tags v1.3.0, v1.3.1, v1.4.0, v1.5.0 and v1.9.0 concluded "failure" (`gh run list --workflow release.yml`). GitHub releases exist for those tags and others, including titles "v1.0.0 - Production Release" and "eAI v1.4.0 — Production Ready" (`gh release list`).
- Version sources disagree: 0.2.0 in [CMakeLists.txt](../../CMakeLists.txt), [vcpkg.json](../../vcpkg.json), [conanfile.py](../../conanfile.py) and `bindings/python/setup.py`; 3.0.1 in `bindings/python/pyproject.toml`; 3.0.0 in [CITATION.cff](../../CITATION.cff); [SECURITY.md](../../SECURITY.md) lists 0.1.x as supported; tags run up to `v3.0.1` and `v1.9.0`.
- `ci.yml` calls neither the organisation workflow guard nor the approval gate.

## Target state (v10.2.1)

- All lanes live in the allowlisted files under the `.github` reusable workflow guard and approval gate (EI18; ADR-205 decision 8 for signing and evidence lanes); [eAI#197](https://github.com/embeddedos-org/eAI/issues/197) tracks the consolidation for this repository.
- G5 evidence lane: `ci.yml:admission-negative` (proposed in `architecture.md` §12.1) runs negative tests for missing, corrupt, unsigned and incompatible models and for stub results (EC11 negative test column, EI20).
- One release path publishes only from a green workflow, with a tag that equals the package version and a title on the organisation maturity scale (ADR-208, EI16).
- Model bundles are built through ebuild adapters with the exact native commands recorded (end-to-end stage 4; EB:B17 for research adapters).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| 12 workflow files are outside the allowlist, and `ci.yml` has no workflow guard or approval gate | `.github/workflows/` listing above | [eAI#197](https://github.com/embeddedos-org/eAI/issues/197) |
| No `admission-negative` job; no negative model tests in CI | `.github/workflows/ci.yml` | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| Release workflow runs failed on recent tags while releases were published, and two workflows publish releases on a tag | `gh run list --workflow release.yml`; `ci.yml` job `release`; `release.yml` job `release` | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
| GitHub release titles use "Production Release" and "Production Ready"; the CHANGELOG heading for 3.0.1 says "Production Release" | `gh release list`; [CHANGELOG.md](../../CHANGELOG.md) | EI16 ([.github#57](https://github.com/embeddedos-org/.github/issues/57)) |
| Version sources disagree (0.2.0, 3.0.0, 3.0.1, supported 0.1.x) and tag order is not monotonic in time | Files listed in "Current state"; `git tag --list` | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
| No simulation or hardware evidence for eAI code: the EoSim and QEMU workflows do not build eAI | `qemu-test.yml`, `simulation-test.yml`, `eosim-sanity.yml` have no `cmake` step | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
