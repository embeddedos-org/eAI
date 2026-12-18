// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai/config.h"
#include "eai/adaptive.h"
#include "eai/log.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define LOG_MOD "config"

/* Cheap necessary condition for sscanf(p, "<key>: %255s", ...) to succeed:
 * the literal text before the format's first whitespace directive has to
 * match p exactly from its first character. Lets the key lookup below skip
 * sscanf calls that would fail anyway. */
#define CFG_KEY_IS(p, key) (strncmp((p), (key), sizeof(key) - 1) == 0)

static bool config_counts_valid(const eai_config_t *cfg)
{
    return cfg->tool_count >= 0 && cfg->tool_count <= EAI_CONFIG_MAX_TOOLS &&
           cfg->connector_count >= 0 && cfg->connector_count <= EAI_CONFIG_MAX_CONNECTORS &&
           cfg->runtime_multi.provider_count >= 0 &&
           cfg->runtime_multi.provider_count <= EAI_CONFIG_MAX_PROVIDERS;
}

static void free_str_list(const char **arr, int *count, int max)
{
    int n = *count;
    if (n < 0) n = 0;
    if (n > max) n = max;
    for (int i = 0; i < n; i++) {
        free((void *)arr[i]);
        arr[i] = NULL;
    }
    *count = 0;
}

static eai_status_t config_append_str(const char **arr, int *count, int cap, const char *val)
{
    if (*count < 0 || *count >= cap) {
        EAI_LOG_WARN(LOG_MOD, "config list full (cap=%d), ignoring '%s'",
                     cap, val ? val : "(null)");
        return EAI_OK;
    }
    char *copy = strdup(val);
    if (!copy) return EAI_ERR_NOMEM;
    arr[(*count)++] = copy;
    return EAI_OK;
}

static eai_status_t config_append_many(const char **arr, int *count, int cap,
                                       const char *const *items, int item_count)
{
    for (int i = 0; i < item_count; i++) {
        eai_status_t st = config_append_str(arr, count, cap, items[i]);
        if (st != EAI_OK) return st;
    }
    return EAI_OK;
}

static eai_status_t config_set_single_provider(eai_config_t *cfg, const char *val)
{
    char *copy = strdup(val);
    if (!copy) return EAI_ERR_NOMEM;
    free((void *)cfg->runtime_single.provider);
    cfg->runtime_single.provider = copy;
    return EAI_OK;
}

eai_status_t eai_config_init(eai_config_t *cfg)
{
    if (!cfg) return EAI_ERR_INVALID;
    memset(cfg, 0, sizeof(*cfg));
    cfg->variant = EAI_VARIANT_MIN;
    cfg->mode    = EAI_MODE_LOCAL;
    cfg->policy.cloud_fallback = false;
    eai_adaptive_config_defaults(&cfg->adaptive);
    cfg->observability = false;
    return EAI_OK;
}

