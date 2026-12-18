// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_fw/memory.h"
#include "eai/log.h"
#include <string.h>
#include <stdio.h>
#include <time.h>

#define LOG_MOD "fw-mem"

eai_status_t eai_fw_mem_init(eai_fw_memory_t *mem, const char *storage_dir)
{
    if (!mem) return EAI_ERR_INVALID;
    memset(mem, 0, sizeof(*mem));
    mem->storage_dir = storage_dir;
    return EAI_OK;
}

eai_status_t eai_fw_mem_set(eai_fw_memory_t *mem, const char *ns, const char *key,
                             const char *value, uint32_t ttl_sec)
{
    if (!mem || !ns || !key || !value) return EAI_ERR_INVALID;

    size_t ns_len  = strlen(ns);
    size_t key_len = strlen(key);
    size_t val_len = strlen(value);

    /* Persist format is "ns|key|value\n" in fixed-size buffers; refuse empty
     * ns/key, oversized fields, or embedded record delimiters rather than
     * storing unreachable, truncated, or corrupted entries. */
    if (ns_len == 0 || ns_len >= EAI_FW_MEM_NS_MAX ||
        key_len == 0 || key_len >= EAI_FW_MEM_KEY_MAX ||
        val_len >= EAI_FW_MEM_VALUE_MAX) {
        return EAI_ERR_INVALID;
    }
    if (strcspn(ns, "|\n\r") != ns_len ||
        strcspn(key, "|\n\r") != key_len ||
        strcspn(value, "\n\r") != val_len) {
        return EAI_ERR_INVALID;
    }

    /* update existing */
    for (int i = 0; i < mem->count; i++) {
        if (strcmp(mem->entries[i].namespace_name, ns) == 0 &&
            strcmp(mem->entries[i].key, key) == 0) {
            strncpy(mem->entries[i].value, value, EAI_FW_MEM_VALUE_MAX - 1);
            mem->entries[i].value[EAI_FW_MEM_VALUE_MAX - 1] = '\0';
            mem->entries[i].timestamp = (uint64_t)time(NULL);
            mem->entries[i].ttl_sec = ttl_sec;
            mem->entries[i].persistent = (ttl_sec == 0);
            return EAI_OK;
        }
    }

    if (mem->count >= EAI_FW_MEM_MAX_ENTRIES) {
        int gc_count = eai_fw_mem_gc(mem);
        if (gc_count == 0) return EAI_ERR_NOMEM;
    }

    eai_fw_mem_entry_t *e = &mem->entries[mem->count];
    strncpy(e->namespace_name, ns, EAI_FW_MEM_NS_MAX - 1);
    e->namespace_name[EAI_FW_MEM_NS_MAX - 1] = '\0';
    strncpy(e->key, key, EAI_FW_MEM_KEY_MAX - 1);
    e->key[EAI_FW_MEM_KEY_MAX - 1] = '\0';
    strncpy(e->value, value, EAI_FW_MEM_VALUE_MAX - 1);
    e->value[EAI_FW_MEM_VALUE_MAX - 1] = '\0';
    e->timestamp = (uint64_t)time(NULL);
    e->ttl_sec = ttl_sec;
    e->persistent = (ttl_sec == 0);
    mem->count++;

    return EAI_OK;
}

const char *eai_fw_mem_get(const eai_fw_memory_t *mem, const char *ns, const char *key)
{
    if (!mem || !ns || !key) return NULL;
    uint64_t now = (uint64_t)time(NULL);

    for (int i = 0; i < mem->count; i++) {
        if (strcmp(mem->entries[i].namespace_name, ns) == 0 &&
            strcmp(mem->entries[i].key, key) == 0) {
            /* check expiry */
            if (mem->entries[i].ttl_sec > 0 &&
                now - mem->entries[i].timestamp > mem->entries[i].ttl_sec) {
                return NULL;
            }
            return mem->entries[i].value;
        }
    }
    return NULL;
}

eai_status_t eai_fw_mem_delete(eai_fw_memory_t *mem, const char *ns, const char *key)
{
    if (!mem || !ns || !key) return EAI_ERR_INVALID;
    for (int i = 0; i < mem->count; i++) {
        if (strcmp(mem->entries[i].namespace_name, ns) == 0 &&
            strcmp(mem->entries[i].key, key) == 0) {
            if (i < mem->count - 1) {
                memmove(&mem->entries[i], &mem->entries[i + 1],
                        (size_t)(mem->count - i - 1) * sizeof(eai_fw_mem_entry_t));
            }
            mem->count--;
            return EAI_OK;
        }
    }
    return EAI_ERR_NOT_FOUND;
}

