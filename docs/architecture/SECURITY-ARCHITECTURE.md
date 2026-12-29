# eAI: security architecture

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This file describes assets, trust boundaries and zones, identities and signing, controls that exist in the repository and controls the organisation design requires. It does not assess how well any control works.

## Assets

| Asset | Why it matters | Where it appears today |
| --- | --- | --- |
| Model files and manifests | Integrity and provenance of what runs; rights of weights | `common/include/eai/manifest.h`; loaders in `min/src/runtime.c`, `formats/`; catalogue metadata in `models/models.c` |
| Inference inputs and outputs | May carry user, sensor or operator data | `common/include/eai/runtime_contract.h` |
| Biosignal data (BCI) | Sensitive personal data; separately authorized intended use in the target design (eNI) | `bci/` |
| Adaptive preferences, training samples, adapters and checkpoints | Personal data and model changes | `common/src/adaptive.c`, `framework/src/adaptive.c`, `framework/src/federated.c`, runtime contract training operations |
| Shared keys and credentials supplied by the operator | eIPC session key for `eai serve`; cloud endpoint credential for the router | eIPC listener (`common/include/eai/eipc_listener.h`); router configuration (`min/include/eai_min/router.h`) |
| Field-connector access | Reads and writes to MQTT, OPC UA, Modbus and CAN peers | `framework/include/eai_fw/connector.h` |
| Release artifacts, checksums, SBOMs and signatures | Consumers' trust in published builds | `.github/workflows/release.yml` |
| CI secrets (optional) | Optional GPG signing and optional device-farm credentials | `.github/workflows/release.yml`; `docs/ci-secrets-setup.md` |

## Trust boundaries and zones

Current state: eAI is a set of static libraries, so it runs with the identity and privileges of whatever process links it. The boundaries visible in the code are the process edge, the loopback eIPC socket of `eai serve`, network peers of the connectors and the router, the filesystem (models, configuration, persisted state) and the BCI device link. No zone of ADR-207 is implemented by eAI today.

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

Target zones (ADR-207; `architecture.md` §5.3; `diagrams/06-runtime.mmd`), caption: target.

```mermaid
flowchart TB
  Z3["Z3 eAI model worker (optional)"] -->|"flow F15: typed observation only"| Z2["Z2 eos-aid, eventd, model admission"]
  Z2 -->|"flow F14: admitted model, buffer, deadline"| Z3
  Z0C["Z0 capture"] -->|"flow F04: granted read handle"| Z3
  Z2 -->|"authorized request"| Z1["Z1 eSec identity, policy, keys, audit"]
  Z1 -->|"scoped decision"| Z0["Z0 device controller rechecks mode, bounds, epoch, deadline"]
  Z5T["Z5 CI, independent signer"] -->|"signed model bundle (EC11)"| Z2
  Z3 -.->|"flow F28 denied"| HAL["Z0 output or driver"]
  Z3 -.->|"flow F33 denied unless provider contract"| NET["arbitrary network or device node"]
  Z3 -.->|"flow F30 denied"| Z4["Z4 activation or slot write"]
```

| Zone | eAI role in the target design | Flow rows | Source |
| --- | --- | --- | --- |
| Z3 | Model workers (and media parsers for perception) with isolated identity, budget and allowed data and tools; can only propose | flow F04 (in), flow F14 (in), flow F15 (out), flow F16 | `architecture.md` §5.3; ADR-207 decision 2; flow matrix |
| Z2 | Model admission and the `eos-aid` manager (Z2/Z3) | flow F14 (out), flow F15 (in), flow F17 (admission records to auditd) | `architecture.md` §5.1, §5.3 |
| Z1 | Not eAI: identity, policy, key use and audit belong to eSec | flow F17 (eAI as a producer only) | ADR-207 decision 3 |
| Z0 | Not eAI: no direct path from inference to a HAL or actuator; field writes move behind the actuator owner | flow F04 source only | ADR-207 decisions 2 and 4; EI20 |
| Z4 | Not eAI: model and weight activation runs through the maintenance updater (V1020 with eFirmware) | flow F19, flow F20 carry bundles | Flow matrix; register V1020 |
| Z5 | Builds, tests and signs eAI releases and model bundles; signer independent of CI | flow F24, flow F25 | ADR-205 decision 8 |
| Z6 | Not eAI | none | — |

## Forbidden flows eAI must deny

