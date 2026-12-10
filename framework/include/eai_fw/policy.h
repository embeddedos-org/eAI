// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_FW_POLICY_H
#define EAI_FW_POLICY_H

#include "eai/types.h"

#define EAI_POLICY_MAX_RULES 32

typedef enum {
    EAI_POLICY_ALLOW,
    EAI_POLICY_DENY,
    EAI_POLICY_AUDIT,
} eai_policy_action_t;

typedef struct {
    const char        *subject;
    const char        *resource;
    const char        *operation;
    eai_policy_action_t action;
} eai_policy_rule_t;

typedef struct {
    eai_policy_rule_t rules[EAI_POLICY_MAX_RULES];
    int               rule_count;
    bool              cloud_fallback;
    bool              allow_external_tools;
    uint32_t          max_inference_ms;
    uint32_t          max_memory_mb;

    /* Adaptive policy knobs */
    bool              allow_on_device_learning;
    uint32_t          max_training_steps_per_cycle;
    uint32_t          user_data_retention_days;
    bool              allow_adapter_updates;
} eai_fw_policy_t;

/**
 * @brief Initialize @p policy with conservative defaults (@c allow_external_tools = false,
 *        @c cloud_fallback = false, @c allow_on_device_learning = true).
 * @return EAI_OK on success, or EAI_ERR_INVALID if @p policy is NULL.
 */
eai_status_t      eai_fw_policy_init(eai_fw_policy_t *policy);

/**
 * @brief Append a rule to @p policy (first-match-wins during evaluation).
 * @return EAI_OK on success, EAI_ERR_INVALID if pointers/fields are NULL, action is
 *         out of range, or @c rule_count < 0, or EAI_ERR_NOMEM when full.
 */
eai_status_t      eai_fw_policy_add_rule(eai_fw_policy_t *policy, const eai_policy_rule_t *rule);

/**
 * @brief Evaluate policy rules against (@p subject, @p resource, @p operation).
 *
 * Pattern @c "*" matches any value, including @c NULL attributes. Fails closed
 * (returns @c EAI_POLICY_DENY) if @c policy->rule_count is out of range
 * [0, EAI_POLICY_MAX_RULES]. Returns @c EAI_POLICY_ALLOW if @p policy is NULL or
 * no rule matches.
 */
eai_policy_action_t eai_fw_policy_check(const eai_fw_policy_t *policy,
                                         const char *subject,
                                         const char *resource,
                                         const char *operation);

/**
 * @brief Print active policy settings and rules to stdout (safe on NULL).
 */
void              eai_fw_policy_dump(const eai_fw_policy_t *policy);

#endif /* EAI_FW_POLICY_H */
