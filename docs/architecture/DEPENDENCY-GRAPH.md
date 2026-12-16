# eAI: dependency graph

- Status: Proposed
- Last verified against: master at f90c374
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Build and runtime dependencies

The default build needs only CMake and a C11 compiler ([README.md](../../README.md), "Build"). Everything else is optional, test-only or CI-only.

| Dependency | Kind | Version and where it is pinned | Used by |
| --- | --- | --- | --- |
| CMake | Build | Minimum 3.16 in [CMakeLists.txt](../../CMakeLists.txt); CI installs the Ubuntu 22.04 package without a version pin (`.github/workflows/ci.yml`) | All |
| C11 compiler | Build | `CMAKE_C_STANDARD 11` in [CMakeLists.txt](../../CMakeLists.txt); `gcc-12` on `ubuntu-22.04` (`ci.yml` jobs `test-c`, `build-eipc`); `ubuntu-latest`, `macos-14`, `macos-15-intel`, `windows-latest` in `release.yml` | All |
| Ninja | Build | Ubuntu package, unpinned (`ci.yml`) | CI builds |
| Objective-C compiler | Build (Apple only) | `enable_language(OBJC)` in [CMakeLists.txt](../../CMakeLists.txt) | `accel/src/backend_coreml.m` when `EAI_ACCEL_COREML=ON` |
| C math library, pthread, `ws2_32`, `ntdll` | System | Platform default; linked in the `common/`, `platform/`, `min/`, `framework/`, `accel/` and `bci/` `CMakeLists.txt` | Host builds |
| `arm-none-eabi` GCC | Cross toolchain | Ubuntu package `gcc-arm-none-eabi`, unpinned (`ci.yml` job `build-arm`); toolchain file `cmake/toolchains/toolchain-arm-cortex-m4.cmake` | Cortex-M builds |
| Linux cross compilers | Cross toolchain | Ubuntu packages per matrix row (for example `gcc-aarch64-linux-gnu`) for `x86_64-linux`, `aarch64-linux`, `arm-linux-gnueabihf`, `riscv64-linux` (`release.yml` job `linux-build`) | Release builds |
| Android NDK | Cross toolchain | `r26d` through `nttld/setup-ndk@v1`, Java 17 through `actions/setup-java@v6` (`release.yml` job `android-build`, `cross-platform-hal.yml`) | Android ABIs `arm64-v8a`, `armeabi-v7a` |
| eIPC C SDK (`eipc_c`) | Optional build and runtime (`EAI_EIPC_ENABLED=ON`) | Not pinned by CMake: `add_subdirectory(../eipc/sdk/c)` in [CMakeLists.txt](../../CMakeLists.txt). CI pins eIPC commit `70748b25ec05440cfa7a8ad886930478b02ad125` (`ci.yml` job `build-eipc`) | `common/src/eipc_listener.c`, `bci/src/bci_eipc.c`, `eai serve` |
| llama.cpp (`llama`) | Optional build and runtime (`EAI_LLAMA_CPP=ON`) | Not pinned: `find_package(llama QUIET)` in `min/CMakeLists.txt`; a missing package produces a CMake warning | `min/src/runtime_llama.c` |
| eos headers | Optional build (`EAI_PLATFORM_EOS=ON`) | Not pinned; include path supplied by the caller; headers `eos/system.h`, `eos/gpio.h`, `eos/memory.h`, `eos/thermal.h` (`platform/src/platform_eos.c`) | EoS platform adapter |
| Apple Foundation and CoreML | Optional (`EAI_ACCEL_COREML=ON`) | System framework | `accel/src/backend_coreml.m` |
| Python and pytest | Test | Python 3.11 through `actions/setup-python@v7`; `pytest`, `pytest-cov`, `numpy` unpinned (`ci.yml` job `test-python`) | `tests/unit/`, `tests/functional/`, `tests/performance/`, `tests/simulation/` |
| Python binding build | Packaging | `scikit-build-core>=0.5`, `cmake>=3.16`, optional `numpy>=1.20`, `requires-python >=3.8` (`bindings/python/pyproject.toml`) | `bindings/python/` |
| EoSim | CI (scheduled) | `EOSIM_VERSION: "3.0.2"` in `qemu-test.yml`, `simulation-test.yml`, `eosim-sanity.yml`; installed by `embeddedos-org/.github/.github/actions/install-eosim@master` | Scheduled simulation workflows (they do not build eAI) |
| Video toolchain | Documentation | `manim==0.18.1`, `edge-tts` and `mutagen` unpinned, Python 3.11 (`video-build.yml`) | `promo/` |
| Container images | Developer and CI images | By tag: `gcc:13-bookworm`, `llvm/clang:17`, `debian:bookworm-slim` ([Dockerfile](../../Dockerfile)); `alpine:3.19`, `gcc:13-bookworm`, `ubuntu:24.04` (`ci/docker/`) | Local and matrix builds |
| Package manager manifests | Packaging | [vcpkg.json](../../vcpkg.json) declares no dependencies; [conanfile.py](../../conanfile.py) declares no requirements | Consumers using vcpkg or Conan |