Required controls from the flow matrix (rows flow F28 to flow F34, "DENY") and ADR-207 decision 2. Each is a design requirement for the eAI worker, admission component and release lane; none is a statement about a specific code path. The decomposition column names the backlog item that removes the corresponding responsibility from eAI.

| Flow | Must deny | Negative acceptance (flow matrix) | Applies to eAI as | Decomposition or owner |
| --- | --- | --- | --- | --- |
| flow F28 | Z3 any to Z0 output or driver | Direct access negative test | Model worker and any eAI code running in Z3 | Field writes behind the actuator owner, BCI outputs to eNI (EI20); HAL ownership to eos (ADR-206) |
| flow F29 | Z3 any to Z1 key export or audit delete | No raw keys or audit deletion | Model worker; admission component holds no key authority | eSec (ADR-207 decision 3) |
| flow F30 | Z2 ordinary or Z3 any to Z4 activation or slot write | No maintenance access without separate role | Model worker and admission component; model activation only through the updater | Update helpers to eFirmware (EI20) |
| flow F31 | Z5 coding agent or CI identity to Z5 production signing key | Attempt to self-sign or self-approve rejected | eAI CI and release workflows; coding agents under `.ai/` and [AGENTS.md](../../AGENTS.md) | EI27, EB:B13, OD-11; ADR-205 decisions 8 and 9 |
| flow F32 | Z6 cloud or fleet to Z0 actuator | Remote command bypass fails | Cloud routing results and tools never reach an actuator | V1018 provider routing; eFlow and eSec decide requests (ADR-207 decision 2) |
| flow F33 | Z3 model worker to arbitrary network or device node, unless a separate provider or accelerator contract | Sandbox negative test | Model worker; accelerator access only through an approved driver contract; cloud provider access only through a V1018 contract | V1016, L08; V1018 |
| flow F34 | MQTT any topic to Z0 raw actuation | Broker ACK or retained command is not permission | MQTT inputs reaching eAI (connector subscriptions, `mqtt.publish` tool) | Field connectors behind the actuator owner (EI20) |

## Identities, keys and signing

| Item | Current state | Evidence |
| --- | --- | --- |
| `eai serve` session | Uses a shared session key supplied by the operator and binds to the loopback address | `common/src/eipc_listener.c` |
| Model integrity metadata | Manifest carries a `sha256:` hash string; a signature status code `EAI_ERR_SIGNATURE` exists in the status enum | `common/include/eai/manifest.h`; `common/include/eai/types.h` |
| Release signing | `release.yml` signs release archives with cosign keyless signing (workflow `id-token: write`) and optionally with GPG; produces `SHA256SUMS.txt` and CycloneDX and SPDX SBOMs. The most recent tag runs of `release.yml` failed, so no signed release from this workflow is verified | `.github/workflows/release.yml`; `gh run list --workflow release.yml` |
| Identity authority | None in eAI; the design assigns identity to eSec | ADR-207 decisions 3 and 8; `architecture.md` §5.4 |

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
| Permission context library (grant and check functions) | `common/include/eai/security.h`, `common/src/security.c` |
| Manifest field, enum and count validation | `common/src/manifest.c` (`eai_manifest_validate`) |
| Policy engine and guardrails (input and output checks, autonomy level, rate limit, kill switch) for the framework runtime | `framework/src/policy.c`, `framework/src/guardrails.c` |
| Input sanitising and injection-pattern list for EAI-Min | `min/src/security_lite.c` (`eai_min_sec_sanitize_input`, `eai_min_sec_add_injection_pattern`) |
| Network-security helpers (certificate store, pinning, revocation, key rotation) | `framework/src/network_security.c` |
| Runtime SBOM and vendor-trust tracking library | `framework/src/supply_chain.c` |
| Bounded agent iterations | `min/src/agent.c` (`max_iterations`) |
| Power-state gate on inference | `min/src/power.c` (`eai_min_power_should_infer`) |
| I/O timeouts on the Modbus connector | `framework/src/connector_modbus.c` |

`framework/src/secure_boot.c`, `min/src/update.c` and `framework/src/update_manager.c` are not counted as controls in this document; secure boot moves to eBoot and update to eFirmware under EI20.

## Controls the design requires

Each is a design requirement phrased generically; none is a statement about a specific code path.

