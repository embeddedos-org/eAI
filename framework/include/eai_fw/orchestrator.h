// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_FW_ORCHESTRATOR_H
#define EAI_FW_ORCHESTRATOR_H

#include "eai/types.h"
#include "eai/tool.h"
#include "eai_fw/runtime_manager.h"
#include "eai_fw/connector.h"
#include "eai_fw/policy.h"

#define EAI_FW_MAX_WORKFLOW_STEPS 32
#define EAI_FW_MAX_STEP_PARAMS    8

typedef enum {
    EAI_STEP_INFER,
    EAI_STEP_TOOL_CALL,
    EAI_STEP_CONNECTOR_READ,
    EAI_STEP_CONNECTOR_WRITE,
    EAI_STEP_CONDITION,
    EAI_STEP_DELAY,
    EAI_STEP_LEARN,
    EAI_STEP_FEEDBACK,
    EAI_STEP_PREFERENCE,
} eai_step_type_t;

typedef struct {
    eai_step_type_t type;
    const char     *name;
    const char     *target;
    eai_kv_t        params[EAI_FW_MAX_STEP_PARAMS];
    int             param_count;
    int             next_on_success;
    int             next_on_failure;
} eai_workflow_step_t;

typedef struct {
    const char         *name;
    eai_workflow_step_t steps[EAI_FW_MAX_WORKFLOW_STEPS];
    int                 step_count;
    bool                repeat;
    uint32_t            interval_ms;
} eai_workflow_t;

typedef enum {
    EAI_ORCH_IDLE,
    EAI_ORCH_RUNNING,
    EAI_ORCH_PAUSED,
    EAI_ORCH_ERROR,
} eai_orch_state_t;

typedef struct {
    eai_fw_runtime_manager_t *rt_mgr;
    eai_tool_registry_t      *tools;
    eai_fw_connector_mgr_t   *connectors;
    eai_fw_policy_t          *policy;
    void                     *adaptive;
    eai_workflow_t           *active_workflow;
    int                       current_step;
    eai_orch_state_t          state;
} eai_fw_orchestrator_t;

/**
 * @brief Initialize an orchestrator context in @c EAI_ORCH_IDLE state.
 * @param policy Required policy context (non-NULL); passing NULL fails with @c EAI_ERR_INVALID.
 */
eai_status_t eai_fw_orch_init(eai_fw_orchestrator_t *orch,
                               eai_fw_runtime_manager_t *rt_mgr,
                               eai_tool_registry_t *tools,
                               eai_fw_connector_mgr_t *connectors,
                               eai_fw_policy_t *policy);

/**
 * @brief Attach workflow @p wf to @p orch and reset step index and state to IDLE.
 * @return EAI_OK on success, or EAI_ERR_INVALID if @p wf->step_count is outside
 *         [0, EAI_FW_MAX_WORKFLOW_STEPS].
 */
eai_status_t eai_fw_orch_load_workflow(eai_fw_orchestrator_t *orch, eai_workflow_t *wf);

/**
 * @brief Execute the loaded workflow from step 0 until completion, pause, reset, or error.
 *
 * Returns EAI_OK while preserving @c EAI_ORCH_PAUSED when a step callback invokes
 * eai_fw_orch_pause(), and returns the last step status cleanly without dereferencing
 * @c active_workflow when a step callback invokes eai_fw_orch_reset(). Fails closed
 * (@c EAI_ERR_PERMISSION) if @c orch->policy is NULL; enforces policy rules as well as
 * @c policy->allow_external_tools for EAI_STEP_TOOL_CALL and @c policy->allow_on_device_learning
 * for EAI_STEP_LEARN, EAI_STEP_FEEDBACK, and EAI_STEP_PREFERENCE.
 */
eai_status_t eai_fw_orch_run(eai_fw_orchestrator_t *orch);

/**
 * @brief Execute one step at @c orch->current_step and advance or branch.
 */
eai_status_t eai_fw_orch_step(eai_fw_orchestrator_t *orch);

/**
 * @brief Pause a currently running workflow; only succeeds in @c EAI_ORCH_RUNNING state.
 */
eai_status_t eai_fw_orch_pause(eai_fw_orchestrator_t *orch);

/**
 * @brief Resume a paused workflow from @c orch->current_step.
 */
eai_status_t eai_fw_orch_resume(eai_fw_orchestrator_t *orch);

/**
 * @brief Clear @c active_workflow and return @p orch to @c EAI_ORCH_IDLE at step 0.
 */
void         eai_fw_orch_reset(eai_fw_orchestrator_t *orch);

#endif /* EAI_FW_ORCHESTRATOR_H */
