// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_CONFIG_H
#define EAI_CONFIG_H

#include "eai/types.h"
#include "eai/adaptive.h"

#define EAI_CONFIG_MAX_TOOLS      32
#define EAI_CONFIG_MAX_CONNECTORS 16
#define EAI_CONFIG_MAX_PROVIDERS  8

typedef struct {
    const char *provider;
} eai_runtime_config_single_t;

typedef struct {
    const char *providers[EAI_CONFIG_MAX_PROVIDERS];
    int         provider_count;
} eai_runtime_config_multi_t;

typedef struct {
    bool cloud_fallback;
} eai_policy_config_t;

typedef struct {
    eai_variant_t variant;
    eai_mode_t    mode;

    eai_runtime_config_single_t runtime_single;
    eai_runtime_config_multi_t runtime_multi;

    const char *tools[EAI_CONFIG_MAX_TOOLS];
    int         tool_count;

    const char *connectors[EAI_CONFIG_MAX_CONNECTORS];
    int         connector_count;

    eai_policy_config_t policy;
    bool observability;

    /* Adaptive / Personalized AI */
    eai_adaptive_config_t adaptive;
} eai_config_t;

/* Initialize a config context with default values (EAI_VARIANT_MIN,
 * EAI_MODE_LOCAL, cloud_fallback = false, adaptive defaults). Must be called
 * before passing cfg to any other eai_config_* function. */
eai_status_t eai_config_init(eai_config_t *cfg);

/* Layer settings parsed from a YAML config file onto an already-initialized
 * cfg; fields and lists not specified in path are preserved, while a
 * `provider:` entry replaces any single provider previously set. On failure
 * (e.g. EAI_ERR_NOMEM), cfg may remain partially populated, so the caller
 * retains ownership and must still call eai_config_free(cfg). */
eai_status_t eai_config_load_file(eai_config_t *cfg, const char *path);

/* Populate cfg with a built-in profile preset. Requires an initialized cfg.
 * Once profile_name is recognized, resets cfg via eai_config_free() and
 * eai_config_init() before populating the preset (if profile_name is invalid
 * or unknown, cfg is left untouched). On allocation failure (EAI_ERR_NOMEM),
 * frees all partial allocations and leaves cfg empty-but-valid. */
eai_status_t eai_config_load_profile(eai_config_t *cfg, const char *profile_name);

/* Print the fields and lists of an initialized cfg to stdout. */
void         eai_config_dump(const eai_config_t *cfg);

/* Release all heap-allocated strings owned by cfg and reset list counts.
 * Safe to call on partially populated or already-freed contexts. */
void         eai_config_free(eai_config_t *cfg);

#endif /* EAI_CONFIG_H */
