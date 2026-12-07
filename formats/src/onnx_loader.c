// SPDX-License-Identifier: MIT
// Minimal ONNX loader — parses protobuf wire format for ONNX ModelProto

#include "eai/onnx.h"
#include "eai/log.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOG_MOD "onnx"
#define ONNX_PB_MAX_DEPTH 16

/* Minimal protobuf wire format parser */
typedef enum {
    PB_WIRE_VARINT  = 0,
    PB_WIRE_64BIT   = 1,
    PB_WIRE_LEN     = 2,
    PB_WIRE_32BIT   = 5,
} pb_wire_type_t;

typedef enum {
    PB_MSG_SCALAR = 0,
    PB_MSG_MODEL,
    PB_MSG_GRAPH,
    PB_MSG_NODE,
    PB_MSG_ATTR,
    PB_MSG_TENSOR,
    PB_MSG_VALUE_INFO,
    PB_MSG_FUNC,
    PB_MSG_TRAIN,
    PB_MSG_SPARSE,
    PB_MSG_TENSOR_ANN,
    PB_MSG_TYPE,
    PB_MSG_TYPE_TENSOR,
    PB_MSG_TYPE_WRAP,
    PB_MSG_TYPE_MAP,
    PB_MSG_SHAPE,
    PB_MSG_NODE_DEV_CFG,
    PB_MSG_SHARD_SPEC,
    PB_MSG_SHARD_DIM,
    PB_MSG_LEAF,
} pb_msg_kind_t;

/* Schema-driven dispatch against onnx/onnx.proto3: recurse into every nested
 * message field, leaving scalar/bytes/packed-scalar/leaf fields unparsed. */
static pb_msg_kind_t pb_child_kind(pb_msg_kind_t parent, uint64_t field)
{
    switch (parent) {
        case PB_MSG_MODEL:
            if (field == 7)  return PB_MSG_GRAPH;      /* graph */
            if (field == 20) return PB_MSG_TRAIN;      /* training_info */
            if (field == 25) return PB_MSG_FUNC;       /* functions */
            if (field == 8 || field == 14 || field == 26) {
                return PB_MSG_LEAF;                    /* opset_import/metadata_props/configuration */
            }
            return PB_MSG_SCALAR;
        case PB_MSG_GRAPH:
            if (field == 1)  return PB_MSG_NODE;       /* node */
            if (field == 5)  return PB_MSG_TENSOR;     /* initializer */
            if (field == 11 || field == 12 || field == 13) {
                return PB_MSG_VALUE_INFO;              /* input/output/value_info */
            }
            if (field == 14) return PB_MSG_TENSOR_ANN; /* quantization_annotation */
            if (field == 15) return PB_MSG_SPARSE;     /* sparse_initializer */
            if (field == 16) return PB_MSG_LEAF;       /* metadata_props */
            return PB_MSG_SCALAR;
        case PB_MSG_NODE:
            if (field == 5)  return PB_MSG_ATTR;         /* attribute */
            if (field == 9)  return PB_MSG_LEAF;         /* metadata_props */
            if (field == 10) return PB_MSG_NODE_DEV_CFG; /* device_configurations */
            return PB_MSG_SCALAR;
        case PB_MSG_ATTR:
            if (field == 5 || field == 10)  return PB_MSG_TENSOR; /* t / tensors */
            if (field == 6 || field == 11)  return PB_MSG_GRAPH;  /* g / graphs */
            if (field == 14 || field == 15) return PB_MSG_TYPE;   /* tp / type_protos */
            if (field == 22 || field == 23) return PB_MSG_SPARSE; /* sparse_tensor(s) */
            return PB_MSG_SCALAR; /* s (4), strings (9), ref_attr_name (21), etc. */
        case PB_MSG_TENSOR:
            if (field == 3 || field == 13 || field == 16) {
                return PB_MSG_LEAF; /* segment / external_data / metadata_props */
            }
            return PB_MSG_SCALAR;
        case PB_MSG_VALUE_INFO:
            if (field == 2) return PB_MSG_TYPE; /* type */
            if (field == 4) return PB_MSG_LEAF; /* metadata_props */
            return PB_MSG_SCALAR;
        case PB_MSG_FUNC:
            if (field == 7)  return PB_MSG_NODE;       /* node */
            if (field == 11) return PB_MSG_ATTR;       /* attribute_proto */
            if (field == 12) return PB_MSG_VALUE_INFO; /* value_info */
            if (field == 9 || field == 14) {
                return PB_MSG_LEAF;                    /* opset_import / metadata_props */
            }
            return PB_MSG_SCALAR;
        case PB_MSG_TRAIN:
            if (field == 1 || field == 2) return PB_MSG_GRAPH; /* initialization / algorithm */
            if (field == 3 || field == 4) return PB_MSG_LEAF;  /* initialization_binding / update_binding */
            return PB_MSG_SCALAR;
        case PB_MSG_SPARSE:
            if (field == 1 || field == 2) return PB_MSG_TENSOR; /* values / indices */
            return PB_MSG_SCALAR;
        case PB_MSG_TENSOR_ANN:
            return (field == 2) ? PB_MSG_LEAF : PB_MSG_SCALAR; /* quant_parameter_tensor_names */
        case PB_MSG_TYPE:
            if (field == 1 || field == 8) return PB_MSG_TYPE_TENSOR; /* tensor_type / sparse_tensor_type */
            if (field == 4 || field == 9) return PB_MSG_TYPE_WRAP;   /* sequence_type / optional_type */
            if (field == 5)               return PB_MSG_TYPE_MAP;    /* map_type */
            if (field == 7)               return PB_MSG_LEAF;        /* opaque_type */
            return PB_MSG_SCALAR;
        case PB_MSG_TYPE_TENSOR:
            return (field == 2) ? PB_MSG_SHAPE : PB_MSG_SCALAR; /* shape */
        case PB_MSG_TYPE_WRAP:
            return (field == 1) ? PB_MSG_TYPE : PB_MSG_SCALAR;  /* elem_type */
        case PB_MSG_TYPE_MAP:
            return (field == 2) ? PB_MSG_TYPE : PB_MSG_SCALAR;  /* value_type */
        case PB_MSG_SHAPE:
            return (field == 1) ? PB_MSG_LEAF : PB_MSG_SCALAR;  /* dim */
        case PB_MSG_NODE_DEV_CFG:
            return (field == 2) ? PB_MSG_SHARD_SPEC : PB_MSG_SCALAR; /* sharding_spec */
        case PB_MSG_SHARD_SPEC:
            if (field == 3) return PB_MSG_LEAF;      /* index_to_device_group_map */
            if (field == 4) return PB_MSG_SHARD_DIM; /* sharded_dim */
            return PB_MSG_SCALAR;
        case PB_MSG_SHARD_DIM:
            return (field == 2) ? PB_MSG_LEAF : PB_MSG_SCALAR; /* simple_sharding */
        default:
            return PB_MSG_SCALAR;
    }
}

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