eai_status_t eai_config_load_file(eai_config_t *cfg, const char *path)
{
    if (!cfg || !path) return EAI_ERR_INVALID;
    if (!config_counts_valid(cfg)) return EAI_ERR_INVALID;

    FILE *fp = fopen(path, "r");
    if (!fp) {
        EAI_LOG_ERROR(LOG_MOD, "cannot open config: %s", path);
        return EAI_ERR_IO;
    }

    /* Which list the "- item" lines that follow belong to. The profiles in
     * profiles/ have three lists: runtime.providers (or runtimes), tools and
     * connectors. Any other "key:" line ends the current list. */
    enum { LIST_NONE, LIST_TOOLS, LIST_CONNECTORS, LIST_PROVIDERS } list = LIST_NONE;

    char line[512];
    while (fgets(line, sizeof(line), fp)) {
        char val[256];
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || *p == '\r' || *p == '\0') continue;

        if (*p == '-' && sscanf(p, "- %255s", val) == 1) {
            eai_status_t append_st = EAI_OK;
            if (list == LIST_TOOLS) {
                append_st = config_append_str(cfg->tools, &cfg->tool_count,
                                              EAI_CONFIG_MAX_TOOLS, val);
            } else if (list == LIST_CONNECTORS) {
                append_st = config_append_str(cfg->connectors, &cfg->connector_count,
                                              EAI_CONFIG_MAX_CONNECTORS, val);
            } else if (list == LIST_PROVIDERS) {
                append_st = config_append_str(cfg->runtime_multi.providers,
                                              &cfg->runtime_multi.provider_count,
                                              EAI_CONFIG_MAX_PROVIDERS, val);
            }
            if (append_st != EAI_OK) {
                fclose(fp);
                return append_st;
            }
            continue;
        }

        list = LIST_NONE;
        if (sscanf(p, "%255[^: \t]", val) == 1 && p[strlen(val)] == ':') {
            const char *rest = p + strlen(val) + 1;
            while (*rest == ' ' || *rest == '\t') rest++;
            if (*rest == '\n' || *rest == '\r' || *rest == '\0' || *rest == '#') {
                if (strcmp(val, "tools") == 0)           list = LIST_TOOLS;
                else if (strcmp(val, "connectors") == 0) list = LIST_CONNECTORS;
                else if (strcmp(val, "providers") == 0 ||
                         strcmp(val, "runtimes") == 0)   list = LIST_PROVIDERS;
            }
        }

        if (CFG_KEY_IS(p, "variant:") && sscanf(p, "variant: %255s", val) == 1) {
            if (strcmp(val, "min") == 0)       cfg->variant = EAI_VARIANT_MIN;
            else if (strcmp(val, "framework") == 0) cfg->variant = EAI_VARIANT_FRAMEWORK;
        }
        else if (CFG_KEY_IS(p, "mode:") && sscanf(p, "mode: %255s", val) == 1) {
            if (strcmp(val, "local") == 0)        cfg->mode = EAI_MODE_LOCAL;
            else if (strcmp(val, "cloud") == 0)   cfg->mode = EAI_MODE_CLOUD;
            else if (strcmp(val, "hybrid") == 0)  cfg->mode = EAI_MODE_HYBRID;
            else if (strcmp(val, "local-first") == 0) cfg->mode = EAI_MODE_LOCAL;
        }
        else if (CFG_KEY_IS(p, "provider:") && sscanf(p, "provider: %255s", val) == 1) {
            eai_status_t pst = config_set_single_provider(cfg, val);
            if (pst != EAI_OK) {
                fclose(fp);
                return pst;
            }
        }
        else if (CFG_KEY_IS(p, "cloud_fallback:") && sscanf(p, "cloud_fallback: %255s", val) == 1) {
            cfg->policy.cloud_fallback = (strcmp(val, "true") == 0);
        }
        else if (CFG_KEY_IS(p, "observability:") && sscanf(p, "observability: %255s", val) == 1) {
            cfg->observability = (strcmp(val, "true") == 0);
        }
        else if (CFG_KEY_IS(p, "adaptive.enabled:") && sscanf(p, "adaptive.enabled: %255s", val) == 1) {
            cfg->adaptive.enable_learning = (strcmp(val, "true") == 0);
            cfg->adaptive.enable_preferences = cfg->adaptive.enable_learning;
        }
        else if (CFG_KEY_IS(p, "adaptive.learning_rate:") && sscanf(p, "adaptive.learning_rate: %255s", val) == 1) {
            cfg->adaptive.learning_rate = (float)atof(val);
        }
        else if (CFG_KEY_IS(p, "adaptive.lora_rank:") && sscanf(p, "adaptive.lora_rank: %255s", val) == 1) {
            cfg->adaptive.lora_rank = atoi(val);
        }
        else if (CFG_KEY_IS(p, "adaptive.preference_decay_days:") && sscanf(p, "adaptive.preference_decay_days: %255s", val) == 1) {
            cfg->adaptive.preference_decay_days = (float)atof(val);
        }
        else if (CFG_KEY_IS(p, "adaptive.max_training_memory_mb:") && sscanf(p, "adaptive.max_training_memory_mb: %255s", val) == 1) {
            cfg->adaptive.max_training_memory_mb = (uint32_t)atoi(val);
        }
        else if (CFG_KEY_IS(p, "adaptive.train_during_idle:") && sscanf(p, "adaptive.train_during_idle: %255s", val) == 1) {
            cfg->adaptive.train_during_idle = (strcmp(val, "true") == 0);
        }
    }

    fclose(fp);
    EAI_LOG_INFO(LOG_MOD, "loaded config from %s", path);
    return EAI_OK;
}

