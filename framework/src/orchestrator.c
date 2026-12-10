// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_fw/orchestrator.h"
#include "eai_fw/adaptive.h"
#include "eai/log.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define LOG_MOD "fw-orch"

eai_status_t eai_fw_orch_init(eai_fw_orchestrator_t *orch,
                               eai_fw_runtime_manager_t *rt_mgr,
                               eai_tool_registry_t *tools,
                               eai_fw_connector_mgr_t *connectors,
                               eai_fw_policy_t *policy)
{
    if (!orch || !policy) return EAI_ERR_INVALID;
    memset(orch, 0, sizeof(*orch));
    orch->rt_mgr     = rt_mgr;
    orch->tools      = tools;
    orch->connectors = connectors;
    orch->policy     = policy;
    orch->adaptive   = NULL;
    orch->state      = EAI_ORCH_IDLE;
    orch->current_step = 0;
    return EAI_OK;
}

static bool wf_step_count_valid(const eai_workflow_t *wf)
{
    return wf && wf->step_count >= 0 && wf->step_count <= EAI_FW_MAX_WORKFLOW_STEPS;
}

eai_status_t eai_fw_orch_load_workflow(eai_fw_orchestrator_t *orch, eai_workflow_t *wf)
{
    if (!orch || !wf_step_count_valid(wf)) return EAI_ERR_INVALID;
    orch->active_workflow = wf;
    orch->current_step = 0;
    orch->state = EAI_ORCH_IDLE;
    EAI_LOG_INFO(LOG_MOD, "loaded workflow: %s (%d steps)",
                 wf->name ? wf->name : "(unnamed)", wf->step_count);
    return EAI_OK;
}

