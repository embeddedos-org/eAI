// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_bci/output.h"
#include "eai/log.h"
#include "bci_internal.h"
#include <string.h>
#include <stdlib.h>

/* ========== GPIO Output Backend ========== */

typedef struct {
    int gpio_pins[EAI_BCI_MAX_CLASSES];
    int num_pins;
} gpio_ctx_t;

static eai_status_t gpio_init(eai_bci_output_t *out, const eai_kv_t *params, int param_count)
{
    if (!out) return EAI_ERR_INVALID;
    if (param_count < 0 || (param_count > 0 && !params)) return EAI_ERR_INVALID;

    gpio_ctx_t *ctx = (gpio_ctx_t *)calloc(1, sizeof(gpio_ctx_t));
    if (!ctx) return EAI_ERR_NOMEM;

    ctx->num_pins = 4;
    ctx->gpio_pins[0] = 17;
    ctx->gpio_pins[1] = 18;
    ctx->gpio_pins[2] = 27;
    ctx->gpio_pins[3] = 22;

    for (int i = 0; i < param_count; i++) {
        if (!params[i].key || !params[i].value) {
            free(ctx);
            return EAI_ERR_INVALID;
        }
        if (strcmp(params[i].key, "num_pins") == 0) {
            if (!bci_parse_int_range(params[i].value, 1, EAI_BCI_MAX_CLASSES, &ctx->num_pins)) {
                free(ctx);
                return EAI_ERR_INVALID;
            }
        } else if (strncmp(params[i].key, "gpio_", 5) == 0) {
            int idx = -1;
            int pin = -1;
            if (!bci_parse_int_range(params[i].key + 5, 0, EAI_BCI_MAX_CLASSES - 1, &idx) ||
                !bci_parse_int_range(params[i].value, 0, 1023, &pin)) {
                free(ctx);
                return EAI_ERR_INVALID;
            }
            ctx->gpio_pins[idx] = pin;
        }
    }

    out->ctx         = ctx;
    out->initialized = true;
    return EAI_OK;
}

static eai_status_t gpio_execute(eai_bci_output_t *out, const eai_bci_intent_t *intent)
{
    if (!out || !out->ctx || !intent) return EAI_ERR_INVALID;
    gpio_ctx_t *ctx = (gpio_ctx_t *)out->ctx;

    int class_id = (int)intent->class_id;
    if (class_id < 0 || class_id >= ctx->num_pins)
        return EAI_ERR_INVALID;

    /* Reset all pins then set the active one */
    for (int i = 0; i < ctx->num_pins; i++) {
        EAI_LOG_DEBUG("bci", "BCI GPIO: pin %d -> %d", ctx->gpio_pins[i], (i == class_id) ? 1 : 0);
    }

    EAI_LOG_INFO("bci", "BCI GPIO: intent '%s' (class %d) -> pin %d HIGH",
                 intent->label, class_id, ctx->gpio_pins[class_id]);
    return EAI_OK;
}

static void gpio_shutdown(eai_bci_output_t *out)
{
    if (!out) return;
    gpio_ctx_t *ctx = (gpio_ctx_t *)out->ctx;
    if (ctx) {
        free(ctx);
        out->ctx = NULL;
    }
    out->initialized = false;
}

/* ========== Output Convenience Functions ========== */

eai_status_t eai_bci_output_init(eai_bci_output_t *out, const eai_bci_output_ops_t *ops,
                                  const eai_kv_t *params, int param_count)
{
    if (!out || !ops || !ops->init) return EAI_ERR_INVALID;
    memset(out, 0, sizeof(*out));
    out->ops = ops;
    return ops->init(out, params, param_count);
}

eai_status_t eai_bci_output_execute(eai_bci_output_t *out, const eai_bci_intent_t *intent)
{
    if (!out || !out->ops || !out->ops->execute || !out->initialized)
        return EAI_ERR_INVALID;
    return out->ops->execute(out, intent);
}

void eai_bci_output_shutdown(eai_bci_output_t *out)
{
    if (!out || !out->ops || !out->ops->shutdown) return;
    out->ops->shutdown(out);
}

/* ========== Exported GPIO Ops ========== */

const eai_bci_output_ops_t eai_bci_output_gpio_ops = {
    .name     = "gpio",
    .type     = EAI_BCI_OUT_GPIO,
    .init     = gpio_init,
    .execute  = gpio_execute,
    .shutdown = gpio_shutdown,
};