No lock file exists in the repository root for any ecosystem (checked with `ls`).

### GitHub Actions references

Counts are occurrences across the 16 files in `.github/workflows/` (`rg "uses:"`).

| Reference form | Actions |
| --- | --- |
| Full commit SHA | `embeddedos-org/.github/.github/workflows/linked-issue-policy.yml@9c70a2440f2cfca5551523fc0a18d7e77bf31ab3` (`linked-issue.yml`) |
| Branch | `embeddedos-org/.github/.github/actions/install-eosim@master` (9 uses in `qemu-test.yml`, `simulation-test.yml`, `eosim-sanity.yml`) |
| Major or minor tag | `actions/checkout@v4` (41), `actions/setup-python@v7` (11), `actions/upload-artifact@v4` (9), `softprops/action-gh-release@v2` (5), `actions/download-artifact@v4` (4), `anchore/sbom-action@v0`, `nttld/setup-ndk@v1`, `actions/setup-java@v6`, `sigstore/cosign-installer@v3`, `ossf/scorecard-action@v2.4.0`, `github/codeql-action/*@v3`, `codecov/codecov-action@v4`, `docker/setup-qemu-action@v3`, `docker/setup-buildx-action@v3`, `reactivecircus/android-emulator-runner@v2`, `google-github-actions/auth@v2`, `google-github-actions/setup-gcloud@v2`, `actions/cache@v6`, `actions/github-script@v7`, `actions/configure-pages@v4`, `actions/upload-pages-artifact@v3`, `actions/deploy-pages@v4` |

## Organisation repositories consumed and consuming

| Repository | Direction | Relation | Evidence |
| --- | --- | --- | --- |
| eIPC | Consumed | C SDK linked when `EAI_EIPC_ENABLED=ON`; intent and chat decoding | [CMakeLists.txt](../../CMakeLists.txt); `ci.yml` job `build-eipc`; `common/src/eipc_listener.c` |
| eNI | Consumed (runtime peer) | Sends neural-intent messages to `eai serve` over eIPC; target owner of `bci/` | [README.md](../../README.md), "Where it fits in EoS"; EI20 |
| eos | Consumed (optional) | EoS platform adapter `platform/src/platform_eos.c`; target owner of HAL, drivers and accelerator drivers (ADR-206) | `platform/CMakeLists.txt`. At eos `master` commit `72237db` (read 2026-12-16) only `systems/include/eos/system.h` of the four headers the adapter includes exists, and `eos_gpio_read` is declared in `hal/include/eos/hal.h` with a different signature |
| `.github` | Consumed (CI) | `install-eosim` composite action and `linked-issue-policy.yml` reusable workflow | `qemu-test.yml`, `simulation-test.yml`, `eosim-sanity.yml`, `linked-issue.yml` |
| EoSim | Consumed (CI, indirectly) | Installed in scheduled workflows that do not build eAI | Those workflows contain no `cmake` step |
| embeddedos-stack | Consuming | eai-edge recipe pins eAI (EC08); `manifests/eai-edge.yml` describes the "ENI -> EIPC -> eAI" pipeline; pin authority is OD-2 | `architecture.md` §1.3; OD-2 |
| ebuild | Consuming | `build.yaml` selects the cmake backend; ebuild carries a vendored `layers/eai` copy with no pin or guard; ebuild `model`/`quantize` move to eAI (EI21) | [build.yaml](../../build.yaml); `architecture.md` §2 ("Vendored sources") |
| eLLM | Consuming (planned) | Implements the eAI model and task contract through an EC11 adapter | EI20; `architecture.md` §2 eLLM row |
| eFlow | Consuming (planned) | Receives agent and orchestration code (EI20) | EI20 |
| eBoot, eFirmware | Consuming (planned) | Receive secure-boot and update code (EI20) | EI20 |
| eOffice, eApps | Consuming (planned) | AI providers move to eAI (EI21); application-to-AI inference requests need a contract row (EI29) | EI21, EI29 |
| Gateway units and eos | Consuming (target) | EC11 consumers ("eAI runtime; gateway units; eos") | Contract index EC11 |

## Dependency diagram

Current state; dashed edges are optional or design-only.

