// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_bci/decoder.h"
#include "eai_bci/signal.h"
#include "bci_internal.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

/* ========== Threshold Decoder Context ========== */

typedef struct {
    float    thresholds[EAI_BCI_MAX_CLASSES];
    char     labels[EAI_BCI_MAX_CLASSES][EAI_BCI_LABEL_MAX];
    int      num_classes;
    int      window_size;
    int      primary_channel;
} threshold_ctx_t;

static const char *default_labels[] = {
    "rest", "left_hand", "right_hand", "feet",
    "tongue", "mental_math", "relax", "focus"
};

static const float default_thresholds[] = {
    5.0f, 15.0f, 30.0f, 50.0f,
    75.0f, 100.0f, 150.0f, 200.0f
};

/* ========== Threshold Decoder Ops ========== */

static eai_status_t threshold_init(eai_bci_decoder_t *dec, const eai_kv_t *params,
                                    int param_count)
{
    if (!dec) return EAI_ERR_INVALID;
    if (param_count < 0 || (param_count > 0 && !params)) return EAI_ERR_INVALID;

    threshold_ctx_t *ctx = (threshold_ctx_t *)calloc(1, sizeof(threshold_ctx_t));
    if (!ctx) return EAI_ERR_NOMEM;

    ctx->num_classes     = 4;
    ctx->window_size     = 64;
    ctx->primary_channel = 0;

    /* Default thresholds and labels for band-power classification */
    for (int i = 0; i < EAI_BCI_MAX_CLASSES && i < 8; i++) {
        ctx->thresholds[i] = default_thresholds[i];
        strncpy(ctx->labels[i], default_labels[i], EAI_BCI_LABEL_MAX - 1);
    }

    for (int i = 0; i < param_count; i++) {
        if (!params[i].key || !params[i].value) {
            free(ctx);
            return EAI_ERR_INVALID;
        }
        if (strcmp(params[i].key, "num_classes") == 0) {
            if (!bci_parse_int_range(params[i].value, 1, EAI_BCI_MAX_CLASSES,
                                     &ctx->num_classes)) {
                free(ctx);
                return EAI_ERR_INVALID;
            }
        } else if (strcmp(params[i].key, "window_size") == 0) {
            if (!bci_parse_int_range(params[i].value, 1, EAI_BCI_RING_SIZE,
                                     &ctx->window_size)) {
                free(ctx);
                return EAI_ERR_INVALID;
            }
        } else if (strcmp(params[i].key, "channel") == 0) {
            if (!bci_parse_int_range(params[i].value, 0, EAI_BCI_MAX_CHANNELS - 1,
                                     &ctx->primary_channel)) {
                free(ctx);
                return EAI_ERR_INVALID;
            }
        }
    }

    dec->ctx         = ctx;
    dec->initialized = true;
    return EAI_OK;
}

static eai_status_t threshold_decode(eai_bci_decoder_t *dec, const eai_bci_signal_t *signal,
                                      eai_bci_intent_t *intent)
{
    if (!dec || !dec->ctx || !signal || !intent)
        return EAI_ERR_INVALID;

    threshold_ctx_t *ctx = (threshold_ctx_t *)dec->ctx;
    if (ctx->num_classes <= 0)
        return EAI_ERR_INVALID;

    /* The primary channel must exist in this signal: band power of a missing
     * channel is 0, which would still be averaged in and skew the class. */
    if (ctx->primary_channel < 0 || ctx->primary_channel >= signal->num_channels)
        return EAI_ERR_INVALID;

    if (signal->count < 4)
        return EAI_ERR_BCI_SIGNAL;

    /* Compute band power on primary channel */
    float power = eai_bci_band_power(signal, ctx->primary_channel, ctx->window_size);

    /* Multi-channel: also check adjacent channels for lateralization */
    float power_sum = power;
    int ch_count = 1;
    for (int ch = 0; ch < signal->num_channels && ch < EAI_BCI_MAX_CHANNELS; ch++) {
        if (ch != ctx->primary_channel) {
            power_sum += eai_bci_band_power(signal, ch, ctx->window_size);
            ch_count++;
        }
    }
    float avg_power = power_sum / (float)ch_count;

    /* Classify by threshold comparison */
    int best_class = 0;
    float best_diff = 1e9f;

    for (int c = 0; c < ctx->num_classes; c++) {
        float diff = fabsf(avg_power - ctx->thresholds[c]);
        if (diff < best_diff) {
            best_diff  = diff;
            best_class = c;
        }
    }

    /* Compute confidence (inverse distance, normalized) */
    float max_threshold = ctx->thresholds[ctx->num_classes - 1];
    float confidence = 1.0f - (best_diff / (max_threshold + 1.0f));
    if (confidence < 0.0f) confidence = 0.0f;
    if (confidence > 1.0f) confidence = 1.0f;

    memset(intent, 0, sizeof(*intent));
    strncpy(intent->label, ctx->labels[best_class], EAI_BCI_LABEL_MAX - 1);
    intent->class_id   = (uint32_t)best_class;
    intent->confidence = confidence;

    /* Use latest sample timestamp */
    int latest_idx = (signal->head - 1 + EAI_BCI_RING_SIZE) % EAI_BCI_RING_SIZE;
    intent->timestamp_us = signal->samples[latest_idx].timestamp_us;

    return EAI_OK;
}

static eai_status_t threshold_reset(eai_bci_decoder_t *dec)
{
    if (!dec || !dec->ctx) return EAI_ERR_INVALID;
    return EAI_OK;
}

static void threshold_shutdown(eai_bci_decoder_t *dec)
{
    if (!dec) return;
    threshold_ctx_t *ctx = (threshold_ctx_t *)dec->ctx;
    if (ctx) {
        free(ctx);
        dec->ctx = NULL;
    }
    dec->initialized = false;
}

/* ========== Decoder Convenience Functions ========== */

eai_status_t eai_bci_decoder_init(eai_bci_decoder_t *dec, const eai_bci_decoder_ops_t *ops,
                                   const eai_kv_t *params, int param_count)
{
    if (!dec || !ops || !ops->init) return EAI_ERR_INVALID;
    memset(dec, 0, sizeof(*dec));
    dec->ops = ops;
    return ops->init(dec, params, param_count);
}

eai_status_t eai_bci_decoder_decode(eai_bci_decoder_t *dec, const eai_bci_signal_t *signal,
                                     eai_bci_intent_t *intent)
{
    if (!dec || !dec->ops || !dec->ops->decode || !dec->initialized)
        return EAI_ERR_INVALID;
    return dec->ops->decode(dec, signal, intent);
}

eai_status_t eai_bci_decoder_reset(eai_bci_decoder_t *dec)
{
    if (!dec || !dec->ops || !dec->ops->reset) return EAI_ERR_INVALID;
    return dec->ops->reset(dec);
}

void eai_bci_decoder_shutdown(eai_bci_decoder_t *dec)
{
    if (!dec || !dec->ops || !dec->ops->shutdown) return;
    dec->ops->shutdown(dec);
}

/* ========== Exported Threshold Ops ========== */

const eai_bci_decoder_ops_t eai_bci_decoder_threshold_ops = {
    .name     = "threshold",
    .type     = EAI_BCI_DEC_THRESHOLD,
    .init     = threshold_init,
    .decode   = threshold_decode,
    .reset    = threshold_reset,
    .shutdown = threshold_shutdown,
};