static eai_status_t exec_step(eai_fw_orchestrator_t *orch, const eai_workflow_step_t *step)
{
    if (!step || step->param_count < 0 || step->param_count > EAI_FW_MAX_STEP_PARAMS) {
        return EAI_ERR_INVALID;
    }

    const char *step_name = step->name ? step->name : "(unnamed)";
    EAI_LOG_DEBUG(LOG_MOD, "executing step: %s (type=%d)", step_name, step->type);

    /* Fail closed if no policy is attached. */
    if (!orch->policy) {
        EAI_LOG_WARN(LOG_MOD, "no policy configured, denying step: %s", step_name);
        return EAI_ERR_PERMISSION;
    }

    const char *subject = "orchestrator";
    const char *op = "exec";
    eai_policy_action_t act = eai_fw_policy_check(orch->policy, subject, step->target, op);
    if (act == EAI_POLICY_DENY) {
        EAI_LOG_WARN(LOG_MOD, "policy denied step: %s -> %s",
                     step_name, step->target ? step->target : "(null)");
        return EAI_ERR_PERMISSION;
    }

    if ((step->type == EAI_STEP_LEARN ||
         step->type == EAI_STEP_FEEDBACK ||
         step->type == EAI_STEP_PREFERENCE) &&
        !orch->policy->allow_on_device_learning) {
        EAI_LOG_WARN(LOG_MOD, "policy blocked adaptive step: %s", step_name);
        return EAI_ERR_PERMISSION;
    }

    switch (step->type) {
    case EAI_STEP_INFER: {
        if (!orch->rt_mgr) return EAI_ERR_INVALID;
        eai_inference_input_t in = {0};
        for (int i = 0; i < step->param_count; i++) {
            if (step->params[i].key && step->params[i].value &&
                strcmp(step->params[i].key, "text") == 0) {
                in.text = step->params[i].value;
                in.text_len = strlen(step->params[i].value);
            }
        }
        eai_inference_output_t out = {0};
        return eai_fw_rtmgr_infer(orch->rt_mgr, -1, &in, &out);
    }

    case EAI_STEP_TOOL_CALL: {
        if (!orch->tools || !step->target) return EAI_ERR_INVALID;
        if (!orch->policy->allow_external_tools) {
            EAI_LOG_WARN(LOG_MOD, "policy blocked external tool call: %s", step->target);
            return EAI_ERR_PERMISSION;
        }
        eai_tool_t *tool = eai_tool_find(orch->tools, step->target);
        if (!tool) return EAI_ERR_NOT_FOUND;
        eai_tool_result_t result;
        return eai_tool_exec(tool, step->params, step->param_count, &result);
    }

    case EAI_STEP_CONNECTOR_READ: {
        if (!orch->connectors || !step->target) return EAI_ERR_INVALID;
        eai_fw_connector_t *conn = eai_fw_conn_find(orch->connectors, step->target);
        if (!conn || !conn->ops->read) return EAI_ERR_NOT_FOUND;
        char buf[EAI_CONNECTOR_BUF_MAX];
        size_t bytes_read = 0;
        const char *addr = NULL;
        for (int i = 0; i < step->param_count; i++) {
            if (step->params[i].key && step->params[i].value &&
                strcmp(step->params[i].key, "address") == 0) {
                addr = step->params[i].value;
            }
        }
        return conn->ops->read(conn, addr, buf, sizeof(buf), &bytes_read);
    }

    case EAI_STEP_CONNECTOR_WRITE: {
        if (!orch->connectors || !step->target) return EAI_ERR_INVALID;
        eai_fw_connector_t *conn = eai_fw_conn_find(orch->connectors, step->target);
        if (!conn || !conn->ops->write) return EAI_ERR_NOT_FOUND;
        const char *addr = NULL, *data = NULL;
        for (int i = 0; i < step->param_count; i++) {
            if (!step->params[i].key || !step->params[i].value) continue;
            if (strcmp(step->params[i].key, "address") == 0) addr = step->params[i].value;
            if (strcmp(step->params[i].key, "data") == 0)    data = step->params[i].value;
        }
        return conn->ops->write(conn, addr, data, data ? strlen(data) : 0);
    }

    case EAI_STEP_DELAY:
        EAI_LOG_DEBUG(LOG_MOD, "delay step (no-op in sync mode)");
        return EAI_OK;

    case EAI_STEP_CONDITION:
        EAI_LOG_DEBUG(LOG_MOD, "condition step (defaulting to success path)");
        return EAI_OK;

    case EAI_STEP_LEARN: {
        if (!orch->adaptive) {
            EAI_LOG_WARN(LOG_MOD, "learn step skipped — no adaptive engine");
            return EAI_OK;
        }
        return eai_fw_adaptive_run_training_cycle((eai_fw_adaptive_t *)orch->adaptive);
    }

    case EAI_STEP_FEEDBACK: {
        if (!orch->adaptive) return EAI_OK;
        const char *score_str = NULL;
        const char *context = NULL;
        for (int i = 0; i < step->param_count; i++) {
            if (!step->params[i].key || !step->params[i].value) continue;
            if (strcmp(step->params[i].key, "score") == 0) score_str = step->params[i].value;
            if (strcmp(step->params[i].key, "context") == 0) context = step->params[i].value;
        }
        float score = score_str ? (float)atof(score_str) : 0.0f;
        return eai_fw_adaptive_record_feedback((eai_fw_adaptive_t *)orch->adaptive,
                                                score, context, NULL, NULL);
    }

    case EAI_STEP_PREFERENCE: {
        if (!orch->adaptive) return EAI_OK;
        eai_fw_adaptive_t *a = (eai_fw_adaptive_t *)orch->adaptive;
        const char *key = NULL, *value = NULL;
        for (int i = 0; i < step->param_count; i++) {
            if (!step->params[i].key || !step->params[i].value) continue;
            if (strcmp(step->params[i].key, "key") == 0)   key = step->params[i].value;
            if (strcmp(step->params[i].key, "value") == 0) value = step->params[i].value;
        }
        if (key && value && a->prefs) {
            return eai_pref_set(a->prefs, key, value, EAI_PREF_STRING, 0.8f);
        }
        return EAI_OK;
    }

    default:
        return EAI_ERR_UNSUPPORTED;
    }
}