```mermaid
graph LR
  EAI["eAI"]
  CMAKE["CMake 3.16+ and C11 compiler"] --> EAI
  EIPC["eIPC C SDK (sibling checkout; CI pin 70748b2)"] -.->|"EAI_EIPC_ENABLED"| EAI
  LLAMA["llama.cpp (unpinned)"] -.->|"EAI_LLAMA_CPP"| EAI
  EOS["eos headers (EoS adapter)"] -.->|"EAI_PLATFORM_EOS"| EAI
  ENI["eNI"] -.->|"intents at runtime"| EAI
  GH[".github actions and reusable workflow"] --> CI["eAI CI workflows"]
  ESIM["EoSim 3.0.2 (scheduled only)"] --> CI
  EAI --> STACK["embeddedos-stack eai-edge (EC08)"]
  EAI --> EBUILD["ebuild (build.yaml, layers/eai)"]
  EAI -.-> ELLM["eLLM adapter (EC11, planned)"]
  EAI -.-> MOVE["eFlow, eBoot, eFirmware, eNI (EI20 receivers)"]
  EAI -.-> GW["gateway units (EC11 consumers, target)"]
```

## Licence notes

- The repository licence is MIT ([LICENSE](../../LICENSE)); [NOTICE](../../NOTICE) and `.reuse/dep5` repeat MIT for all files.
- No third-party source is vendored in the repository; optional dependencies are found at build time.
- The model catalogue records a licence string for each entry (`models/models.c`); no weights are included (README, "Model catalog"). Weight licences are not verified by this document.
- llama.cpp, the Apple frameworks and the video toolchain are used only when their options or workflows run; their licences are not recorded in this repository.
- `docs/manifest.json` declares `"license": "Apache-2.0"`, which differs from [LICENSE](../../LICENSE).

## Current state

- The default build has no external dependencies; optional dependencies (eIPC, llama.cpp, eos headers) are not version-pinned by the build itself.
- CI pins the eIPC commit; other CI tools come from distribution packages or by tag, and one organisation action by branch.
- No SBOM is committed; `release.yml` generates CycloneDX and SPDX SBOMs at release time, but its recent runs failed (see [EXECUTION-FLOW.md](EXECUTION-FLOW.md#gaps)).
- Version sources disagree: 0.2.0 ([CMakeLists.txt](../../CMakeLists.txt), [vcpkg.json](../../vcpkg.json), [conanfile.py](../../conanfile.py), [build.yaml](../../build.yaml), `bindings/python/setup.py`), 3.0.1 (`bindings/python/pyproject.toml`), 3.0.0 ([CITATION.cff](../../CITATION.cff)).

## Target state (v10.2.1)

- Release inputs are built from pinned sources; a binary built from an unpinned or vendored copy is not a release input (end-to-end stage 4, "Do not").
- Reusable workflow and action consumers are pinned to a reviewed full commit SHA (`.github` repository rule; EI18).
- The composer pins eAI by commit or digest through EC08 once OD-2 names the pin authority (EI01).
- ebuild's `layers/eai` copy comes under the same pin and drift policy as the other vendored sources (EB:B01).
- The eAI-to-eos interfaces (platform services and accelerator drivers) are named, versioned contracts consumed at a pinned eos commit (ADR-203, ADR-206).
- Model compilation adapters (EB:B17) record licence checks for user-installed vendor tooling.
- One version source and one licence statement (EI35).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| llama.cpp and the eIPC SDK are not version-pinned by the build | `min/CMakeLists.txt`; [CMakeLists.txt](../../CMakeLists.txt) | [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
| ebuild vendors `layers/eai` with no provenance pin or drift guard | `architecture.md` §2 ("Vendored sources") | EB:B01 |
| eai-edge pin disagreement (v0.1.0 versus v3.0.0) affects which eAI is composed | OD-2; tags `v0.1.0` and `v3.0.0` exist | EI01 (after OD-2) |
| `docs/manifest.json` declares Apache-2.0 while the repository licence is MIT; version sources disagree | `docs/manifest.json`; [LICENSE](../../LICENSE); files listed in Current state | EI35 ([eOffice#142](https://github.com/embeddedos-org/eOffice/issues/142)); [eAI#203](https://github.com/embeddedos-org/eAI/issues/203) |
| The EoS platform adapter targets eos headers (`eos/gpio.h`, `eos/memory.h`, `eos/thermal.h`) that eos `master` (`72237db`) does not provide, and no contract row defines the eAI-to-eos platform interface | `platform/src/platform_eos.c`; eos `systems/include/eos/system.h`, `hal/include/eos/hal.h`; contract index (no row) | tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) |
| No contract row defines the accelerator delegate interface between eAI delegates and eos accelerator drivers (V1016, L08; hardware reference "AI accelerator: eAI delegates + epu RTL + eos driver"); eos has `eos_accel_backend_t` only in `docs/track1/accelerator-hal-profiles.md` | `accel/include/eai/accel.h`, `platform/include/eai/hal_accel.h`; `baseline/hardware-engineering-reference.md` | tracked in [eAI#205](https://github.com/embeddedos-org/eAI/issues/205) (design package) |
