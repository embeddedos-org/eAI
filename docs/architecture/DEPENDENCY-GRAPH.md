# eAI: dependency graph

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Build and runtime dependencies

The default build needs only CMake and a C11 compiler ([README.md](../../README.md), "Build"). Everything else is optional or CI-only.

| Dependency | Kind | Version and where it is pinned | Used by |
| --- | --- | --- | --- |
| CMake | Build | Minimum 3.16 in [CMakeLists.txt](../../CMakeLists.txt); CI installs the Ubuntu 22.04 package without a version pin (`.github/workflows/ci.yml`) | All |
| C11 compiler | Build | `CMAKE_C_STANDARD 11` in [CMakeLists.txt](../../CMakeLists.txt); CI uses `gcc-12` on `ubuntu-22.04` (`ci.yml` jobs `test-c`, `build-eipc`) | All |
| Objective-C compiler | Build (Apple only) | `enable_language(OBJC)` in [CMakeLists.txt](../../CMakeLists.txt) | `accel/src/backend_coreml.m` when `EAI_ACCEL_COREML=ON` |
| C math library, pthread, `ws2_32`, `ntdll` | System | Platform default; linked in `common/`, `platform/`, `min/`, `framework/`, `accel/` and `bci/` `CMakeLists.txt` | Host builds |
| `arm-none-eabi` GCC | Cross toolchain | Ubuntu package without a version pin (`ci.yml` job `build-arm`); toolchain file `cmake/toolchains/toolchain-arm-cortex-m4.cmake` | Cortex-M builds |
| eIPC C SDK (`eipc_c`) | Optional build and runtime (`EAI_EIPC_ENABLED=ON`) | Not pinned in CMake: `add_subdirectory(../eipc/sdk/c)` in [CMakeLists.txt](../../CMakeLists.txt). CI pins eIPC commit `70748b25ec05440cfa7a8ad886930478b02ad125` (`ci.yml` job `build-eipc`) | `common/src/eipc_listener.c`, `bci/src/bci_eipc.c`, `eai serve` |
| llama.cpp (`llama`) | Optional build and runtime (`EAI_LLAMA_CPP=ON`) | Not pinned: `find_package(llama QUIET)` in `min/CMakeLists.txt`; a missing package produces a CMake warning | `min/src/runtime_llama.c` |
| Apple Foundation and CoreML | Optional (`EAI_ACCEL_COREML=ON`) | System framework | `accel/src/backend_coreml.m` |
| Python and pytest | Test | Python 3.11 through `actions/setup-python@v7`; `pytest`, `pytest-cov`, `numpy` installed without version pins (`ci.yml` job `test-python`) | `tests/unit/`, `tests/functional/`, `tests/performance/`, `tests/simulation/` |
| Python binding build | Packaging | `scikit-build-core>=0.5`, `cmake>=3.16`, optional `numpy>=1.20`, `requires-python >=3.8` (`bindings/python/pyproject.toml`) | `bindings/python/` |
| Container images | Developer and CI images | Pinned by tag: `gcc:13-bookworm`, `llvm/clang:17`, `debian:bookworm-slim` ([Dockerfile](../../Dockerfile)); `alpine:3.19`, `gcc:13-bookworm`, `ubuntu:24.04` (`ci/docker/`) | Local and matrix builds |
| Package manager manifests | Packaging | [vcpkg.json](../../vcpkg.json) declares no dependencies; [conanfile.py](../../conanfile.py) declares no requirements | Consumers using vcpkg or Conan |
| GitHub Actions | CI | Referenced by tag (for example `actions/checkout@v4`, `codecov/codecov-action@v4`, `softprops/action-gh-release@v2`, `anchore/sbom-action@v0`, `sigstore/cosign-installer@v3`); the shared linked-issue workflow is pinned by commit (`.github/workflows/linked-issue.yml`) | CI and release |

No lock file exists in the repository root for any ecosystem (checked with `ls`).

## Organisation repositories consumed and consuming

