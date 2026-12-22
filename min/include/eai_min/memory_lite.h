// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_MIN_MEMORY_LITE_H
#define EAI_MIN_MEMORY_LITE_H

#include "eai/types.h"

#define EAI_MEM_MAX_ENTRIES 128
#define EAI_MEM_KEY_MAX     64
#define EAI_MEM_VALUE_MAX   512

typedef struct {
    char     key[EAI_MEM_KEY_MAX];
    char     value[EAI_MEM_VALUE_MAX];
    uint64_t timestamp;
    bool     persistent;
} eai_mem_entry_t;

typedef struct {
    eai_mem_entry_t entries[EAI_MEM_MAX_ENTRIES];
    int             count;
    const char     *storage_path;  /* for persistent entries */
} eai_mem_lite_t;

eai_status_t eai_mem_lite_init(eai_mem_lite_t *mem, const char *storage_path);
/* Keys must be < EAI_MEM_KEY_MAX bytes and must not contain '=', '\n', or '\r';
 * values must be < EAI_MEM_VALUE_MAX bytes and must not contain '\n' or '\r'.
 * Invalid arguments or corrupted store bounds return EAI_ERR_INVALID. */
eai_status_t eai_mem_lite_set(eai_mem_lite_t *mem, const char *key, const char *value, bool persistent);
const char  *eai_mem_lite_get(const eai_mem_lite_t *mem, const char *key);
eai_status_t eai_mem_lite_delete(eai_mem_lite_t *mem, const char *key);
/* Persists persistent entries via a per-process temporary file renamed over
 * storage_path; returns EAI_ERR_INVALID on empty/over-long path or EAI_ERR_IO
 * on open/write/flush/close/rename failure. */
eai_status_t eai_mem_lite_save(const eai_mem_lite_t *mem);
/* Loads key=value entries from storage_path after verifying the file is fully
 * readable. Drains over-long lines and lines containing embedded NUL bytes,
 * strips CRLF endings, logs a warning if any records are rejected/skipped
 * (e.g. store full with persistent entries), returns EAI_OK on partial load,
 * and returns EAI_ERR_IO on open/read/seek/close error. */
eai_status_t eai_mem_lite_load(eai_mem_lite_t *mem);
void         eai_mem_lite_clear(eai_mem_lite_t *mem);
/* Returns the number of stored entries, or 0 if mem is empty or invalid. */
int          eai_mem_lite_count(const eai_mem_lite_t *mem);

#endif /* EAI_MIN_MEMORY_LITE_H */
