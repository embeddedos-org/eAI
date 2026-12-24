// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_fw/runtime_manager.h"
#include "eai/log.h"
#include <string.h>

#define LOG_MOD "fw-rtmgr"

static bool rtmgr_valid_count(const eai_fw_runtime_manager_t *mgr)
{
    return mgr && mgr->count >= 0 && mgr->count <= EAI_FW_MAX_RUNTIMES;
}

static bool rtmgr_valid_index(const eai_fw_runtime_manager_t *mgr, int index)
{
    return rtmgr_valid_count(mgr) && index >= 0 && index < mgr->count;
}

eai_status_t eai_fw_rtmgr_init(eai_fw_runtime_manager_t *mgr)
{
    if (!mgr) return EAI_ERR_INVALID;
    memset(mgr, 0, sizeof(*mgr));
    mgr->active_index = -1;
    return EAI_OK;
}

eai_status_t eai_fw_rtmgr_add(eai_fw_runtime_manager_t *mgr, const eai_runtime_ops_t *ops)
{
    if (!rtmgr_valid_count(mgr) || !ops) return EAI_ERR_INVALID;
    if (mgr->count >= EAI_FW_MAX_RUNTIMES) return EAI_ERR_NOMEM;

    eai_runtime_t *rt = &mgr->runtimes[mgr->count];
    eai_status_t s = eai_runtime_init(rt, ops);
    if (s != EAI_OK) return s;

    EAI_LOG_INFO(LOG_MOD, "added runtime [%d]: %s", mgr->count, ops->name ? ops->name : "?");
    mgr->count++;

    if (mgr->active_index < 0) mgr->active_index = 0;
    return EAI_OK;
}

eai_status_t eai_fw_rtmgr_load_model(eai_fw_runtime_manager_t *mgr, int index,
                                      const eai_model_manifest_t *manifest,
                                      const char *model_path)
{
    if (!rtmgr_valid_index(mgr, index)) return EAI_ERR_INVALID;
    return eai_runtime_load(&mgr->runtimes[index], manifest, model_path);
}

eai_status_t eai_fw_rtmgr_infer(eai_fw_runtime_manager_t *mgr, int index,
                                 const eai_inference_input_t *in,
                                 eai_inference_output_t *out)
{
    if (!rtmgr_valid_count(mgr)) return EAI_ERR_INVALID;
    int idx = index >= 0 ? index : mgr->active_index;
    if (!rtmgr_valid_index(mgr, idx)) return EAI_ERR_INVALID;

    return eai_runtime_infer(&mgr->runtimes[idx], in, out);
}

eai_status_t eai_fw_rtmgr_select(eai_fw_runtime_manager_t *mgr, int index)
{
    if (!rtmgr_valid_index(mgr, index)) return EAI_ERR_INVALID;
    mgr->active_index = index;
    const eai_runtime_ops_t *ops = mgr->runtimes[index].ops;
    EAI_LOG_INFO(LOG_MOD, "selected runtime [%d]: %s", index,
                 (ops && ops->name) ? ops->name : "?");
    return EAI_OK;
}

void eai_fw_rtmgr_shutdown(eai_fw_runtime_manager_t *mgr)
{
    if (!mgr) return;
    int n = mgr->count;
    if (n < 0 || n > EAI_FW_MAX_RUNTIMES) {
        int clamped = (n < 0) ? 0 : EAI_FW_MAX_RUNTIMES;
        EAI_LOG_WARN(LOG_MOD, "corrupted runtime count %d clamped to %d on shutdown",
                     n, clamped);
        n = clamped;
    }
    for (int i = 0; i < n; i++) {
        if (mgr->runtimes[i].loaded) {
            eai_status_t s = eai_runtime_unload(&mgr->runtimes[i]);
            if (s != EAI_OK) {
                EAI_LOG_WARN(LOG_MOD, "runtime [%d] unload failed during shutdown: %s",
                             i, eai_status_str(s));
            }
        }
        eai_runtime_shutdown(&mgr->runtimes[i]);
    }
    mgr->count = 0;
    mgr->active_index = -1;
    EAI_LOG_INFO(LOG_MOD, "all runtimes shut down");
}
