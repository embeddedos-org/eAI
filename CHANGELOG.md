# Changelog

## [Unreleased]

### Fixed
- `framework/policy`, `framework/orchestrator`, `framework/adaptive`: Prevent wildcard `"*"` policy rules from failing to match `NULL` attributes, guard `NULL` pointers in `%s` audit/workflow logs and `eai_fw_policy_dump()` action formatting (using a single `EAI_POLICY_ACTION_COUNT` table), annotate un-enforced planned `eai_fw_policy_t` fields under Section 28 in `policy.h` and `eai_fw_policy_dump()`, validate `step_count`, `current_step`, `EAI_FW_MAX_STEP_PARAMS` (`param_count`), `max_training_steps_per_cycle` bounds, and parameter key/value pointers, preserve `EAI_ORCH_PAUSED` across pause callbacks, and avoid a `NULL` pointer dereference (or lost failure status) when a step callback invokes `eai_fw_orch_reset()`. (#183)
- `min/runtime`, `common/runtime_contract`: Validate `rt`, `prompt`, `output`, and `output_size == 0` in `eai_min_runtime_infer()` to prevent unsigned `output_size - 1` (`SIZE_MAX`) buffer overflows and NULL dereferences, unload prior model allocations on `eai_runtime_load()` / `stub_load_model()` reload, keep `rt->loaded` and `rt->manifest` intact if `ops->unload_model()` fails, clamp `stub_infer()` formatted length to `sizeof(out->text) - 1`, validate pointers across all `eai_runtime_stub_ops` entrypoints, and keep `rt->model_path` consistent with `rt->base.loaded` across failed loads/reloads. (#181)
- `common/config`: Free prior heap allocations and clear stale fields on `eai_config_load_profile()` reload and repeated `provider:` overrides in `eai_config_load_file()`, warn before dropping over-capacity config lists, and document lifecycle/ownership contracts in `common/include/eai/config.h`. (#174)
- `framework/supply_chain`: Verify every SBOM component slot directly in `eai_fw_sc_verify_all()` and `eai_fw_sc_verify_component()` so duplicate names cannot shadow `EAI_VENDOR_BLOCKED`/`EAI_VENDOR_UNTRUSTED` entries, invalidate stale `integrity_verified` and `all_verified` flags on component addition, trust downgrade, or CVE flagging, and validate `sc->count` bounds and NUL termination cleanly. (#179)
- `framework/connector_modbus`: Read `resp_len - 1` PDU bytes after the 7-byte MBAP header in `modbus_read` and `modbus_write`, add null-argument and bounded write-input guards to both operations, and configure socket receive/send I/O timeouts (`timeout_ms`, default 5000 ms; TCP connection establishment continues to use the OS default). (#137)

### Changed
- `framework/policy`, `framework/orchestrator`, `framework/adaptive`: `eai_fw_policy_check()` now fails closed (`EAI_POLICY_DENY`) when `policy` is `NULL` or `rule_count` is outside `[0, EAI_POLICY_MAX_RULES]`, and matches `"*"` patterns against `NULL` attributes; `eai_fw_policy_add_rule()` rejects `NULL` rule patterns or out-of-range `eai_policy_action_t` values with `EAI_ERR_INVALID`. `eai_fw_orch_init()` and `eai_fw_adaptive_init()` now require a non-`NULL` `policy` (`EAI_ERR_INVALID` when `NULL`), `exec_step()` fails closed (`EAI_ERR_PERMISSION`) if `orch->policy` is `NULL`, and `eai_fw_adaptive_*` (`should_train`, `run_training_cycle`, `update_preferences`, `record_feedback`) fail closed (`false` / `EAI_ERR_PERMISSION`) when `adaptive->policy` is `NULL`. `EAI_STEP_TOOL_CALL` enforces `policy->allow_external_tools` (`EAI_ERR_PERMISSION` when `false`, which `eai_fw_policy_init()` sets by default); `EAI_STEP_LEARN`, `EAI_STEP_FEEDBACK`, `EAI_STEP_PREFERENCE`, `eai_fw_adaptive_should_train()`, `eai_fw_adaptive_run_training_cycle()`, `eai_fw_adaptive_update_preferences()`, and `eai_fw_adaptive_record_feedback()` enforce `policy->allow_on_device_learning` (`false` / `EAI_ERR_PERMISSION`). Callers using `eai_fw_orch_init()`, `eai_fw_adaptive_init()`, or `EAI_STEP_TOOL_CALL` must pass a non-`NULL` `eai_fw_policy_t` and set `policy.allow_external_tools = true` for external tools. (#183)
- `min/runtime`, `common/runtime_contract`: `eai_min_runtime_infer()` now returns `EAI_ERR_INVALID` when `rt`, `prompt`, or `output` is `NULL` or `output_size == 0` (previously `rt == NULL` returned `EAI_ERR_RUNTIME`, while `NULL` `prompt`/`output` dereferenced `NULL` and `output_size == 0` overflowed the destination buffer; truncation remains silent and returns `EAI_OK`), and sets `output[0] = '\0'` on backend inference failure when `output_size > 0`. Calling `eai_runtime_load()` or `eai_min_runtime_load()` on an already-loaded runtime now unloads the active model first (preserving loaded/manifest state if unloading itself fails, and clearing `rt->model_path` to `NULL` if left unloaded after a replacement load fails). (#181)
- `cli/run`: When both `--profile` and `--config` are supplied to `eai run`, every `--profile` is now validated and applied in `argv` order first (with `eai_config_load_profile()` resetting prior state on each profile) and `--config` files then layer on top in `argv` order, so `--config` always overrides `--profile` regardless of flag order (previously `argv`-order evaluation applied `--profile` after `--config`, letting `--profile` overwrite `--config` when given last). Callers that previously relied on a later `--profile` overriding an earlier `--config` should omit the overridden `--config` file. (#175)
- `framework/supply_chain`: Over-long or empty string arguments (`project_name`, `project_version`, `name`, `version`, `vendor`, non-NULL `hash`, and `vuln_id`) and out-of-range `eai_license_type_t` / `eai_vendor_trust_t` enum values now return `EAI_ERR_INVALID` (previously `EAI_OK` with silent `strncpy()` truncation), and `eai_fw_sc_license_compatible()` returns `false` on an invalid `project_license` enum (previously `true`). `eai_fw_sc_verify_component()` and `eai_fw_sc_verify_all()` now refuse `EAI_VENDOR_UNTRUSTED` and `vulnerability_known` components with `EAI_ERR_PERMISSION` (previously `EAI_OK`), while an empty SBOM (`count == 0`) fails `eai_fw_sc_verify_all()` with `EAI_ERR_NOT_FOUND` (previously `EAI_OK` with `all_verified = true`). (#180)
- `framework/connector_modbus`: Malformed MBAP headers (`resp_len` outside `[2, 254]`, mismatched transaction/protocol/unit IDs) and malformed PDUs (structurally short read PDUs, mismatched `modbus_write` echo register/value, or exception PDUs whose base function code does not match the request) now return `EAI_ERR_PROTOCOL` (previously `EAI_ERR_INVALID` on `resp_len > 253` or mismatched exception FCs, and `EAI_OK` on short frames or mismatched write echoes). Peer closure or receive timeout before all declared frame bytes arrive drops the connection and returns `EAI_ERR_CONNECT`, while valid Modbus device exception responses (`expected_fc | 0x80`) continue to return `EAI_ERR_INVALID`; callers handling Modbus errors should match `EAI_ERR_PROTOCOL` alongside `EAI_ERR_CONNECT` and `EAI_ERR_INVALID`.

## [3.0.1] - 2026-05-16

### Production Release — Unified EmbeddedOS-org v3.0.1

This is the synchronized production release across all 18 EmbeddedOS-org repos.

- Refreshed governance: LICENSE, NOTICE, CITATION.cff, SECURITY.md
- CI/CD pipelines hardened: release.yml, book-build.yml, video-build.yml, deploy-pages.yml
- Release artifacts produced for: Linux x64/arm64, macOS x64/arm64, Windows x64, Docker, plus per-repo embedded/mobile/extension targets
- mdBook documentation built and deployed to GitHub Pages
- Promo video rendered and attached as a release asset

## [3.0.0] - 2026-05-13

### Production Release — Unified EmbeddedOS-org v3.0.0

This is the synchronized production release across all 18 EmbeddedOS-org repos.

- Refreshed governance: LICENSE, NOTICE, CITATION.cff, SECURITY.md
- CI/CD pipelines hardened: release.yml, book-build.yml, video-build.yml, deploy-pages.yml
- Release artifacts produced for: Linux x64/arm64, macOS x64/arm64, Windows x64, Docker, plus per-repo embedded/mobile/extension targets
- mdBook documentation built and deployed to GitHub Pages
- Promo video rendered and attached as a release asset

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.1.0] - 2026-03-31

### Added
- Initial release of eai
- **EAI-Min:** Lightweight runtime for resource-constrained devices
- **EAI-Framework:** Industrial-grade AI platform with orchestrator and policy engine
- **LLM Runtime:** llama.cpp backend with 12 curated models (TinyLlama 80MB to Llama 3.2 8B)
- **Agent Loop:** Think-act-observe cycle with tool framework (MQTT, sensor, HTTP)
- **Ebot Server:** Interactive AI assistant at 192.168.1.100:8420
- **5 hardware tiers:** Nano (≤256KB), Micro (≤16MB), Edge (≤1GB), Standard (≤8GB), Cloud
- **Adaptive/Personalized AI:** User preference store, feedback buffer, LoRA adapter support
- **Runtime Training:** load_adapter/unload_adapter, train_step, save_checkpoint
- **Preference-Aware Agent:** Injects top-10 preferences and feedback summary into prompts
- **Built-in Tools:** preference.set, preference.get, feedback.record, model.status
- **Framework Adaptive Engine:** Resource-gated training with RAM + CPU temp checks
- **Profiles:** smart-camera, industrial-gateway, robot-controller, mobile-edge, adaptive-edge
- **EIPC Integration:** Optional ENI→EAI communication bridge
- Complete CI/CD pipeline with nightly, weekly, EoSim sanity, and simulation test runs
- Full cross-platform support (Linux, Windows, macOS)
- ISO/IEC standards compliance documentation
- MIT license

[0.1.0]: https://github.com/embeddedos-org/eai/releases/tag/v0.1.0
