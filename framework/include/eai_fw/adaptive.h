// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_FW_ADAPTIVE_H
#define EAI_FW_ADAPTIVE_H

#include "eai/types.h"
#include "eai/adaptive.h"
#include "eai/runtime_contract.h"
#include "eai_fw/policy.h"

typedef struct {
    eai_preference_store_t *prefs;
    eai_feedback_buffer_t  *feedback;
    eai_training_buffer_t  *training;
    eai_runtime_t          *runtime;
    eai_fw_policy_t        *policy;
    eai_adaptive_config_t   config;
    uint32_t                cycles_run;
    float                   last_loss;
} eai_fw_adaptive_t;

eai_status_t eai_fw_adaptive_init(eai_fw_adaptive_t *adaptive,
                                   eai_runtime_t *runtime,
                                   eai_fw_policy_t *policy);
void         eai_fw_adaptive_shutdown(eai_fw_adaptive_t *adaptive);

bool         eai_fw_adaptive_should_train(const eai_fw_adaptive_t *adaptive,
                                           uint32_t available_ram_mb,
                                           float cpu_temp_c);
/**
 * @brief Run one bounded training batch up to @c max_training_steps_per_cycle steps.
 * @return EAI_OK on success (or no samples / 0 max steps), EAI_ERR_PERMISSION if
 *         @c adaptive->policy sets @c allow_on_device_learning = false,
 *         EAI_ERR_UNSUPPORTED if @c runtime lacks @c train_step, or EAI_ERR_INVALID.
 */
eai_status_t eai_fw_adaptive_run_training_cycle(eai_fw_adaptive_t *adaptive);
eai_status_t eai_fw_adaptive_update_preferences(eai_fw_adaptive_t *adaptive, float elapsed_days);

/**
 * @brief Record a feedback event (and positive training sample when score > 0.5).
 * @return EAI_OK on success, EAI_ERR_PERMISSION if @c adaptive->policy sets
 *         @c allow_on_device_learning = false, or EAI_ERR_INVALID / buffer error.
 */
eai_status_t eai_fw_adaptive_record_feedback(eai_fw_adaptive_t *adaptive,
                                              float score, const char *context,
                                              const char *input, const char *output);

#endif /* EAI_FW_ADAPTIVE_H */