1. **Model admission (EC11, EI20, ADR-207 decision 4; register V1015, J02, J12).** Every model load verifies digest and signature and rejects missing, corrupt or unsigned bundles; admission also checks rights, resource budget and real reference vectors, loads and tests in isolation, requires authorized activation and keeps a fallback (`architecture.md` §5.4).
2. **Explicit errors (ADR-208, EI20, EI28).** Unbuilt or unsupported backends return an error; no stub result is reported as success.
3. **Zone separation (ADR-207, `architecture.md` §5.3).** Inference runs as a Z3 component with separate identity, a tool allowlist, no ambient credentials, token, spend, time and device budgets, and boundary tests (Z3 admission, EI14). Names and containers alone are not isolation evidence (ADR-207 decision 10).
4. **Deny the forbidden flows** in the table above, each with its negative test (flow matrix flow F28 to flow F34).
5. **Authenticated runtime events (EI09).** Unauthenticated, replayed or invalid requests and models are rejected; identity and authorization come from eSec.
6. **Weights are data (`architecture.md` §5.4).** Embedded weights are authenticated, versioned data, not privileged code; accelerator delegates call approved OS drivers and never map arbitrary registers (L08, V1016).
7. **Signing separation (ADR-205 decisions 8 and 9; flow F24, flow F25).** Signing and evidence lanes run only in `release.yml`, `scheduled.yml` or `ci.yml` under the allowlist and approval gate; signing identities are not available to pull-request CI; no autonomous agent signs.
8. **Profile admission (EI15, ADR-207 decision 9).** A component with open private P0 or P1 security findings cannot enter a profile until the findings are fixed or owner-accepted.
9. **Sensitive data ownership.** Biosignal data and its intended use are governed by eNI after the BCI move (EI20; `architecture.md` §2 eNI row); context retrieval inherits permissions (`architecture.md` §5.4; flow F12).

Open security findings are tracked through private security advisories (backlog item EI15); this document does not describe them.

## Current state

- eAI is a library linked into its callers, so the caller's process is the trust boundary; there is no isolated inference worker and no zone boundary of ADR-207 is enforced by eAI.
- Supply-chain workflows (CodeQL, Scorecard, release signing and SBOMs) exist; whether CodeQL and Scorecard ran recently on the default branch is not verified by this document.
- Compliance wording appears in [SECURITY.md](../../SECURITY.md) ("Standards"), in `docs/compliance/` and in source header comments (for example `common/include/eai/types.h`); the public audit lists the `docs/compliance/` documents as EAI-01.

## Target state (v10.2.1)

- eAI provides the model admission component in Z2 and the tensor runtime for Z3 workers, with every requirement in "Controls the design requires" met and covered by negative tests (`ci.yml:admission-negative`, proposed).
- eAI holds no identity authority, no actuator path, no maintenance activation path and no signing identity.
- Public security and compliance wording follows ADR-208 decision 6: scope and an independent process, or "not assessed" (EI16).

## Gaps

These are design-flow and claims gaps. None is a security finding.

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| The model admission component the design places in Z2 does not exist yet | `architecture.md` §1.2 L7 row ("eAI admission absent"); [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#component-table) | EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| No isolated Z3 inference worker, so none of the flow-matrix rows for eAI (flow F04, flow F14, flow F15) and none of the deny rows (flow F28 to flow F34) has an enforcement point in eAI; no backlog acceptance criterion names the worker or its negative tests | Module `CMakeLists.txt` files (`STATIC`); `architecture.md` §5.1 (`eos-aid` not started); EI20 acceptance criteria | tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) (design package); worker existence under EI20 ([eAI#199](https://github.com/embeddedos-org/eAI/issues/199)) |
| Compliance and standards wording without evidence in `docs/compliance/`, in [SECURITY.md](../../SECURITY.md) and in source header comments | `docs/compliance/ISO_25000_SQuaRE.md`, `docs/compliance/ISO_20243_OTTPS.md`, `docs/compliance/traceability_matrix.md`; [SECURITY.md](../../SECURITY.md); `common/include/eai/types.h` line 3 | EI16 ([.github#57](https://github.com/embeddedos-org/.github/issues/57)) |
| `docs/track1/runtime-api.md` places the inference service in the secure partition, which conflicts with the Z3 placement of ADR-207 | `docs/track1/runtime-api.md` §3; ADR-207 decision 2; `architecture.md` §5.3 | tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
| No ADR-207 reference record in the repository | No `decisions/` directory | [eAI#200](https://github.com/embeddedos-org/eAI/issues/200) |