typedef struct {
    const char        *name;
    eai_variant_t      variant;
    eai_mode_t         mode;
    const char        *single_provider;
    const char *const *providers;
    int                provider_count;
    const char *const *connectors;
    int                connector_count;
    const char *const *tools;
    int                tool_count;
    bool               observability;
    bool               has_adaptive;
} config_profile_spec_t;

static const config_profile_spec_t *find_profile_spec(const char *profile_name)
{
    static const char *const smart_camera_providers[] = {"onnxruntime"};
    static const char *const smart_camera_tools[] = {"device.read_sensor", "http.get"};

    static const char *const ind_gw_providers[] = {"onnxruntime", "llama.cpp"};
    static const char *const ind_gw_connectors[] = {"mqtt", "opcua", "modbus"};
    static const char *const ind_gw_tools[] = {"mqtt.publish", "device.read_sensor", "http.get"};

    static const char *const robot_providers[] = {"onnxruntime", "tflite"};
    static const char *const robot_connectors[] = {"can", "mqtt"};
    static const char *const robot_tools[] = {"device.read_sensor", "mqtt.publish"};

    static const char *const mobile_tools[] = {"http.get", "device.read_sensor"};

    static const char *const adaptive_providers[] = {"llama.cpp"};
    static const char *const adaptive_connectors[] = {"mqtt"};
    static const char *const adaptive_tools[] = {
        "device.read_sensor", "http.get", "mqtt.publish",
        "preference.set", "preference.get", "feedback.record", "model.status"
    };

    static const config_profile_spec_t specs[] = {
        {
            "smart-camera", EAI_VARIANT_FRAMEWORK, EAI_MODE_LOCAL, NULL,
            smart_camera_providers, 1, NULL, 0, smart_camera_tools, 2, true, false
        },
        {
            "industrial-gateway", EAI_VARIANT_FRAMEWORK, EAI_MODE_LOCAL, NULL,
            ind_gw_providers, 2, ind_gw_connectors, 3, ind_gw_tools, 3, true, false
        },
        {
            "robot-controller", EAI_VARIANT_FRAMEWORK, EAI_MODE_LOCAL, NULL,
            robot_providers, 2, robot_connectors, 2, robot_tools, 2, true, false
        },
        {
            "mobile-edge", EAI_VARIANT_MIN, EAI_MODE_HYBRID, "llama.cpp",
            NULL, 0, NULL, 0, mobile_tools, 2, false, false
        },
        {
            "adaptive-edge", EAI_VARIANT_FRAMEWORK, EAI_MODE_HYBRID, NULL,
            adaptive_providers, 1, adaptive_connectors, 1, adaptive_tools, 7, true, true
        },
        {
            "bci-assistive", EAI_VARIANT_MIN, EAI_MODE_LOCAL, NULL,
            NULL, 0, NULL, 0, NULL, 0, true, false
        },
    };

    for (size_t i = 0; i < sizeof(specs) / sizeof(specs[0]); i++) {
        if (strcmp(profile_name, specs[i].name) == 0) {
            return &specs[i];
        }
    }
    return NULL;
}

