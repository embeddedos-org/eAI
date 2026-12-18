// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai/security.h"
#include "eai/log.h"
#include <string.h>

#define LOG_MOD "security"

eai_status_t eai_security_ctx_init(eai_security_ctx_t *ctx, const char *identity)
{
    if (!ctx || !identity) return EAI_ERR_INVALID;
    memset(ctx, 0, sizeof(*ctx));
    ctx->identity = identity;
    ctx->granted.count = 0;
    return EAI_OK;
}

eai_status_t eai_security_grant(eai_security_ctx_t *ctx, const char *permission)
{
    if (!ctx || !permission) return EAI_ERR_INVALID;
    if (ctx->granted.count < 0) return EAI_ERR_INVALID;

    const char *id = ctx->identity ? ctx->identity : "(null)";
    if (ctx->granted.count >= EAI_PERM_MAX) {
        EAI_LOG_ERROR(LOG_MOD, "permission set full for %s", id);
        return EAI_ERR_NOMEM;
    }

    /* check duplicate */
    for (int i = 0; i < ctx->granted.count; i++) {
        if (ctx->granted.permissions[i] &&
            strcmp(ctx->granted.permissions[i], permission) == 0) {
            return EAI_OK;
        }
    }

    ctx->granted.permissions[ctx->granted.count++] = permission;
    EAI_LOG_DEBUG(LOG_MOD, "granted '%s' to %s", permission, id);
    return EAI_OK;
}

bool eai_security_check(const eai_security_ctx_t *ctx, const char *permission)
{
    if (!ctx || !permission) return false;
    if (ctx->granted.count < 0 || ctx->granted.count > EAI_PERM_MAX) return false;

    for (int i = 0; i < ctx->granted.count; i++) {
        const char *granted = ctx->granted.permissions[i];
        if (!granted) continue;
        /* One walk over the common prefix decides both cases. */
        size_t n = 0;
        while (granted[n] != '\0' && granted[n] == permission[n]) n++;
        /* exact match */
        if (granted[n] == permission[n])
            return true;
        /* wildcard: "sensor:*" matches "sensor:read". The granted string
         * must be longer than 1 and end in '*', and everything before that
         * '*' must match: either the walk stopped on that final '*', or it
         * consumed all of granted (the request continues past a literal
         * '*'). A lone "*" grants nothing beyond an exact "*". */
        if (granted[n] == '*' && granted[n + 1] == '\0' && n >= 1)
            return true;
        if (granted[n] == '\0' && n > 1 && granted[n - 1] == '*')
            return true;
    }
    return false;
}

bool eai_security_check_tool(const eai_security_ctx_t *ctx,
                             const char **required_perms, int count)
{
    if (!ctx || !required_perms || count < 0) return false;
    const char *id = ctx->identity ? ctx->identity : "(null)";
    for (int i = 0; i < count; i++) {
        if (!eai_security_check(ctx, required_perms[i])) {
            EAI_LOG_WARN(LOG_MOD, "denied '%s' for %s",
                         required_perms[i] ? required_perms[i] : "(null)", id);
            return false;
        }
    }
    return true;
}
