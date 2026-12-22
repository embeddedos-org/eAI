// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_min/memory_lite.h"
#include "eai/log.h"
#include <string.h>
#include <stdio.h>
#include <time.h>

/* Process id for per-process temp file naming (mirrors common/src/adaptive.c). */
#if defined(_WIN32)
#  include <process.h>
#  define EAI_MEM_PID() ((long)_getpid())
#elif defined(__unix__) || defined(__linux__) || defined(__APPLE__) || defined(__ANDROID__)
#  include <unistd.h>
#  define EAI_MEM_PID() ((long)getpid())
#else
#  define EAI_MEM_PID() 0L
#endif

#define LOG_MOD "mem-lite"

static bool mem_lite_valid(const eai_mem_lite_t *mem)
{
    return mem && mem->count >= 0 && mem->count <= EAI_MEM_MAX_ENTRIES;
}

eai_status_t eai_mem_lite_init(eai_mem_lite_t *mem, const char *storage_path)
{
    if (!mem) return EAI_ERR_INVALID;
    memset(mem, 0, sizeof(*mem));
    mem->storage_path = storage_path;
    return EAI_OK;
}

eai_status_t eai_mem_lite_set(eai_mem_lite_t *mem, const char *key, const char *value,
                               bool persistent)
{
    if (!mem_lite_valid(mem) || !key || !value) return EAI_ERR_INVALID;

    /* Keys and values must fit without truncation, and record/field delimiters
     * ('=' in keys, '\n'/'\r' in keys or values) must not split key=value
     * lines on save/load. */
    if (strlen(key) >= EAI_MEM_KEY_MAX || strlen(value) >= EAI_MEM_VALUE_MAX)
        return EAI_ERR_INVALID;
    if (strchr(key, '=') || strchr(key, '\n') || strchr(key, '\r'))
        return EAI_ERR_INVALID;
    if (strchr(value, '\n') || strchr(value, '\r'))
        return EAI_ERR_INVALID;

    /* update existing entry */
    for (int i = 0; i < mem->count; i++) {
        if (strcmp(mem->entries[i].key, key) == 0) {
            strncpy(mem->entries[i].value, value, EAI_MEM_VALUE_MAX - 1);
            mem->entries[i].value[EAI_MEM_VALUE_MAX - 1] = '\0';
            mem->entries[i].timestamp = (uint64_t)time(NULL);
            mem->entries[i].persistent = persistent;
            return EAI_OK;
        }
    }

    /* add new entry */
    if (mem->count >= EAI_MEM_MAX_ENTRIES) {
        EAI_LOG_WARN(LOG_MOD, "memory full (%d entries), evicting oldest", mem->count);
        /* evict oldest non-persistent entry */
        int oldest = -1;
        uint64_t oldest_ts = UINT64_MAX;
        for (int i = 0; i < mem->count; i++) {
            if (!mem->entries[i].persistent && mem->entries[i].timestamp < oldest_ts) {
                oldest = i;
                oldest_ts = mem->entries[i].timestamp;
            }
        }
        if (oldest < 0) return EAI_ERR_NOMEM;
        /* shift entries */
        if (oldest < mem->count - 1) {
            memmove(&mem->entries[oldest], &mem->entries[oldest + 1],
                    (size_t)(mem->count - oldest - 1) * sizeof(eai_mem_entry_t));
        }
        mem->count--;
    }

    eai_mem_entry_t *e = &mem->entries[mem->count];
    strncpy(e->key, key, EAI_MEM_KEY_MAX - 1);
    e->key[EAI_MEM_KEY_MAX - 1] = '\0';
    strncpy(e->value, value, EAI_MEM_VALUE_MAX - 1);
    e->value[EAI_MEM_VALUE_MAX - 1] = '\0';
    e->timestamp  = (uint64_t)time(NULL);
    e->persistent = persistent;
    mem->count++;

    return EAI_OK;
}

const char *eai_mem_lite_get(const eai_mem_lite_t *mem, const char *key)
{
    if (!mem_lite_valid(mem) || !key) return NULL;
    for (int i = 0; i < mem->count; i++) {
        if (strcmp(mem->entries[i].key, key) == 0) {
            return mem->entries[i].value;
        }
    }
    return NULL;
}

eai_status_t eai_mem_lite_delete(eai_mem_lite_t *mem, const char *key)
{
    if (!mem_lite_valid(mem) || !key) return EAI_ERR_INVALID;
    for (int i = 0; i < mem->count; i++) {
        if (strcmp(mem->entries[i].key, key) == 0) {
            if (i < mem->count - 1) {
                memmove(&mem->entries[i], &mem->entries[i + 1],
                        (size_t)(mem->count - i - 1) * sizeof(eai_mem_entry_t));
            }
            mem->count--;
            return EAI_OK;
        }
    }
    return EAI_ERR_NOT_FOUND;
}