| Repository | Direction | Relation | Evidence |
| --- | --- | --- | --- |
| eIPC | Consumed | C SDK linked when `EAI_EIPC_ENABLED=ON` | [CMakeLists.txt](../../CMakeLists.txt); `ci.yml` job `build-eipc` |
| eNI | Consumed (runtime peer) | Sends neural-intent messages to `eai serve` over eIPC | [README.md](../../README.md), "Where it fits in EoS"; `common/src/eipc_listener.c` |
| eos | Consumed (optional) | EoS platform adapter `platform/src/platform_eos.c` behind `EAI_PLATFORM_EOS` | `platform/CMakeLists.txt` |
| `.github` | Consumed (CI) | `install-eosim` composite action and `linked-issue-policy.yml` reusable workflow | `.github/workflows/qemu-test.yml`, `simulation-test.yml`, `eosim-sanity.yml`, `linked-issue.yml` |
| EoSim | Consumed (CI, indirectly) | Installed by the `install-eosim` action in scheduled workflows; those workflows do not build eAI | `qemu-test.yml`, `simulation-test.yml`, `eosim-sanity.yml` contain no `cmake` step |
| embeddedos-stack | Consuming | eai-edge recipe pins eAI (EC08); pin authority v0.1.0 versus v3.0.0 is OD-2 | `architecture.md` §1.3, open decision OD-2 |
| ebuild | Consuming | `build.yaml` selects the cmake backend; ebuild carries a vendored `layers/eai` copy with no pin or guard | [build.yaml](../../build.yaml); `architecture.md` §2 ("Vendored sources") |
| eLLM | Consuming (planned) | Implements the eAI model and task contract through an EC11 adapter | EI20; `architecture.md` §2 eLLM row |
| eOffice | Consuming (planned) | AI providers move to eAI | EI21 |
| Gateway units and eos | Consuming (target) | EC11 consumers ("eAI runtime; gateway units; eos") | Contract index EC11 |

## Dependency diagram

Current state; dashed edges are optional or design-only.

```mermaid
graph LR
  EAI["eAI"]
  CMAKE["CMake 3.16+ and C11 compiler"] --> EAI
  EIPC["eIPC C SDK (sibling checkout; CI pin 70748b2)"] -.->|"EAI_EIPC_ENABLED"| EAI
  LLAMA["llama.cpp (unpinned)"] -.->|"EAI_LLAMA_CPP"| EAI
  EOS["eos (EoS adapter)"] -.->|"EAI_PLATFORM_EOS"| EAI
  ENI["eNI"] -.->|"intents at runtime"| EAI
  GH[".github actions and reusable workflow"] --> CI["eAI CI workflows"]
  EAI --> STACK["embeddedos-stack eai-edge (EC08)"]
  EAI --> EBUILD["ebuild (build.yaml, layers/eai)"]
  EAI -.-> ELLM["eLLM adapter (EC11, planned)"]
  EAI -.-> GW["gateway units (EC11 consumers, target)"]
```

## Licence notes

- The repository licence is MIT ([LICENSE](../../LICENSE)); [NOTICE](../../NOTICE) and `.reuse/dep5` repeat MIT for all files.
- No third-party source is vendored in the repository; optional dependencies are found at build time.
- The model catalogue records a licence string for each model entry (`models/models.c`); no weights are included (README, "Model catalog"). Weight licences are not verified by this document.
- llama.cpp and the Apple frameworks are used only when their options are enabled; their licences are not recorded in this repository.
- `docs/manifest.json` is an organisation-level manifest that declares `"license": "Apache-2.0"`, which differs from [LICENSE](../../LICENSE).

## Current state

- The default build has no external dependencies; optional dependencies (eIPC, llama.cpp) are not version-pinned by the build itself.
- CI pins the eIPC commit; other CI tools are installed from distribution packages or by tag.
- No SBOM is committed; `release.yml` generates CycloneDX and SPDX SBOMs at release time, but its recent runs failed (see [EXECUTION-FLOW.md](EXECUTION-FLOW.md#gaps)).

## Target state (v10.2.1)

- Release inputs are built from pinned sources; a binary built from an unpinned or vendored copy is not a release input (end-to-end stage 4, "Do not").
- The composer pins eAI by commit or digest through EC08 once OD-2 names the pin authority (EI01).
- ebuild's `layers/eai` copy comes under the same pin and drift policy as the other vendored sources (EB:B01).
- Model compilation adapters (EB:B17) record licence checks for user-installed vendor tooling.

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| llama.cpp and the eIPC SDK are not version-pinned by the build; a local build uses whatever is installed or checked out next to eAI | `min/CMakeLists.txt`; [CMakeLists.txt](../../CMakeLists.txt) | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
| ebuild vendors `layers/eai` with no provenance pin or drift guard | `architecture.md` §2 ("Vendored sources") | EB:B01 |
| eai-edge pin disagreement (v0.1.0 versus v3.0.0) affects which eAI is composed | Open decision OD-2; tags `v0.1.0` and `v3.0.0` exist | EI01 (after OD-2) |
| `docs/manifest.json` declares Apache-2.0 while the repository licence is MIT | `docs/manifest.json`; [LICENSE](../../LICENSE) | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
