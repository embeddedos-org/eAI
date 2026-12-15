# eAI: security architecture

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This file describes assets, trust boundaries, identities and signing, controls that exist in the repository and controls the organisation design requires. It does not assess how well any control works.

## Assets

| Asset | Why it matters | Where it appears today |
| --- | --- | --- |
| Model files and manifests | Integrity and provenance of what runs; rights of weights | `common/include/eai/manifest.h`; loaders in `min/src/runtime.c`, `formats/`; catalogue metadata in `models/models.c` |
| Inference inputs and outputs | May carry user, sensor or operator data | `common/include/eai/runtime_contract.h` |
| Biosignal data (BCI) | Sensitive personal data; separately authorized intended use in the target design (eNI) | `bci/` |
| Adaptive preferences, training samples, adapters and checkpoints | Personal data and model changes | `common/src/adaptive.c`, `framework/src/adaptive.c`, runtime contract training operations |
| Shared keys and credentials supplied by the operator | eIPC session key for `eai serve`; cloud endpoint credential for the EAI-Min router | `cli/src/main.c`, `min/include/eai_min/router.h` |
| Field-connector access | Reads and writes to MQTT, OPC UA, Modbus and CAN peers | `framework/include/eai_fw/connector.h` |
| Release artifacts, checksums, SBOMs and signatures | Consumers' trust in published builds | `.github/workflows/release.yml` |
| CI secrets (optional) | Optional GPG signing and optional device-farm credentials | `.github/workflows/release.yml`; `docs/ci-secrets-setup.md` |

## Trust boundaries and zones

Current state: eAI is a set of static libraries, so it runs with the identity and privileges of whatever process links it. The boundaries visible in the code are the process edge, the loopback eIPC socket of `eai serve`, network peers of the connectors and the router, the filesystem (models, configuration, persisted state) and the BCI device link.

```mermaid
flowchart LR
  subgraph HOST["caller process (eAI linked in)"]
    LIB["eAI libraries"]
  end
  ENI["eNI client"] -->|"eIPC over loopback, shared key"| LIB
  FS["filesystem: models, config, state"] -->|"read and write"| LIB
  LIB -->|"connector read and write"| FIELD["field peers: MQTT, OPC UA, Modbus, CAN"]
  LIB -->|"optional cloud route"| CLOUD["cloud endpoint"]
  BCIDEV["BCI device (serial)"] --> LIB
  subgraph Z5["Z5 engineering and CI"]
    GHA["GitHub Actions: ci.yml, release.yml, codeql.yml, scorecard.yml"]
  end
  GHA -->|"build, test, sign at release"| ART["release artifacts"]
```

Target zones (ADR-207; `architecture.md` §5.3), caption: target.

```mermaid
flowchart TB
  Z3["Z3 inference worker (eAI runtime, optional)"] -->|"typed observation or proposal only"| Z2["Z2 model admission and restricted local services"]
  Z2 -->|"authorized request"| Z1["Z1 eSec identity, policy, keys, audit"]
  Z1 -->|"allowed request"| Z0["Z0 device controller rechecks mode, bounds, epoch, deadline"]
  Z5T["Z5 engineering, CI, offline signing"] -->|"signed model bundle (EC11)"| Z2
  Z3 -.->|"no direct path"| HAL["HAL and actuators"]
```

| Zone | eAI role in the target design | Source |
| --- | --- | --- |
| Z3 | Inference workers with isolated identity, budget and allowed data and tools; can only propose | `architecture.md` §5.3; ADR-207 decision 2 |
| Z2 | Model admission and the optional `eos-aid` worker host (Z2/Z3) | `architecture.md` §5.1, §5.3 |
| Z1 | Not eAI: identity, policy, key use and audit belong to eSec | ADR-207 decision 3 |
| Z0 | Not eAI: no direct path from inference to a HAL or actuator; field writes move behind the actuator owner | ADR-207 decision 2 and 4; EI20 |
| Z5 | Builds, tests and signs eAI releases and model bundles | ADR-205 decision 8 |

## Identities, keys and signing

| Item | Current state | Evidence |
| --- | --- | --- |
| `eai serve` session | Requires an operator-supplied key for the eIPC server and binds to the loopback address | `cli/src/main.c`; `common/src/eipc_listener.c` |
| Model integrity metadata | Manifest carries a `sha256:` hash string; a signature status code `EAI_ERR_SIGNATURE` exists in the status enum | `common/include/eai/manifest.h`; `common/include/eai/types.h` |
| Release signing | `release.yml` signs release archives with cosign keyless signing (workflow `id-token: write`) and optionally with GPG; produces `SHA256SUMS.txt` and CycloneDX and SPDX SBOMs. The most recent tag runs of `release.yml` failed, so no signed release from this workflow is verified | `.github/workflows/release.yml`; `gh run list --workflow release.yml` |
| Identity authority | None in eAI; the design assigns identity to eSec | ADR-207 decision 3; `architecture.md` §5.4 |

## Supply-chain controls