int eai_fw_mem_gc(eai_fw_memory_t *mem)
{
    if (!mem) return 0;
    uint64_t now = (uint64_t)time(NULL);
    int removed = 0;

    /* One compacting pass: each survivor is copied at most once, to the next
     * free slot, so survivors keep their relative order. Shifting the tail
     * down once per expired entry instead cost O(expired * count) entry
     * copies; with 1024 entries of ~2.2 KB that reached hundreds of MB of
     * memmove in a single GC. */
    int w = 0;
    for (int r = 0; r < mem->count; r++) {
        if (mem->entries[r].ttl_sec > 0 &&
            now - mem->entries[r].timestamp > mem->entries[r].ttl_sec) {
            removed++;
            continue;
        }
        if (w != r)
            mem->entries[w] = mem->entries[r];
        w++;
    }
    mem->count = w;

    if (removed > 0)
        EAI_LOG_DEBUG(LOG_MOD, "GC removed %d expired entries", removed);
    return removed;
}

eai_status_t eai_fw_mem_save(const eai_fw_memory_t *mem)
{
    if (!mem || !mem->storage_dir) return EAI_ERR_INVALID;

    char path[512];
    snprintf(path, sizeof(path), "%s/memory.dat", mem->storage_dir);

    FILE *fp = fopen(path, "w");
    if (!fp) return EAI_ERR_IO;

    for (int i = 0; i < mem->count; i++) {
        if (mem->entries[i].persistent) {
            fprintf(fp, "%s|%s|%s\n",
                    mem->entries[i].namespace_name,
                    mem->entries[i].key,
                    mem->entries[i].value);
        }
    }

    fclose(fp);
    EAI_LOG_INFO(LOG_MOD, "saved memory to %s", path);
    return EAI_OK;
}

eai_status_t eai_fw_mem_load(eai_fw_memory_t *mem)
{
    if (!mem || !mem->storage_dir) return EAI_ERR_INVALID;

    char path[512];
    snprintf(path, sizeof(path), "%s/memory.dat", mem->storage_dir);

    FILE *fp = fopen(path, "r");
    if (!fp) return EAI_ERR_IO;

    int rejected = 0;
    char line[EAI_FW_MEM_NS_MAX + EAI_FW_MEM_KEY_MAX + EAI_FW_MEM_VALUE_MAX + 4];
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        if (len == sizeof(line) - 1 && line[len - 1] != '\n') {
            int ch;
            while ((ch = fgetc(fp)) != '\n' && ch != EOF) {}
            rejected++;
            continue;
        }
        if (line[0] == '\n' || (line[0] == '\r' && line[1] == '\n')) {
            continue;
        }
        if (len > 0 && line[len - 1] == '\n') {
            line[--len] = '\0';
        }
        if (len > 0 && line[len - 1] == '\r') {
            line[--len] = '\0';
        }

        const char *p1 = strchr(line, '|');
        if (!p1 || p1 == line) {
            rejected++;
            continue;
        }
        const char *p2 = strchr(p1 + 1, '|');
        if (!p2 || p2 == p1 + 1) {
            rejected++;
            continue;
        }

        size_t ns_len  = (size_t)(p1 - line);
        size_t key_len = (size_t)(p2 - (p1 + 1));
        const char *val_ptr = p2 + 1;
        size_t val_len = strlen(val_ptr);

        if (ns_len >= EAI_FW_MEM_NS_MAX ||
            key_len >= EAI_FW_MEM_KEY_MAX ||
            val_len >= EAI_FW_MEM_VALUE_MAX) {
            rejected++;
            continue;
        }

        char ns[EAI_FW_MEM_NS_MAX];
        char key[EAI_FW_MEM_KEY_MAX];
        char val[EAI_FW_MEM_VALUE_MAX];
        memcpy(ns, line, ns_len);
        ns[ns_len] = '\0';
        memcpy(key, p1 + 1, key_len);
        key[key_len] = '\0';
        memcpy(val, val_ptr, val_len + 1);

        if (eai_fw_mem_set(mem, ns, key, val, 0) != EAI_OK) {
            rejected++;
        }
    }

    fclose(fp);
    if (rejected > 0) {
        EAI_LOG_ERROR(LOG_MOD, "failed to load %d entries from %s", rejected, path);
        return EAI_ERR_FORMAT;
    }
    EAI_LOG_INFO(LOG_MOD, "loaded memory from %s", path);
    return EAI_OK;
}