eai_status_t eai_fw_orch_step(eai_fw_orchestrator_t *orch)
{
    if (!orch || !wf_step_count_valid(orch->active_workflow)) return EAI_ERR_INVALID;
    if (orch->current_step < 0) {
        orch->state = EAI_ORCH_ERROR;
        return EAI_ERR_INVALID;
    }
    if (orch->current_step >= orch->active_workflow->step_count) {
        orch->state = EAI_ORCH_IDLE;
        return EAI_OK;
    }

    const eai_workflow_step_t *step = &orch->active_workflow->steps[orch->current_step];
    eai_status_t s = exec_step(orch, step);

    /* A step callback may have reset the orchestrator, clearing active_workflow. */
    if (!orch->active_workflow) {
        return s;
    }

    if (s == EAI_OK) {
        orch->current_step = step->next_on_success >= 0
            ? step->next_on_success
            : orch->current_step + 1;
    } else {
        if (step->next_on_failure >= 0) {
            orch->current_step = step->next_on_failure;
        } else {
            orch->state = EAI_ORCH_ERROR;
            return s;
        }
    }

    return EAI_OK;
}

static eai_status_t run_workflow_loop(eai_fw_orchestrator_t *orch)
{
    while (orch->state == EAI_ORCH_RUNNING &&
           orch->active_workflow != NULL &&
           orch->current_step >= 0 &&
           orch->current_step < orch->active_workflow->step_count) {
        eai_status_t s = eai_fw_orch_step(orch);
        if (s != EAI_OK) {
            EAI_LOG_ERROR(LOG_MOD, "workflow failed at step %d", orch->current_step);
            return s;
        }
    }

    if (orch->state == EAI_ORCH_PAUSED) {
        return EAI_OK;
    }

    if (orch->state == EAI_ORCH_RUNNING) {
        const char *wf_name = (orch->active_workflow && orch->active_workflow->name)
            ? orch->active_workflow->name : "(unnamed)";
        orch->state = EAI_ORCH_IDLE;
        EAI_LOG_INFO(LOG_MOD, "workflow completed: %s", wf_name);
    }
    return EAI_OK;
}

eai_status_t eai_fw_orch_run(eai_fw_orchestrator_t *orch)
{
    if (!orch || !wf_step_count_valid(orch->active_workflow)) return EAI_ERR_INVALID;

    orch->state = EAI_ORCH_RUNNING;
    orch->current_step = 0;

    EAI_LOG_INFO(LOG_MOD, "running workflow: %s",
                 orch->active_workflow->name ? orch->active_workflow->name : "(unnamed)");

    return run_workflow_loop(orch);
}

eai_status_t eai_fw_orch_pause(eai_fw_orchestrator_t *orch)
{
    if (!orch || orch->state != EAI_ORCH_RUNNING) return EAI_ERR_INVALID;
    orch->state = EAI_ORCH_PAUSED;
    EAI_LOG_INFO(LOG_MOD, "workflow paused at step %d", orch->current_step);
    return EAI_OK;
}

eai_status_t eai_fw_orch_resume(eai_fw_orchestrator_t *orch)
{
    if (!orch || orch->state != EAI_ORCH_PAUSED ||
        !wf_step_count_valid(orch->active_workflow)) {
        return EAI_ERR_INVALID;
    }
    orch->state = EAI_ORCH_RUNNING;
    EAI_LOG_INFO(LOG_MOD, "workflow resumed at step %d", orch->current_step);

    return run_workflow_loop(orch);
}

void eai_fw_orch_reset(eai_fw_orchestrator_t *orch)
{
    if (!orch) return;
    orch->active_workflow = NULL;
    orch->current_step = 0;
    orch->state = EAI_ORCH_IDLE;
}
