// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_bci/api.h"
#include "eai_bci/eai_bci.h"
#include <stdlib.h>
#include <string.h>

struct eai_bci_handle_s {
    eai_bci_device_t   device;
    eai_bci_decoder_t  decoder;
    eai_bci_output_t   output;
    eai_bci_pipeline_t pipeline;
    bool               has_output;
};

/* A NULL or empty name selects the default backend. An unrecognised name
 * makes eai_bci_create fail instead of quietly substituting a default:
 * handing back the simulator for a device the caller asked for produces
 * fabricated signal data that looks real. A backend that was not compiled in
 * is unrecognised here by design -- the caller did not get what it asked for. */
static const eai_bci_device_ops_t *eai_bci_select_device(const char *name)
{
    if (!name || !*name || strcmp(name, "simulator") == 0)
        return &eai_bci_device_simulator_ops;
#ifdef EAI_BCI_OPENBCI_ENABLED
    if (strcmp(name, "openbci") == 0) return &eai_bci_device_openbci_ops;
#endif
    /* "emotiv" and "muse" are deliberately absent even when their build flags
     * are on. Both adapters are acquisition stubs: emotiv_read and muse_read
     * memset the caller's buffer to zero and return EAI_OK with a non-zero
     * samples_read, so selecting either would hand back fabricated samples
     * reported as a successful hardware read -- the exact failure this
     * function exists to end. They become selectable when they acquire. */
    return NULL;
}

static const eai_bci_decoder_ops_t *eai_bci_select_decoder(const char *name)
{
    if (!name || !*name || strcmp(name, "threshold") == 0)
        return &eai_bci_decoder_threshold_ops;
    if (strcmp(name, "snn") == 0) return &eai_bci_decoder_snn_ops;
    /* No "tinyml": EAI_BCI_TINYML defines EAI_BCI_TINYML_ENABLED and
     * decoder.h then declares eai_bci_decoder_tinyml_ops, but no source in
     * the tree defines it. Referencing it here under that flag broke the link
     * for every caller, including ones that only ever ask for the simulator.
     * The name resolves to NULL until a decoder is actually compiled in. */
    return NULL;
}

static const eai_bci_output_ops_t *eai_bci_select_output(const char *name)
{
    if (!name || !*name || strcmp(name, "log") == 0)
        return &eai_bci_output_log_ops;
    if (strcmp(name, "gpio") == 0) return &eai_bci_output_gpio_ops;
    return NULL;
}

EAI_BCI_EXPORT eai_bci_handle_t *eai_bci_create(const char *device_name,
                                                   const char *decoder_name,
                                                   const char *output_name)
{
    /* Resolve the names before allocating, so an unknown name costs nothing. */
    const eai_bci_device_ops_t *dev_ops = eai_bci_select_device(device_name);
    const eai_bci_decoder_ops_t *dec_ops = eai_bci_select_decoder(decoder_name);
    const eai_bci_output_ops_t *out_ops =
        (output_name != NULL) ? eai_bci_select_output(output_name) : NULL;

    if (!dev_ops || !dec_ops) return NULL;
    if (output_name != NULL && !out_ops) return NULL;

    eai_bci_handle_t *h = (eai_bci_handle_t *)calloc(1, sizeof(eai_bci_handle_t));
    if (!h) return NULL;

    if (eai_bci_device_init(&h->device, dev_ops, NULL, 0) != EAI_OK) goto fail;
    if (eai_bci_decoder_init(&h->decoder, dec_ops, NULL, 0) != EAI_OK) goto fail;

    h->has_output = (output_name != NULL);
    if (h->has_output) {
        if (eai_bci_output_init(&h->output, out_ops, NULL, 0) != EAI_OK) goto fail;
    }

    if (eai_bci_pipeline_init(&h->pipeline, &h->device, &h->decoder,
                               h->has_output ? &h->output : NULL,
                               1.0f, 50.0f, 50.0f) != EAI_OK) goto fail;
    return h;

fail:
    if (h->has_output) eai_bci_output_shutdown(&h->output);
    eai_bci_decoder_shutdown(&h->decoder);
    eai_bci_device_shutdown(&h->device);
    free(h);
    return NULL;
}

EAI_BCI_EXPORT int eai_bci_start(eai_bci_handle_t *h)
{
    if (!h) return -1;
    return eai_bci_pipeline_start(&h->pipeline) == EAI_OK ? 0 : -1;
}

EAI_BCI_EXPORT int eai_bci_stop(eai_bci_handle_t *h)
{
    if (!h) return -1;
    return eai_bci_pipeline_stop(&h->pipeline) == EAI_OK ? 0 : -1;
}

EAI_BCI_EXPORT int eai_bci_poll(eai_bci_handle_t *h)
{
    if (!h) return -1;
    return eai_bci_pipeline_step(&h->pipeline) == EAI_OK ? 0 : -1;
}

EAI_BCI_EXPORT int eai_bci_get_intent(eai_bci_handle_t *h, char *label, int label_size,
                                        float *confidence, uint32_t *class_id)
{
    if (!h) return -1;
    const eai_bci_intent_t *intent = eai_bci_pipeline_last_intent(&h->pipeline);
    if (!intent) return -1;

    if (label && label_size > 0)
        strncpy(label, intent->label, label_size - 1);
    if (confidence) *confidence = intent->confidence;
    if (class_id) *class_id = intent->class_id;
    return 0;
}

EAI_BCI_EXPORT int eai_bci_get_signal(eai_bci_handle_t *h, float *buffer,
                                        int max_samples, int max_channels,
                                        int *samples_out)
{
    if (!h || !buffer) return -1;

    /* Copy the requested channel floats straight out of the ring instead of
     * staging whole samples through a window copy. The state check, sample
     * count and start index are those of eai_bci_signal_get_window(). */
    const eai_bci_signal_t *sig = &h->pipeline.signal_buf;
    int got = 0;
    if (sig->num_channels > 0 && sig->num_channels <= EAI_BCI_MAX_CHANNELS &&
        sig->head >= 0 && sig->head < EAI_BCI_RING_SIZE &&
        sig->count >= 0 && sig->count <= EAI_BCI_RING_SIZE && max_samples > 0) {
        got = (max_samples < sig->count) ? max_samples : sig->count;
    }
    int start = (sig->head - got + EAI_BCI_RING_SIZE) % EAI_BCI_RING_SIZE;

    int ch = max_channels < h->device.num_channels ? max_channels : h->device.num_channels;
    for (int s = 0; s < got; s++) {
        const eai_bci_sample_t *src = &sig->samples[(start + s) % EAI_BCI_RING_SIZE];
        for (int c = 0; c < ch; c++) {
            buffer[s * ch + c] = src->channels[c];
        }
    }
    if (samples_out) *samples_out = got;
    return 0;
}

EAI_BCI_EXPORT int eai_bci_get_channel_count(eai_bci_handle_t *h)
{
    return h ? h->device.num_channels : 0;
}

EAI_BCI_EXPORT int eai_bci_get_sample_rate(eai_bci_handle_t *h)
{
    return h ? (int)h->device.sample_rate_hz : 0;
}

EAI_BCI_EXPORT uint64_t eai_bci_get_samples_processed(eai_bci_handle_t *h)
{
    return h ? h->pipeline.samples_processed : 0;
}

EAI_BCI_EXPORT void eai_bci_destroy(eai_bci_handle_t *h)
{
    if (!h) return;
    eai_bci_pipeline_shutdown(&h->pipeline);
    free(h);
}

EAI_BCI_EXPORT const char *eai_bci_version(void)
{
    return "0.2.0-bci";
}
