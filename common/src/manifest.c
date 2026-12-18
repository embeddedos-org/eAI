// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai/manifest.h"
#include "eai/log.h"
#include <string.h>
#include <stdio.h>
#include <ctype.h>

#define LOG_MOD "manifest"

/* Cheap necessary condition for sscanf(s, "<key>: ...", ...) to succeed: the
 * literal text before the format's first whitespace directive has to match s
 * exactly from its first character. Lets eai_manifest_load skip sscanf calls
 * that would fail anyway. */
#define MANIFEST_KEY_IS(s, key) (strncmp((s), (key), sizeof(key) - 1) == 0)

static const char *const k_kind_names[] = {
    "llm", "vision", "anomaly", "classification", "custom"
};
#define EAI_MODEL_KIND_COUNT ((int)(sizeof(k_kind_names) / sizeof(k_kind_names[0])))

static const char *const k_rt_names[] = {
    "llama.cpp", "onnx", "tflite", "custom"
};
#define EAI_RUNTIME_TYPE_COUNT ((int)(sizeof(k_rt_names) / sizeof(k_rt_names[0])))

eai_status_t eai_manifest_load(eai_model_manifest_t *m, const char *path)
{
    if (!m || !path) return EAI_ERR_INVALID;

    FILE *fp = fopen(path, "r");
    if (!fp) {
        EAI_LOG_ERROR(LOG_MOD, "cannot open manifest: %s", path);
        return EAI_ERR_IO;
    }

    memset(m, 0, sizeof(*m));

    char line[512];
    while (fgets(line, sizeof(line), fp)) {
        char val[256];
        if (MANIFEST_KEY_IS(line, "name:") &&
            sscanf(line, "name: %63s", m->name) == 1) continue;
        if (MANIFEST_KEY_IS(line, "version:") &&
            sscanf(line, "version: %15s", m->version) == 1) continue;
        if (MANIFEST_KEY_IS(line, "hash:") &&
            sscanf(line, "hash: %71s", m->hash) == 1) continue;

        if (MANIFEST_KEY_IS(line, "kind:") && sscanf(line, "kind: %255s", val) == 1) {
            if (strcmp(val, "llm") == 0)             m->kind = EAI_MODEL_LLM;
            else if (strcmp(val, "vision") == 0)      m->kind = EAI_MODEL_VISION;
            else if (strcmp(val, "anomaly") == 0)      m->kind = EAI_MODEL_ANOMALY;
            else if (strcmp(val, "classification") == 0) m->kind = EAI_MODEL_CLASSIFICATION;
            else m->kind = EAI_MODEL_CUSTOM;
        }
        if (MANIFEST_KEY_IS(line, "runtime:") && sscanf(line, "runtime: %255s", val) == 1) {
            if (strcmp(val, "llama.cpp") == 0)     m->runtime = EAI_RUNTIME_LLAMA_CPP;
            else if (strcmp(val, "onnx") == 0)     m->runtime = EAI_RUNTIME_ONNX;
            else if (strcmp(val, "tflite") == 0)   m->runtime = EAI_RUNTIME_TFLITE;
            else m->runtime = EAI_RUNTIME_CUSTOM;
        }

        /* These formats start with a whitespace directive, which skips any
         * run of isspace() characters before the key. */
        const char *key = line;
        while (isspace((unsigned char)*key)) key++;
        uint32_t uval;
        if (MANIFEST_KEY_IS(key, "ram_mb:") &&
            sscanf(line, " ram_mb: %u", &uval) == 1) m->footprint.ram_mb = uval;
        if (MANIFEST_KEY_IS(key, "storage_mb:") &&
            sscanf(line, " storage_mb: %u", &uval) == 1) m->footprint.storage_mb = uval;
    }

    fclose(fp);
    EAI_LOG_INFO(LOG_MOD, "loaded manifest: %s (%s)", m->name, m->version);
    return EAI_OK;
}

eai_status_t eai_manifest_validate(const eai_model_manifest_t *m)
{
    if (!m) return EAI_ERR_INVALID;
    if (m->name[0] == '\0') {
        EAI_LOG_ERROR(LOG_MOD, "manifest missing name");
        return EAI_ERR_INVALID;
    }
    if (m->version[0] == '\0') {
        EAI_LOG_ERROR(LOG_MOD, "manifest missing version");
        return EAI_ERR_INVALID;
    }
    if ((int)m->kind < 0 || (int)m->kind >= EAI_MODEL_KIND_COUNT) {
        EAI_LOG_ERROR(LOG_MOD, "manifest invalid kind: %d", (int)m->kind);
        return EAI_ERR_INVALID;
    }
    if ((int)m->runtime < 0 || (int)m->runtime >= EAI_RUNTIME_TYPE_COUNT) {
        EAI_LOG_ERROR(LOG_MOD, "manifest invalid runtime: %d", (int)m->runtime);
        return EAI_ERR_INVALID;
    }
    if (m->input_count < 0 || m->input_count > EAI_MANIFEST_MAX_INPUTS ||
        m->output_count < 0 || m->output_count > EAI_MANIFEST_MAX_OUTPUTS ||
        m->compat_arch_count < 0 || m->compat_arch_count > EAI_MANIFEST_MAX_ARCH) {
        EAI_LOG_ERROR(LOG_MOD, "manifest count out of range");
        return EAI_ERR_INVALID;
    }
    if (m->footprint.ram_mb == 0) {
        EAI_LOG_WARN(LOG_MOD, "manifest missing RAM footprint");
    }
    return EAI_OK;
}

void eai_manifest_print(const eai_model_manifest_t *m)
{
    if (!m) return;

    const char *kind_str = ((int)m->kind >= 0 && (int)m->kind < EAI_MODEL_KIND_COUNT)
        ? k_kind_names[m->kind] : "unknown";
    const char *rt_str = ((int)m->runtime >= 0 && (int)m->runtime < EAI_RUNTIME_TYPE_COUNT)
        ? k_rt_names[m->runtime] : "unknown";

    printf("Model Manifest:\n");
    printf("  name:       %s\n", m->name);
    printf("  kind:       %s\n", kind_str);
    printf("  runtime:    %s\n", rt_str);
    printf("  version:    %s\n", m->version);
    printf("  RAM:        %u MB\n", m->footprint.ram_mb);
    printf("  storage:    %u MB\n", m->footprint.storage_mb);
    if (m->hash[0]) printf("  hash:       %s\n", m->hash);
}
