# Changelog

## [Unreleased]

### Fixed
- `tests`: Strip `NDEBUG` from every target in `tests/CMakeLists.txt` for the `Release`, `RelWithDebInfo` and `MinSizeRel` configurations, so the 15 `assert()`-based test executables keep their assertions (and the calls inside them) instead of reporting success against regressed behaviour. Production targets keep `NDEBUG`. (#190)
- `common/adaptive`: Reject `'\n'`/`'\r'` record delimiters in `eai_pref_set()` values and `'\r'` in keys, propagate `fprintf()`/`fclose()`/`ferror()` failures in `eai_pref_save()` and `eai_pref_load()`, skip malformed/non-finite/over-long records on load, and bounds-check preference, feedback, and training buffer counts/indices. (#190)
- `common/adaptive`: Save preferences through a per-process temporary file renamed over the destination, so a failed or concurrent `eai_pref_save()` no longer truncates the previous file before its first write check; verify the whole file is readable before `eai_pref_load()` clears the caller's store, so a read error no longer replaces existing preferences with a partial load; reject records carrying an embedded `'\r'` on load, matching what `eai_pref_set()` already refuses; and parse the trailing `type|weight|decay` fields with range-checked `strtol()`/`strtof()` that must end at their delimiter, replacing an `sscanf()` that converted out-of-range integers (undefined behaviour) and accepted trailing junk. (#190)
- `framework/adaptive`: Propagate the `eai_training_buf_add()` status from `eai_fw_adaptive_record_feedback()` instead of returning `EAI_OK` when a rejected training buffer stored no sample. (#190)
- `bci/signal`, `bci/pipeline`: Reject out-of-range `samples_read` counts (`< 0` or `> EAI_BCI_PIPELINE_BATCH`) in `eai_bci_pipeline_step()` to prevent stack buffer overflows over `batch[]`, propagate preprocess/push/output/stop errors, return `0.0f` cleanly in `eai_bci_band_power()` when `window_size <= 0` instead of dividing by zero (`NaN`), and bounds-check ring `head`/`count` and `num_channels`. (#191)
- `platform/hal/net`: Validate `dns_resolve()` inputs, check `inet_ntop()` return status and zero-terminate `ip_buf[0] = '\0'` so undersized buffers cannot return `EAI_OK` with unterminated garbage, guard `NULL` socket handles/buffers/types and `size_t` length truncation in `socket_create()`, `connect()`, `send()`, `recv()`, and `close()` across both POSIX and Windows HAL backends. (#187)
- `common/security`, `common/manifest`: Fail closed on negative `count` in `eai_security_check_tool()` and out-of-range `granted.count` in `eai_security_check()` / `eai_security_grant()`, avoid `NULL` `%s` / `strcmp()` dereferences across security logs and permission slots, validate `kind`, `runtime`, `input_count`, `output_count`, and `compat_arch_count` in `eai_manifest_validate()`, and bounds-check enum lookups in `eai_manifest_print()`. (#186)
- `min/runtime`, `common/runtime_contract`: Validate `rt`, `prompt`, `output`, and `output_size == 0` in `eai_min_runtime_infer()` to prevent unsigned `output_size - 1` (`SIZE_MAX`) buffer overflows and NULL dereferences, unload prior model allocations on `eai_runtime_load()` / `stub_load_model()` reload, keep `rt->loaded` and `rt->manifest` intact if `ops->unload_model()` fails, clamp `stub_infer()` formatted length to `sizeof(out->text) - 1`, validate pointers across all `eai_runtime_stub_ops` entrypoints, and keep `rt->model_path` consistent with `rt->base.loaded` across failed loads/reloads. (#181)
- `common/config`: Free prior heap allocations and clear stale fields on `eai_config_load_profile()` reload and repeated `provider:` overrides in `eai_config_load_file()`, warn before dropping over-capacity config lists, and document lifecycle/ownership contracts in `common/include/eai/config.h`. (#174)
- `framework/supply_chain`: Verify every SBOM component slot directly in `eai_fw_sc_verify_all()` and `eai_fw_sc_verify_component()` so duplicate names cannot shadow `EAI_VENDOR_BLOCKED`/`EAI_VENDOR_UNTRUSTED` entries, invalidate stale `integrity_verified` and `all_verified` flags on component addition, trust downgrade, or CVE flagging, and validate `sc->count` bounds and NUL termination cleanly. (#179)
- `framework/connector_modbus`: Read `resp_len - 1` PDU bytes after the 7-byte MBAP header in `modbus_read` and `modbus_write`, add null-argument and bounded write-input guards to both operations, and configure socket receive/send I/O timeouts (`timeout_ms`, default 5000 ms; TCP connection establishment continues to use the OS default). (#137)
- `bci/device_openbci`: Convert ADC counts with the Cyton's documented scale factor (4.5 V / gain 24 / (2^23 - 1), 0.02235 uV per count). Samples and impedance estimates were 1000 times too small.
- `min/runtime`: The dense runtime uses `eai_inference_input_t.binary` as its input vector. It ignored it, so every sensor reading got the answer for an all-zero input, with `EAI_OK`. A `binary_len` that is not one float per model input, a `binary_len` without `binary`, and a sample that is NaN or infinite, now return `EAI_ERR_INVALID`. (#424)
- `min/router`: Decode JSON escapes in the reply of `eai_min_router_infer_cloud()`. The text was copied raw up to the first `"`, so an escaped quote (`\"`) cut the answer short with `EAI_OK`, and `\n`, `\uXXXX` and other escapes reached the caller undecoded. Content with an invalid escape, or that is not a string (`null`), now falls back to the raw body, as unterminated content already did, and an over-long reply is no longer cut in the middle of a UTF-8 character. Every output field, including `latency_ms`, is now set on every return.

### Changed
- `min/router`: `eai_min_router_infer_cloud()` now applies `router->timeout_ms` (default 5000 ms, previously ignored) to each socket send and receive, and returns `EAI_ERR_TIMEOUT` when the reply does not arrive in time, or stops before its text is complete, instead of blocking forever. On Linux the limit also covers TCP connection establishment, which then returns `EAI_ERR_CONNECT`; other systems may use the OS default for it. A cloud model that needs longer to start replying needs a larger `timeout_ms`; `0` disables the limit. A reply over 8191 bytes, headers included, now returns `EAI_ERR_RUNTIME` unless its content string fits, or a `Content-Length` shows that the whole body arrived; its first part was returned with `EAI_OK`. Text over 4095 bytes, decoded or raw, is still cut to fit the output with `EAI_OK`; cutting a raw body now logs a warning. A malformed HTTP response still returns `EAI_ERR_RUNTIME`, but `text` is now empty instead of holding an error message. A `NULL` input returns `EAI_ERR_INVALID` instead of crashing.
- `common/adaptive`: `eai_pref_set()` now returns `EAI_ERR_INVALID` on over-long values (`>= EAI_PREF_VALUE_MAX`), invalid `eai_preference_type_t` enums, or non-finite / out-of-range `weight` outside `[0.0f, 1.0f]` (previously silently truncated or stored). `eai_pref_decay()` now rejects non-finite `elapsed_days` (`NaN`/`Inf`) with `EAI_ERR_INVALID` rather than wiping all entries, and `eai_feedback_record()` / `eai_training_buf_add()` reject non-finite scores (`NaN`/`Inf`) with `EAI_ERR_INVALID`. (#190)
- `bci/signal`, `bci/pipeline`: `eai_bci_preprocess_init()` now validates finite positive `sample_rate_hz`, `0 < low_hz < high_hz < sample_rate_hz / 2`, and `0 < notch_hz < sample_rate_hz / 2`, returning `EAI_ERR_INVALID` before mutating `pp` (previously accepted invalid/zero/Nyquist frequencies with `EAI_OK` and populated `NaN`/`Inf` biquad coefficients). `eai_bci_pipeline_step()` and `eai_bci_pipeline_stop()` now propagate `eai_bci_preprocess_sample()`, `eai_bci_signal_push()`, `eai_bci_output_execute()`, and `eai_bci_device_stop()` failures instead of discarding them. (#191)
- `platform/hal/net`: `dns_resolve()` now returns `EAI_ERR_INVALID` (instead of `EAI_OK`) when `hostname` is `NULL`/empty, `ip_buf` is `NULL`, `ip_buf_size == 0`, or the resolved address does not fit in `ip_buf_size`. `socket_create()`, `connect()`, `send()`, and `recv()` now return `EAI_ERR_INVALID` on `NULL` handles/buffers, empty `host`, or unsupported `eai_socket_type_t` values. (#187)
- `common/security`, `common/manifest`: `eai_security_check_tool()` now returns `false` when `count < 0` (previously returned `true`), `eai_security_check()` returns `false` and `eai_security_grant()` returns `EAI_ERR_INVALID` when `granted.count` is out of `[0, EAI_PERM_MAX]`, and `eai_manifest_validate()` now returns `EAI_ERR_INVALID` on out-of-range `kind`, `runtime`, `input_count`, `output_count`, or `compat_arch_count` values (previously returned `EAI_OK`). (#186)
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