static bool pb_validate_message(const uint8_t *data, size_t len,
                                pb_msg_kind_t kind, int depth,
                                size_t file_offset, int64_t *ir_version_out)
{
    if (depth > ONNX_PB_MAX_DEPTH) {
        EAI_LOG_ERROR(LOG_MOD, "ONNX protobuf nesting exceeds max depth %d", ONNX_PB_MAX_DEPTH);
        return false;
    }

    size_t pos = 0;
    while (pos < len) {
        uint64_t tag = 0;
        if (!pb_read_varint(data, len, &pos, &tag)) {
            return false;
        }
        uint64_t field = tag >> 3;
        uint32_t wire = (uint32_t)(tag & 0x07U);
        if (field == 0 || field > 0x1FFFFFFFULL) {
            return false;
        }
        pb_msg_kind_t child = pb_child_kind(kind, field);
        if (child != PB_MSG_SCALAR && wire != PB_WIRE_LEN) {
            return false;
        }

        switch (wire) {
            case PB_WIRE_VARINT: {
                uint64_t val = 0;
                if (!pb_read_varint(data, len, &pos, &val)) {
                    return false;
                }
                if (kind == PB_MSG_MODEL && field == 1 && ir_version_out) {
                    *ir_version_out = (int64_t)val;
                }
                break;
            }
            case PB_WIRE_LEN: {
                uint64_t slen = 0;
                if (!pb_read_varint(data, len, &pos, &slen)) {
                    return false;
                }
                if (slen > (uint64_t)(len - pos)) {
                    return false;
                }
                if (kind == PB_MSG_MODEL && field == 7) {
                    EAI_LOG_INFO(LOG_MOD, "ONNX graph found at offset %lu, size %lu",
                                 (unsigned long)(file_offset + pos), (unsigned long)slen);
                }
                if (child != PB_MSG_SCALAR) {
                    if (!pb_validate_message(data + pos, (size_t)slen,
                                             child, depth + 1,
                                             file_offset + pos, NULL)) {
                        return false;
                    }
                }
                pos += (size_t)slen;
                break;
            }
            case PB_WIRE_32BIT:
                if (len - pos < 4) return false;
                pos += 4;
                break;
            case PB_WIRE_64BIT:
                if (len - pos < 8) return false;
                pos += 8;
                break;
            default:
                return false;
        }
    }

    return true;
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

    int64_t ir_version = 0;
    if (!pb_validate_message(data, len, PB_MSG_MODEL, 0, 0, &ir_version)) {
        free(data);
        return EAI_ERR_FORMAT;
    }

    ctx->ir_version = ir_version;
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
