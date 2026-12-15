# eAI: architecture document set

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

This directory holds the architecture of eAI in the eight-file layout of the organisation [architecture template](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/architecture-template.md). The [adoption map](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/adoption-map.md) assigns eAI the **full set**. The adoption map names no section of `architecture.md` as a seed for eAI, so every file is written from the repository's own code at commit `f90c374`, and the target state is taken from the eAI rows of the organisation ownership table (`architecture.md` §2), the stable runtime layers (§1.2), the minimal deployment table (§5.1), the model, context, media and agent lifecycle (§5.4), ADR-207, ADR-208, the contract index and the backlog.

In one sentence: eAI is a C11 CMake project (`EAI`, version 0.2.0 in [CMakeLists.txt](../../CMakeLists.txt)) that builds a set of static libraries (common contracts, platform adapters, the EAI-Min and EAI-Framework runtimes, a BCI module, a model catalogue, a tensor and accelerator module and model-format parsers) plus an `eai` command-line tool ([README.md](../../README.md), "What it does").

## Role in the ecosystem

| Item | Value | Source |
| --- | --- | --- |
| Adoption-map role | Tensor and model admission (L7) | adoption map, eAI row |
| Runtime layer | L7 Intelligence: "eAI tensor and model admission, eLLM text generation, delegates, local inference, perception" | `architecture.md` §1.2 |
| Product family | EoS Intelligence (task inference, model lifecycle, governed context, agents), with eLLM, eDB, eFlow, eVera and eNI | `architecture.md` §1.1 |
| Authoritative responsibility (target) | Model bundle semantics and admission, tensor runtime and delegates, optional model build and evaluation adapters | `architecture.md` §2 |
| Explicitly not owned (target) | General toolchain graph, direct actuator access | `architecture.md` §2 |
| Trust zone of the optional inference workers (`eos-aid`) | Z2/Z3 (not started) | `architecture.md` §5.1, ADR-207 |
| End-to-end stages that name eAI | 4 Native build (optional model bundles, EC11), 9 Deploy, 10 Operate (optional inference; decomposition under EI20), 12 Feedback and change (false compliance documents, EAI-01) | [end-to-end flow](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/end-to-end-flow.md) |
| Gates | G3 and G5 (EI09, EI20); G5 intelligence applies to the AI profile only; G9 (EI26); X1 and X2 (EB:B17); X1 to X4 (EI13); G0 (EI16) | backlog, `architecture.md` §12.1 |
| EnviroSense increment | ES06 gateway and optional smart monitor, AI profile only (EI20) | `end-to-end-flow.md`, EnviroSense walk-through |

## Audited maturity

**Experimental** (Phase 1 audit, 2026-12-15, as printed in the adoption map). The repository README also labels eAI "experimental" and states that several parts are stubs or partial implementations ([README.md](../../README.md), "Status"). This set makes no claim beyond that level.

## Document index

| File | Content |
| --- | --- |
| [SYSTEM-OVERVIEW.md](SYSTEM-OVERVIEW.md) | Purpose, scope, context diagram, build targets, current and target state |
| [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md) | Libraries and their responsibilities, public interfaces, extension points, the EI20 decomposition map |
| [DATA-FLOW.md](DATA-FLOW.md) | Model manifest, model files, inference input and output, BCI intents, persistence, EC11 and EC19 mapping, evidence records |
| [DEPENDENCY-GRAPH.md](DEPENDENCY-GRAPH.md) | Toolchain and CI pins, optional dependencies, organisation repositories consumed and consuming, licence notes |
| [EXECUTION-FLOW.md](EXECUTION-FLOW.md) | CLI entry points, runtime and agent sequences, CI and release flow, end-to-end stages |
| [ERROR-HANDLING.md](ERROR-HANDLING.md) | `eai_status_t` codes, timeouts and retries, pass, fail and not-run rules (ADR-208), logging |
| [SECURITY-ARCHITECTURE.md](SECURITY-ARCHITECTURE.md) | Assets, trust boundaries, identities and signing, controls present and controls required |

```mermaid
flowchart LR
  R["README (this file)"] --> SO["SYSTEM-OVERVIEW"]
  R --> CD["COMPONENT-DESIGN"]
  R --> DF["DATA-FLOW"]
  R --> DG["DEPENDENCY-GRAPH"]
  R --> EF["EXECUTION-FLOW"]
  R --> EH["ERROR-HANDLING"]
  R --> SA["SECURITY-ARCHITECTURE"]
  SO --> CD
  CD --> DF
  CD --> EF
  EF --> EH
  DF --> SA
```

## Organisation ADRs

The adoption map lists eAI as a reference (ref) repository for ADR-207 and ADR-208. Both ADRs are Proposed in the organisation register.

