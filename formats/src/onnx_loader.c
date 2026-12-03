// SPDX-License-Identifier: MIT
// Minimal ONNX loader — parses protobuf wire format for ONNX ModelProto

#include "eai/onnx.h"
#include "eai/log.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOG_MOD "onnx"

/* Minimal protobuf wire format parser */
typedef enum {
    PB_WIRE_VARINT  = 0,
    PB_WIRE_64BIT   = 1,
    PB_WIRE_LEN     = 2,
    PB_WIRE_32BIT   = 5,
} pb_wire_type_t;

static bool pb_read_varint(const uint8_t *data, size_t len, size_t *pos, uint64_t *out)
{
    uint64_t val = 0;
    int shift = 0;
    while (*pos < len) {
        uint8_t byte = data[(*pos)++];
        if (shift == 63 && (byte & 0xFEU) != 0) {
            return false; /* 64-bit varint overflow or >10 bytes */
        }
        val |= ((uint64_t)(byte & 0x7FU)) << shift;
        if (!(byte & 0x80U)) {
            *out = val;
            return true;
        }
        /* The shift == 63 guard above returns on any byte with bit 0x80 set,
         * so shift stays <= 63 here and cannot reach 64+. */
        shift += 7;
    }
    return false;
}

eai_status_t eai_onnx_load(const char *path, onnx_context_t *ctx)
{
    if (!path || !ctx) return EAI_ERR_INVALID;
    memset(ctx, 0, sizeof(*ctx));

    FILE *fp = fopen(path, "rb");
    if (!fp) return EAI_ERR_IO;

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return EAI_ERR_IO;
    }
    long file_size = ftell(fp);
    if (file_size <= 0 || file_size > 500L * 1024L * 1024L) {
        fclose(fp);
        return EAI_ERR_FORMAT;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return EAI_ERR_IO;
    }

    size_t len = (size_t)file_size;
    uint8_t *data = (uint8_t *)malloc(len);
    if (!data) { fclose(fp); return EAI_ERR_NOMEM; }
    size_t nread = fread(data, 1, len, fp);
    fclose(fp);
    if (nread != len) {
        free(data);
        return EAI_ERR_IO;
    }

    /* Parse top-level ModelProto fields */
    size_t pos = 0;

    while (pos < len) {
        uint64_t tag = 0;
        if (!pb_read_varint(data, len, &pos, &tag)) {
            free(data);
            return EAI_ERR_FORMAT;
        }
        uint64_t field = tag >> 3;
        uint32_t wire = (uint32_t)(tag & 0x07U);
        if (field == 0 || field > 0x1FFFFFFFULL) {
            free(data);
            return EAI_ERR_FORMAT;
        }

        switch (wire) {
            case PB_WIRE_VARINT: {
                uint64_t val = 0;
                if (!pb_read_varint(data, len, &pos, &val)) {
                    free(data);
                    return EAI_ERR_FORMAT;
                }
                if (field == 1) ctx->ir_version = (int64_t)val;
                break;
            }
            case PB_WIRE_LEN: {
                uint64_t slen = 0;
                if (!pb_read_varint(data, len, &pos, &slen)) {
                    free(data);
                    return EAI_ERR_FORMAT;
                }
                if (slen > (uint64_t)(len - pos)) {
                    free(data);
                    return EAI_ERR_FORMAT;
                }

                if (field == 7) {
                    /* graph — nested message, skip for now */
                    EAI_LOG_INFO(LOG_MOD, "ONNX graph found at offset %lu, size %lu",
                                 (unsigned long)pos, (unsigned long)slen);
                }

                pos += (size_t)slen;
                break;
            }
            case PB_WIRE_32BIT:
                if (len - pos < 4) {
                    free(data);
                    return EAI_ERR_FORMAT;
                }
                pos += 4;
                break;
            case PB_WIRE_64BIT:
                if (len - pos < 8) {
                    free(data);
                    return EAI_ERR_FORMAT;
                }
                pos += 8;
                break;
            default:
                free(data);
                return EAI_ERR_FORMAT;
        }
    }

    free(data);
    EAI_LOG_INFO(LOG_MOD, "ONNX model loaded: IR version %lld", (long long)ctx->ir_version);
    return EAI_OK;
}

void eai_onnx_free(onnx_context_t *ctx)
{
    if (!ctx) return;
    free(ctx->model_name);
    if (ctx->nodes) {
        for (int i = 0; i < ctx->node_count; i++) {
            free(ctx->nodes[i].name);
            for (int j = 0; j < ctx->nodes[i].input_count; j++)
                free(ctx->nodes[i].input_names[j]);
            free(ctx->nodes[i].input_names);
            for (int j = 0; j < ctx->nodes[i].output_count; j++)
                free(ctx->nodes[i].output_names[j]);
            free(ctx->nodes[i].output_names);
        }
        free(ctx->nodes);
    }
    if (ctx->initializers) {
        for (int i = 0; i < ctx->initializer_count; i++) {
            free(ctx->initializers[i].name);
            free(ctx->initializers[i].data);
        }
        free(ctx->initializers);
    }
    memset(ctx, 0, sizeof(*ctx));
}

eai_status_t eai_onnx_to_graph(const onnx_context_t *ctx, eai_compute_graph_t *graph)
{
    if (!ctx || !graph) return EAI_ERR_INVALID;
    memset(graph, 0, sizeof(*graph));
    /* Placeholder — full graph building requires deeper protobuf parsing */
    return EAI_ERR_NOT_IMPLEMENTED;
}