eai_status_t eai_config_load_profile(eai_config_t *cfg, const char *profile_name)
{
    if (!cfg || !profile_name) return EAI_ERR_INVALID;
    if (!config_counts_valid(cfg)) return EAI_ERR_INVALID;

    const config_profile_spec_t *spec = find_profile_spec(profile_name);
    if (!spec) {
        EAI_LOG_WARN(LOG_MOD, "unknown profile: %s", profile_name);
        return EAI_ERR_NOT_FOUND;
    }

    /* Reset prior heap allocations and fields so reloading a profile onto an
     * existing context neither leaks memory nor retains stale entries. */
    eai_config_free(cfg);
    eai_config_init(cfg);

    cfg->variant = spec->variant;
    cfg->mode    = spec->mode;
    cfg->observability = spec->observability;

    eai_status_t st = EAI_OK;
    if (spec->single_provider) {
        st = config_set_single_provider(cfg, spec->single_provider);
    }
    if (st == EAI_OK && spec->provider_count > 0) {
        st = config_append_many(cfg->runtime_multi.providers,
                                &cfg->runtime_multi.provider_count,
                                EAI_CONFIG_MAX_PROVIDERS,
                                spec->providers, spec->provider_count);
    }
    if (st == EAI_OK && spec->connector_count > 0) {
        st = config_append_many(cfg->connectors,
                                &cfg->connector_count,
                                EAI_CONFIG_MAX_CONNECTORS,
                                spec->connectors, spec->connector_count);
    }
    if (st == EAI_OK && spec->tool_count > 0) {
        st = config_append_many(cfg->tools,
                                &cfg->tool_count,
                                EAI_CONFIG_MAX_TOOLS,
                                spec->tools, spec->tool_count);
    }
    if (st != EAI_OK) {
        eai_config_free(cfg);
        return st;
    }

    if (spec->has_adaptive) {
        cfg->adaptive.enable_learning = true;
        cfg->adaptive.enable_preferences = true;
        cfg->adaptive.learning_rate = 0.0001f;
        cfg->adaptive.lora_rank = 8;
        cfg->adaptive.preference_decay_days = 30.0f;
        cfg->adaptive.max_training_memory_mb = 512;
        cfg->adaptive.train_during_idle = true;
        cfg->adaptive.max_training_steps_per_cycle = 100;
    }

    EAI_LOG_INFO(LOG_MOD, "loaded profile: %s", spec->name);
    return EAI_OK;
}

void eai_config_dump(const eai_config_t *cfg)
{
    if (!cfg || !config_counts_valid(cfg)) return;
    const char *variant_str = cfg->variant == EAI_VARIANT_MIN ? "min" : "framework";
    const char *mode_str = cfg->mode == EAI_MODE_LOCAL ? "local"
                         : cfg->mode == EAI_MODE_CLOUD ? "cloud" : "hybrid";

    printf("EAI Config:\n");
    printf("  variant:        %s\n", variant_str);
    printf("  mode:           %s\n", mode_str);
    printf("  observability:  %s\n", cfg->observability ? "true" : "false");
    printf("  cloud_fallback: %s\n", cfg->policy.cloud_fallback ? "true" : "false");
    printf("  tools (%d):\n", cfg->tool_count);
    for (int i = 0; i < cfg->tool_count; i++)
        printf("    - %s\n", cfg->tools[i] ? cfg->tools[i] : "(null)");
    printf("  connectors (%d):\n", cfg->connector_count);
    for (int i = 0; i < cfg->connector_count; i++)
        printf("    - %s\n", cfg->connectors[i] ? cfg->connectors[i] : "(null)");
    printf("  adaptive:\n");
    printf("    learning:     %s\n", cfg->adaptive.enable_learning ? "true" : "false");
    printf("    preferences:  %s\n", cfg->adaptive.enable_preferences ? "true" : "false");
    printf("    lr:           %.6f\n", cfg->adaptive.learning_rate);
    printf("    lora_rank:    %d\n", cfg->adaptive.lora_rank);
    printf("    decay_days:   %.1f\n", cfg->adaptive.preference_decay_days);
    printf("    train_mem_mb: %u\n", cfg->adaptive.max_training_memory_mb);
    printf("    idle_train:   %s\n", cfg->adaptive.train_during_idle ? "true" : "false");
}

void eai_config_free(eai_config_t *cfg)
{
    if (!cfg) return;
    if (cfg->runtime_single.provider) {
        free((void *)cfg->runtime_single.provider);
        cfg->runtime_single.provider = NULL;
    }
    free_str_list(cfg->tools, &cfg->tool_count, EAI_CONFIG_MAX_TOOLS);
    free_str_list(cfg->connectors, &cfg->connector_count, EAI_CONFIG_MAX_CONNECTORS);
    free_str_list(cfg->runtime_multi.providers,
                  &cfg->runtime_multi.provider_count, EAI_CONFIG_MAX_PROVIDERS);
}
