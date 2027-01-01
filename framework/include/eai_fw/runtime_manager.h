// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_FW_RUNTIME_MANAGER_H
#define EAI_FW_RUNTIME_MANAGER_H

#include "eai/runtime_contract.h"

#define EAI_FW_MAX_RUNTIMES 8

typedef struct {
    eai_runtime_t runtimes[EAI_FW_MAX_RUNTIMES];
    int           count;
    int           active_index;
} eai_fw_runtime_manager_t;

eai_status_t eai_fw_rtmgr_init(eai_fw_runtime_manager_t *mgr);
/* Adds a runtime backend; returns EAI_ERR_INVALID if mgr is NULL or mgr->count
 * is outside [0, EAI_FW_MAX_RUNTIMES], or EAI_ERR_NOMEM if full. A NULL
 * ops->name is accepted and logged as "?". */
eai_status_t eai_fw_rtmgr_add(eai_fw_runtime_manager_t *mgr, const eai_runtime_ops_t *ops);
/* Loads a model into runtime[index]; returns EAI_ERR_INVALID if mgr->count is
 * outside [0, EAI_FW_MAX_RUNTIMES] or index is outside [0, mgr->count). */
eai_status_t eai_fw_rtmgr_load_model(eai_fw_runtime_manager_t *mgr, int index,
                                      const eai_model_manifest_t *manifest,
                                      const char *model_path);
/* Runs inference on runtime[index] (or active_index if index < 0); returns
 * EAI_ERR_INVALID if mgr->count or the selected index is out of range. */
eai_status_t eai_fw_rtmgr_infer(eai_fw_runtime_manager_t *mgr, int index,
                                 const eai_inference_input_t *in,
                                 eai_inference_output_t *out);
/* Selects active runtime[index]; returns EAI_ERR_INVALID if mgr->count or index
 * is out of range. Logs "?" if ops->name is NULL. */
eai_status_t eai_fw_rtmgr_select(eai_fw_runtime_manager_t *mgr, int index);
/* Unloads and shuts down registered runtimes, then resets count=0 and
 * active_index=-1. If mgr->count is outside [0, EAI_FW_MAX_RUNTIMES], skips
 * slot cleanup with a warning so uninitialized slots are not dereferenced. */
void         eai_fw_rtmgr_shutdown(eai_fw_runtime_manager_t *mgr);

#endif /* EAI_FW_RUNTIME_MANAGER_H */