| ADR | Relation | Consequence for eAI | Status in this repository |
| --- | --- | --- | --- |
| [ADR-207](https://github.com/embeddedos-org/.github/blob/master/decisions/ADR-207-runtime-domains-trust-zones-and-local-control-authority.md) runtime domains, trust zones and local control authority | ref | eAI keeps model admission and the tensor runtime; field writes, agent, secure-boot, update, BCI and LLM-catalogue code move to their owners (decision 4); no direct path from inference to a HAL or actuator (decision 2) | Not recorded. `decisions/RATIFY-ADR-207.md` does not exist at this commit; the repository has no `decisions/` directory |
| [ADR-208](https://github.com/embeddedos-org/.github/blob/master/decisions/ADR-208-typed-evidence-per-target-operation-and-artifact.md) typed evidence per target, operation and artifact | ref | A stub or a timeout is never a pass; claims follow evidence; required jobs are real | Not recorded. `decisions/RATIFY-ADR-208.md` does not exist at this commit |
| [ADR-205](https://github.com/embeddedos-org/.github/blob/master/decisions/ADR-205-separate-draft-evidence-generation-signing-and-field-authority.md) separate drafting, evidence, generation, signing and field authority | Cited | Signing and evidence lanes run only in allowlisted workflow files | No record required by the adoption map |

Adding both reference records is a step of the [adoption issue](https://github.com/embeddedos-org/eAI/issues/200).

## Contracts produced and consumed

From the [contract index](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/contracts/contract-index.csv).

| Contract | eAI role | Current schema reference | Current state in this repository |
| --- | --- | --- | --- |
| EC11 Model bundle and task | Producer (with eLLM) and consumer ("eAI runtime"); authority eAI/eLLM plus eSec | eAI `manifest.h`; baseline `model-bundle-draft.json` | `eai_model_manifest_t` in `common/include/eai/manifest.h`, loaded and validated by `common/src/manifest.c`. Several fields of the baseline draft are absent; see [DATA-FLOW.md](DATA-FLOW.md#gaps) |
| EC19 Media buffer | Consumer ("eAI perception") | baseline `media-buffer-draft.json` (draft) | No media-buffer interface in the code at this commit; see [DATA-FLOW.md](DATA-FLOW.md#gaps) |
| EC08 Stack lock and coherent release | Pinned component of the eai-edge recipe (eNI, eIPC, eAI) | embeddedos-stack `manifests/eai-edge.yml` | Pin authority v0.1.0 versus v3.0.0 is open decision OD-2; both tags exist in this repository |
| EC17 Status/error | Producer (every runtime component) | none | `eai_status_t` in `common/include/eai/types.h`; not namespaced; see [ERROR-HANDLING.md](ERROR-HANDLING.md#gaps) |
| EC14 Agent and context | Not a producer or consumer in the index; EI20 moves eAI agent code to eFlow | none | Agent loop in `min/src/agent.c`; see [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md#gaps) |

## Backlog items owned

| Item | Title | eAI role | GitHub issue |
| --- | --- | --- | --- |
| EI20 | eAI model admission and decomposition | Primary owner | [embeddedos-org/eAI#199](https://github.com/embeddedos-org/eAI/issues/199) |
| EI09 | Authenticated runtime events, model admission, context | Co-owner | [embeddedos-org/eSec#21](https://github.com/embeddedos-org/eSec/issues/21) |
| EI16 | Claims and evidence cleanup | Co-owner | [embeddedos-org/.github#57](https://github.com/embeddedos-org/.github/issues/57) |
| EB:B17 | Silicon and model compilation adapters | Co-owner | [embeddedos-org/ebuild#567](https://github.com/embeddedos-org/ebuild/issues/567) |
| EI13 | Silicon and accelerator research interface | Co-owner | [embeddedos-org/epu#3](https://github.com/embeddedos-org/epu/issues/3) |
| EI26 | Media-buffer contract | Co-owner | [embeddedos-org/eos#639](https://github.com/embeddedos-org/eos/issues/639) |

Related, not owned: EI15 (G0 security track via private advisories, [embeddedos-org/.github#56](https://github.com/embeddedos-org/.github/issues/56)) and EI21 (component boundary migrations; it moves ebuild `model`/`quantize` and eOffice AI providers towards eAI).

## Repository-local ADRs

None. The repository has no `decisions/` or `docs/adr/` directory at this commit. Design notes that read like decisions live in `docs/track1/` (for example `docs/track1/runtime-api.md`, status "Design sketch") and `docs/bci/intent-decoder-contract.md` (status "Contract specification (docs only)"); neither is an ADR.

## Organisation design

- Package: [docs/ecosystem](https://github.com/embeddedos-org/.github/tree/master/docs/ecosystem)
- End-to-end flow: [end-to-end-flow.md](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/end-to-end-flow.md)
- Adoption issue: [embeddedos-org/eAI#200](https://github.com/embeddedos-org/eAI/issues/200)
- Backlog issues: [EI20 eAI#199](https://github.com/embeddedos-org/eAI/issues/199), [EI09 eSec#21](https://github.com/embeddedos-org/eSec/issues/21), [EI16 .github#57](https://github.com/embeddedos-org/.github/issues/57), [EB:B17 ebuild#567](https://github.com/embeddedos-org/ebuild/issues/567), [EI13 epu#3](https://github.com/embeddedos-org/epu/issues/3), [EI26 eos#639](https://github.com/embeddedos-org/eos/issues/639)

## How to keep the set current

1. When a pull request changes a library boundary, a public header, a CMake option, a workflow file or a profile, update the matching file here in the same pull request and refresh "Last verified against".
2. Every current-state statement cites a path that exists at the recorded commit; re-check paths with `ls` or `rg` before changing the commit SHA.
3. When an EI20 move lands (agent, field protocol, secure boot, update, BCI, LLM catalogue), move the component from "current" to "moved" in [COMPONENT-DESIGN.md](COMPONENT-DESIGN.md) and link the receiving repository.
4. Do not add compliance, certification, maturity or release wording without the evidence ADR-208 requires.
5. Security findings never go into these files (EI15).

## Gap tracking

The gaps in this set that no existing backlog item covered are tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) (one checklist; P1 gaps have their own linked issues). Organisation-level gaps found in the same pass became backlog items EI27 to EI35 in the [ecosystem backlog](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/backlog/ecosystem-backlog.yaml).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No ADR directory and no reference records for ADR-207 and ADR-208 | No `decisions/` or `docs/adr/` directory at `f90c374` (checked with `ls`) | [eAI#200](https://github.com/embeddedos-org/eAI/issues/200) |
| Gaps in the other seven files | See the Gaps section of each file | Per row |