eai_status_t eai_mem_lite_save(const eai_mem_lite_t *mem)
{
    if (!mem_lite_valid(mem) || !mem->storage_path || mem->storage_path[0] == '\0')
        return EAI_ERR_INVALID;

    size_t path_len = strlen(mem->storage_path);
    char tmp_path[512];
    int tmp_len = snprintf(tmp_path, sizeof(tmp_path), "%s.%ld.tmp",
                           mem->storage_path, EAI_MEM_PID());
    if (path_len >= sizeof(tmp_path) || tmp_len < 0 || (size_t)tmp_len >= sizeof(tmp_path))
        return EAI_ERR_INVALID;

    FILE *fp = fopen(tmp_path, "w");
    if (!fp) return EAI_ERR_IO;

    for (int i = 0; i < mem->count; i++) {
        if (mem->entries[i].persistent) {
            if (fprintf(fp, "%s=%s\n", mem->entries[i].key, mem->entries[i].value) < 0) {
                fclose(fp);
                remove(tmp_path);
                return EAI_ERR_IO;
            }
        }
    }

    if (fflush(fp) != 0) {
        fclose(fp);
        remove(tmp_path);
        return EAI_ERR_IO;
    }
    if (fclose(fp) != 0) {
        remove(tmp_path);
        return EAI_ERR_IO;
    }

#if defined(_WIN32)
    /* rename() will not replace an existing file on Windows. */
    remove(mem->storage_path);
#endif
    if (rename(tmp_path, mem->storage_path) != 0) {
        remove(tmp_path);
        return EAI_ERR_IO;
    }

    EAI_LOG_INFO(LOG_MOD, "saved memory to %s", mem->storage_path);
    return EAI_OK;
}

/* Reads one line up to cap-1 bytes, draining the remainder on overflow and
 * flagging embedded NUL bytes as malformed. Returns false on EOF/error. */
static bool mem_lite_read_line(FILE *fp, char *buf, size_t cap,
                               size_t *out_len, bool *malformed)
{
    size_t n = 0;
    bool overflow = false;
    bool has_nul = false;
    int ch;

    while ((ch = fgetc(fp)) != EOF) {
        if (ch == '\n') break;
        if (ch == '\0') {
            has_nul = true;
            continue;
        }
        if (n + 1 < cap) {
            buf[n++] = (char)ch;
        } else {
            overflow = true;
        }
    }

    if (n == 0 && !overflow && !has_nul && ch == EOF)
        return false;

    buf[n] = '\0';
    *out_len = n;
    *malformed = overflow || has_nul;
    return true;
}

eai_status_t eai_mem_lite_load(eai_mem_lite_t *mem)
{
    if (!mem_lite_valid(mem) || !mem->storage_path || mem->storage_path[0] == '\0')
        return EAI_ERR_INVALID;

    FILE *fp = fopen(mem->storage_path, "r");
    if (!fp) return EAI_ERR_IO;

    /* Confirm the whole file is readable before mutating *mem (mirrors
     * common/src/adaptive.c) without allocating a second 76 KB store on stack. */
    char line[EAI_MEM_KEY_MAX + EAI_MEM_VALUE_MAX + 2];
    while (fgets(line, sizeof(line), fp) != NULL) { }
    if (ferror(fp)) {
        fclose(fp);
        return EAI_ERR_IO;
    }
    if (fseek(fp, 0L, SEEK_SET) != 0) {
        fclose(fp);
        return EAI_ERR_IO;
    }
    clearerr(fp);

    int skipped = 0;
    size_t len = 0;
    bool malformed = false;
    while (mem_lite_read_line(fp, line, sizeof(line), &len, &malformed)) {
        if (malformed) {
            skipped++;
            continue;
        }
        while (len > 0 && line[len - 1] == '\r') {
            line[--len] = '\0';
        }
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *val = eq + 1;

        if (eai_mem_lite_set(mem, line, val, true) != EAI_OK) {
            skipped++;
        }
    }

    if (ferror(fp)) {
        fclose(fp);
        return EAI_ERR_IO;
    }
    if (fclose(fp) != 0) return EAI_ERR_IO;
    if (skipped > 0) {
        EAI_LOG_WARN(LOG_MOD, "%s: %d record(s) rejected on load",
                     mem->storage_path, skipped);
    }
    EAI_LOG_INFO(LOG_MOD, "loaded memory from %s", mem->storage_path);
    return EAI_OK;
}

void eai_mem_lite_clear(eai_mem_lite_t *mem)
{
    if (!mem) return;
    mem->count = 0;
    memset(mem->entries, 0, sizeof(mem->entries));
}

int eai_mem_lite_count(const eai_mem_lite_t *mem)
{
    return mem_lite_valid(mem) ? mem->count : 0;
}