| Control | Path |
| --- | --- |
| CodeQL analysis on push, pull request and schedule | `.github/workflows/codeql.yml` |
| OSSF Scorecard | `.github/workflows/scorecard.yml` |
| Release checksums, SBOMs and cosign signatures | `.github/workflows/release.yml` |
| eIPC dependency checked out at a pinned commit in CI | `.github/workflows/ci.yml` job `build-eipc` |
| Shared linked-issue policy workflow pinned by commit | `.github/workflows/linked-issue.yml` |
| Code owner review rule for all files | [CODEOWNERS](../../CODEOWNERS) |
| Licence metadata for all files | `.reuse/dep5`, [LICENSE](../../LICENSE) |
| Private vulnerability reporting policy | [SECURITY.md](../../SECURITY.md) ("Reporting a Vulnerability") |
| Secure engineering standard for contributors | [SECURITY-STANDARDS.md](../../SECURITY-STANDARDS.md) |

## Controls present today

These are code paths that implement a protective function. Their presence is recorded; their effectiveness is not assessed here.

| Control | Path |
| --- | --- |
| Permission context with grant and check functions for tools | `common/include/eai/security.h`, `common/src/security.c` |
| Manifest field, enum and count validation | `common/src/manifest.c` (`eai_manifest_validate`) |
| Policy engine and guardrails for the framework runtime | `framework/src/policy.c`, `framework/src/guardrails.c` |
| Network-security helpers | `framework/src/network_security.c` |
| Runtime SBOM and vendor-trust tracking library | `framework/src/supply_chain.c` |
| Bounded agent iterations | `min/src/agent.c` (`max_iterations`) |
| I/O timeouts on the Modbus connector | `framework/src/connector_modbus.c` |

`framework/src/secure_boot.c`, `min/src/security_lite.c`, `min/src/update.c` and `framework/src/update_manager.c` are not counted as controls in this document; secure boot moves to eBoot and update to eFirmware under EI20.

## Controls the design requires

Each is a design requirement phrased generically; none is a statement about a specific code path.

1. **Model admission (EC11, EI20, ADR-207 decision 4).** Every model load verifies digest and signature and rejects missing, corrupt or unsigned bundles; admission also checks rights, resource budget and real reference vectors, loads and tests in isolation, requires authorized activation and keeps a fallback (`architecture.md` §5.4).
2. **Explicit errors (ADR-208, EI20).** Unbuilt or unsupported backends return an error; no stub result is reported as success.
3. **Zone separation (ADR-207, `architecture.md` §5.3).** Inference runs as a Z3 component with separate identity, a tool allowlist, no ambient credentials, token, spend, time and device budgets, and boundary tests (Z3 admission, EI14). Names and containers alone are not isolation evidence.
4. **No direct actuation (ADR-207 decision 2).** No path from a model, agent, MCP tool, workflow or cloud service to a HAL or actuator; field-protocol writes move behind the actuator owner (EI20).
5. **Authenticated runtime events (EI09).** Unauthenticated, replayed or invalid requests and models are rejected; identity and authorization come from eSec.
6. **Weights are data (`architecture.md` §5.4).** Embedded weights are authenticated, versioned data, not privileged code; accelerator delegates call approved OS drivers and never map arbitrary registers.
7. **Signing separation (ADR-205 decisions 8 and 9).** Signing and evidence lanes run only in `release.yml`, `scheduled.yml` or `ci.yml` under the allowlist and approval gate; signing identities are not available to pull-request CI; no autonomous agent signs.
8. **Profile admission (EI15).** A component with open private P0 or P1 security findings cannot enter a profile until the findings are fixed or owner-accepted.
9. **Sensitive data ownership.** Biosignal data and its intended use are governed by eNI after the BCI move (EI20; `architecture.md` §2 eNI row); context retrieval inherits permissions (`architecture.md` §5.4).

Open security findings are tracked through private security advisories (backlog item EI15); this document does not describe them.

## Current state

- eAI is a library linked into its callers, so the caller's process is the trust boundary; there is no isolated inference worker.
- Supply-chain workflows (CodeQL, Scorecard, release signing and SBOMs) exist; whether CodeQL and Scorecard ran recently on the default branch is not verified by this document.
- Compliance wording appears in [SECURITY.md](../../SECURITY.md) ("Standards"), in `docs/compliance/` and in source header comments (for example `common/include/eai/types.h`); the public audit lists the `docs/compliance/` documents as EAI-01.

## Target state (v10.2.1)

- eAI provides the model admission component in Z2 and the tensor runtime for Z3 workers, with every requirement in "Controls the design requires" met and covered by negative tests (`ci.yml:admission-negative`, proposed).
- eAI holds no identity authority, no actuator path and no signing identity.
- Public security and compliance wording follows ADR-208 decision 6: scope and an independent process, or "not assessed" (EI16).

## Gaps

These are design-flow and claims gaps. None is a security finding.

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| The model admission component the design places in Z2 does not exist yet | `architecture.md` §1.2 L7 row ("eAI admission absent"); [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#component-table) | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| No isolated Z3 inference worker; eAI runs inside the caller's process | Module `CMakeLists.txt` files (`STATIC`); `architecture.md` §5.1 (`eos-aid` not started) | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| Compliance and standards wording without evidence in `docs/compliance/`, in [SECURITY.md](../../SECURITY.md) and in source header comments | `docs/compliance/ISO_25000_SQuaRE.md`, `docs/compliance/ISO_20243_OTTPS.md`, `docs/compliance/traceability_matrix.md`; [SECURITY.md](../../SECURITY.md); `common/include/eai/types.h` line 3 | EI16 ([.github#57](https://github.com/embeddedos-org/.github/issues/57)) |
| No ADR-207 reference record in the repository | No `decisions/` directory | [eAI#200](https://github.com/embeddedos-org/eAI/issues/200) |
