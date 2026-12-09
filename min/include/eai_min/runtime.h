// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_MIN_RUNTIME_H
#define EAI_MIN_RUNTIME_H

#include "eai/runtime_contract.h"

typedef struct {
    eai_runtime_t        base;
    const char          *model_path;
    uint32_t             max_tokens;
    float                temperature;
    bool                 initialized;
} eai_min_runtime_t;

/**
 * @brief Initialize an EAI-Min runtime instance with a backend selected by @p type.
 * @return EAI_OK on success, EAI_ERR_INVALID if @p rt is NULL, or the backend
 *         @c ops->init() status on initialization failure.
 */
eai_status_t eai_min_runtime_create(eai_min_runtime_t *rt, eai_runtime_type_t type);

/**
 * @brief Load (or reload) a model into an initialized runtime.
 *
 * Unloads any previously loaded model before loading the new model. Updates
 * @c rt->model_path to @p model_path on EAI_OK; clears @c rt->model_path to
 * NULL if the runtime is left unloaded (@c !rt->base.loaded) after an error,
 * and preserves it if the previous model could not be unloaded. Note that
 * @p model_path is borrowed (not copied) for the lifetime of the loaded runtime;
 * @p manifest is copied by value.
 *
 * @return EAI_OK on success, EAI_ERR_INVALID if arguments are NULL/uninitialized,
 *         or a backend error code.
 */
eai_status_t eai_min_runtime_load(eai_min_runtime_t *rt, const char *model_path,
                                   const eai_model_manifest_t *manifest);

/**
 * @brief Run text inference and write a NUL-terminated response into @p output.
 *
 * Copies at most @c output_size - 1 bytes (and at most @c sizeof(out.text) - 1)
 * followed by @c '\\0'. Truncation is silent and still returns @c EAI_OK (with
 * @c output_size == 1, writes only @c '\\0'). When a backend error occurs after
 * argument checks pass, sets @c output[0] = '\\0'.
 *
 * @return EAI_OK on success, EAI_ERR_INVALID if @p rt, @p prompt, or @p output
 *         is NULL or @p output_size is 0, EAI_ERR_RUNTIME if the runtime is
 *         not initialized/loaded, or the backend status on inference failure.
 */
eai_status_t eai_min_runtime_infer(eai_min_runtime_t *rt,
                                    const char *prompt,
                                    char *output, size_t output_size);

/**
 * @brief Unload any active model and shut down @p rt (safe on NULL).
 */
void         eai_min_runtime_destroy(eai_min_runtime_t *rt);

/* Built-in runtime backends */
extern const eai_runtime_ops_t eai_runtime_stub_ops;

#ifdef EAI_LLAMA_CPP_ENABLED
extern const eai_runtime_ops_t eai_runtime_llama_ops;
#endif


#endif /* EAI_MIN_RUNTIME_H */
