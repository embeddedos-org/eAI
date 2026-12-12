// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_FW_CONNECTOR_H
#define EAI_FW_CONNECTOR_H

#include "eai/types.h"

#define EAI_CONNECTOR_MAX       16
#define EAI_CONNECTOR_NAME_MAX  32
#define EAI_CONNECTOR_BUF_MAX   4096

typedef enum {
    EAI_CONN_MQTT,
    EAI_CONN_OPCUA,
    EAI_CONN_MODBUS,
    EAI_CONN_CAN,
    EAI_CONN_CUSTOM,
} eai_connector_type_t;

typedef enum {
    EAI_CONN_DISCONNECTED,
    EAI_CONN_CONNECTING,
    EAI_CONN_CONNECTED,
    EAI_CONN_ERROR,
} eai_connector_state_t;

typedef struct eai_fw_connector_s eai_fw_connector_t;

typedef struct {
    const char        *name;
    eai_connector_type_t type;
    eai_status_t (*connect)(eai_fw_connector_t *conn, const eai_kv_t *params, int param_count);
    eai_status_t (*disconnect)(eai_fw_connector_t *conn);
    eai_status_t (*read)(eai_fw_connector_t *conn, const char *address,
                          void *buf, size_t buf_size, size_t *bytes_read);
    eai_status_t (*write)(eai_fw_connector_t *conn, const char *address,
                           const void *data, size_t data_len);
    /* Reserved: callback is not invoked by any current connector;
     * callers must poll read() to retrieve subscribed messages. */
    eai_status_t (*subscribe)(eai_fw_connector_t *conn, const char *topic,
                               void (*callback)(const char *topic, const void *data, size_t len));
} eai_connector_ops_t;

struct eai_fw_connector_s {
    char                    name[EAI_CONNECTOR_NAME_MAX];
    const eai_connector_ops_t *ops;
    eai_connector_state_t   state;
    void                   *ctx;
};

typedef struct {
    eai_fw_connector_t connectors[EAI_CONNECTOR_MAX];
    int                count;
} eai_fw_connector_mgr_t;

eai_status_t eai_fw_conn_mgr_init(eai_fw_connector_mgr_t *mgr);
eai_status_t eai_fw_conn_add(eai_fw_connector_mgr_t *mgr, const char *name,
                              const eai_connector_ops_t *ops);
eai_fw_connector_t *eai_fw_conn_find(eai_fw_connector_mgr_t *mgr, const char *name);
/* Connect all registered connectors; attempts every entry and returns the
 * first non-EAI_OK status if any fail. */
eai_status_t eai_fw_conn_connect_all(eai_fw_connector_mgr_t *mgr,
                                      const eai_kv_t *params, int param_count);
void         eai_fw_conn_disconnect_all(eai_fw_connector_mgr_t *mgr);

/* Built-in connector ops */
extern const eai_connector_ops_t eai_connector_mqtt_ops;
/* OPC-UA connector: performs TCP HEL/ACK transport handshake only.
 * Supports optional "endpoint" and "timeout_ms" (default 5000) connect params.
 * On failed connect (with non-NULL conn), conn->state is set to EAI_CONN_ERROR.
 * SecureChannel/Session Read and Write services are not implemented and return
 * EAI_ERR_UNSUPPORTED without reading or mutating caller buffers.
 * Status per §28: Experimental (transport handshake only). */
extern const eai_connector_ops_t eai_connector_opcua_ops;
extern const eai_connector_ops_t eai_connector_modbus_ops;
/* CAN connector: uses Linux SocketCAN raw sockets (up to 8-byte data frames).
 * Supports optional "interface" (default "can0", max 15 chars), "bitrate"
 * (default 500000; validated and logged — Linux SocketCAN bit timing is
 * configured out-of-band via `ip link`), and "timeout_ms" (default 5000,
 * sets SO_RCVTIMEO/SO_SNDTIMEO; I/O timeouts return EAI_ERR_TIMEOUT).
 * read() requires buf_size >= frame.can_dlc (returns EAI_ERR_INVALID instead
 * of truncating), configures kernel CAN_RAW_FILTER to drop RTR/ERR frames
 * and filter by ID/format (returning EAI_ERR_TIMEOUT if no matching frame
 * arrives within timeout_ms), and keeps defense-in-depth userspace checks
 * returning EAI_OK with *bytes_read = 0 if a pre-queued non-data or
 * mismatched frame is read (numeric filter IDs <= 0x7FF match SFF; > 0x7FF EFF).
 * Non-Linux hosts without SocketCAN return EAI_ERR_UNSUPPORTED (with
 * EAI_CONN_ERROR on connect, and *bytes_read = 0 with unchanged buf on read). */
extern const eai_connector_ops_t eai_connector_can_ops;

#endif /* EAI_FW_CONNECTOR_H */
