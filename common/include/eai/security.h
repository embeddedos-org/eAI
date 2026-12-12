// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_SECURITY_H
#define EAI_SECURITY_H

#include "eai/types.h"

#define EAI_PERM_MAX 32

typedef struct {
    const char *permissions[EAI_PERM_MAX];
    int         count;
} eai_permission_set_t;

typedef struct {
    const char         *identity;
    eai_permission_set_t granted;
} eai_security_ctx_t;

/**
 * @brief Initialize a security context with no granted permissions for @p identity.
 * @return EAI_OK on success, or EAI_ERR_INVALID if @p ctx or @p identity is NULL.
 */
eai_status_t eai_security_ctx_init(eai_security_ctx_t *ctx, const char *identity);

/**
 * @brief Grant @p permission (supports trailing @c '*' wildcard) to @p ctx.
 * @return EAI_OK on success, EAI_ERR_INVALID on NULL arguments or negative
 *         @c granted.count, or EAI_ERR_NOMEM if @c EAI_PERM_MAX is reached.
 */
eai_status_t eai_security_grant(eai_security_ctx_t *ctx, const char *permission);

/**
 * @brief Check whether @p ctx has been granted @p permission.
 * Fails closed (returns false) on NULL arguments or invalid @c granted.count.
 */
bool         eai_security_check(const eai_security_ctx_t *ctx, const char *permission);

/**
 * @brief Verify that @p ctx satisfies all @p count permissions in @p required_perms.
 * Fails closed (returns false) if @p ctx or @p required_perms is NULL, if @p count < 0,
 * or if any entry in @p required_perms is NULL or ungranted.
 */
bool         eai_security_check_tool(const eai_security_ctx_t *ctx,
                                     const char **required_perms, int count);

#endif /* EAI_SECURITY_H */
