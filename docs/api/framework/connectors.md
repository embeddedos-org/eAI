# EAI-Framework connectors (MQTT, OPC-UA, Modbus TCP, CAN)

Connectors are EAI-Framework's link to industrial I/O. Each connector is a table of function pointers (`eai_connector_ops_t`) that gives a protocol a common `connect` / `disconnect` / `read` / `write` / `subscribe` shape. A small fixed-size manager (`eai_fw_connector_mgr_t`) holds up to 16 named connector instances. The orchestrator uses it for workflow steps that read or write a connector. Four built-in ops tables ship with the framework: MQTT 3.1.1 over TCP, OPC-UA (only the TCP HEL/ACK handshake), Modbus TCP (one holding register per call) and CAN (Linux SocketCAN, with a placeholder on other hosts). This page describes what each one really does, including its limits and stubs.

## Source files

| File | Contents |
|------|----------|
| `framework/include/eai_fw/connector.h` | Types, limits, manager API, `extern` ops tables |
| `framework/src/connector_mqtt.c` | `eai_connector_mqtt_ops` |
| `framework/src/connector_opcua.c` | `eai_connector_opcua_ops` |
| `framework/src/connector_modbus.c` | `eai_connector_modbus_ops` |
| `framework/src/connector_can.c` | `eai_connector_can_ops` **and** the connector manager functions (`eai_fw_conn_*`) |
| `common/CMakeLists.txt` | Defines `EAI_HAS_HOST_SOCKETS` |
| `tests/test_mqtt.c`, `tests/test_modbus.c`, `tests/test_framework.c` | Connector tests against mock servers on loopback |

All files are built into the `eai_framework` static library (`framework/CMakeLists.txt`), which is built when `EAI_BUILD_FRAMEWORK=ON` (the default). On Windows `eai_framework` links `ws2_32`.

## Types and limits

```c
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
```

`EAI_CONNECTOR_BUF_MAX` is declared but no connector source uses it. `EAI_CONN_CONNECTING` is never set by a built-in connector.

### The ops vtable

```c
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
```

- `params` is an array of `eai_kv_t` (`{ const char *key; const char *value; }` from `eai/types.h`). Every value is a string, numbers included. Each connector ignores keys it does not know.
- What `address` means depends on the protocol: an MQTT topic (ignored by `read`), an OPC-UA node id, a Modbus register number, or a CAN id.
- `subscribe` may be `NULL`. Only MQTT implements it, and the `callback` argument is never called.

### Connector instance and manager

```c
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
```

`ctx` is set by the ops' `connect`. **All four built-in connectors point `ctx` at one file-scope static context** (`g_mqtt_ctx`, `g_opcua_ctx`, `g_modbus_ctx`, `g_can_ctx`). So there is at most one live session per protocol per process. If two instances use the same ops table, the second `connect` replaces the first one's session.

## Manager API

All manager functions are in `framework/src/connector_can.c` (lines 198-258).

| Function | Behaviour |
|----------|-----------|
| `eai_status_t eai_fw_conn_mgr_init(eai_fw_connector_mgr_t *mgr);` | Zeroes `*mgr`. `EAI_ERR_INVALID` if `mgr` is `NULL`. |
| `eai_status_t eai_fw_conn_add(eai_fw_connector_mgr_t *mgr, const char *name, const eai_connector_ops_t *ops);` | Appends an instance with `state = EAI_CONN_DISCONNECTED` and `ctx = NULL`. The name is copied with `strncpy` and cut to 31 characters. Duplicate names are not rejected. `EAI_ERR_INVALID` on a `NULL` argument; `EAI_ERR_NOMEM` when 16 instances already exist. The `ops` pointer is stored, not copied, so it must outlive the manager. |
| `eai_fw_connector_t *eai_fw_conn_find(eai_fw_connector_mgr_t *mgr, const char *name);` | Linear `strcmp` search. Returns the first match, or `NULL` (also when an argument is `NULL`). |
| `eai_status_t eai_fw_conn_connect_all(eai_fw_connector_mgr_t *mgr, const eai_kv_t *params, int param_count);` | Calls `ops->connect` on every instance with **the same** `params` array. A failure is logged (`conn-mgr`) and the loop goes on. Returns `EAI_OK` even if every connect failed, so check each `conn->state` afterwards. `EAI_ERR_INVALID` only if `mgr` is `NULL`. |
| `void eai_fw_conn_disconnect_all(eai_fw_connector_mgr_t *mgr);` | Calls `ops->disconnect` on every instance and ignores the results. |

There are no `read`/`write` wrappers and no remove function. Call through the vtable: `conn->ops->read(conn, ...)`. The orchestrator does the same for its connector read and write steps (`framework/src/orchestrator.c:79-100`). Because `connect_all` hands one parameter list to every connector, keys used by more than one protocol (`port`, `timeout_ms`) cannot have different values per connector. To configure connectors separately, call each `ops->connect` yourself.

**Thread safety:** the code has no locking (neither the manager nor the connectors), and the per-protocol context is a shared static. Treat it as not thread-safe.

## Platform gating

- `EAI_HAS_HOST_SOCKETS` is defined PUBLIC on `eai_common` unless `CMAKE_SYSTEM_NAME` is `Generic` (bare-metal cross builds; `common/CMakeLists.txt:17-22`). MQTT, OPC-UA and Modbus compile their socket code only when it is defined. Otherwise they compile stubs that return `EAI_ERR_UNSUPPORTED`, so the framework still links.
- CAN is gated on `__linux__` (`CAN_SOCKET_SUPPORT`), not on `EAI_HAS_HOST_SOCKETS`.
- Socket connectors use BSD sockets on POSIX and Winsock 2 on Windows (`WSAStartup(MAKEWORD(2,2))` on every connect; `WSACleanup` is never called). Name resolution is IPv4 only (`AF_INET`). A timeout sets `SO_RCVTIMEO`/`SO_SNDTIMEO`. TCP `connect()` itself uses the OS default timeout.
- All I/O is blocking.

## MQTT (`eai_connector_mqtt_ops`, name `"mqtt"`)

Implements a small subset of MQTT 3.1.1 over plain TCP. There is no TLS.

**connect params** (`connector_mqtt.c:246-314`)

| Key | Default | Validation |
|-----|---------|------------|
| `broker` | `localhost` | non-empty, < 256 chars |
| `port` | `1883` | decimal integer 1..65535 |
| `client_id` | `eai-client` | non-empty, < 64 chars |
| `username` | none | non-empty, < 64 chars |
| `password` | none | non-empty, < 64 chars |
| `timeout_ms` | `5000` | decimal integer 1..3600000 |

Before validating, `connect` closes any existing socket. A `NULL` key or value, a negative `param_count`, or `params == NULL` with `param_count > 0` sets `state = EAI_CONN_ERROR` and returns `EAI_ERR_INVALID`. DNS, socket, TCP, setsockopt or CONNACK failures set `EAI_CONN_ERROR` and return `EAI_ERR_CONNECT`. The CONNECT packet uses Clean Session and a 60 s keep-alive. CONNACK must be exactly `20 02 xx 00`.

**write** publishes `data` to topic `address` at QoS 0, without retain. The topic must be non-empty and at most 1017 bytes. The payload may be empty (`data` may be `NULL` only when `data_len == 0`). Returns `EAI_ERR_CONNECT` if not connected or if a send fails; on a failed send it also drops the connection.

**read** blocks until one packet arrives (or `timeout_ms` passes) and reads it. The `address` argument is ignored: there is no per-topic filtering or queue.
- If the packet is a PUBLISH (QoS 0, 1 or 2 accepted), it copies up to `buf_size - 1` payload bytes, NUL-terminates `buf`, sets `*bytes_read`, and returns `EAI_OK`. Longer payloads are cut silently.
- Any other packet type returns `EAI_OK` with `*bytes_read == 0`.
- Returns `EAI_ERR_INVALID` if `buf` is `NULL` or `buf_size == 0`.
- Packets over 1024 bytes of remaining length, a varint longer than 4 bytes, QoS 3, or a truncated PUBLISH drop the connection and return `EAI_ERR_PROTOCOL`.
- A socket error or timeout drops the connection and returns `EAI_ERR_CONNECT`.
- QoS 1/2 messages are never acknowledged (no PUBACK/PUBREC).

**subscribe** sends SUBSCRIBE for one topic filter (at most 246 bytes) at requested QoS 0. It then waits for a 5-byte SUBACK with a matching packet id and a return code of 2 or less. A bad SUBACK drops the connection and returns `EAI_ERR_PROTOCOL`. `callback` is ignored, so poll `read`.

**disconnect** sends DISCONNECT when connected, closes the socket, sets `EAI_CONN_DISCONNECTED`, and returns `EAI_OK`.

The code never sends PINGREQ (the constant is defined but unused). A broker may therefore close a session that stays idle longer than about 1.5 times the 60 s keep-alive.

Bare-metal stubs: every op returns `EAI_ERR_UNSUPPORTED`, and `read` sets `*bytes_read = 0` (`tests/test_mqtt.c:547`).

## OPC-UA (`eai_connector_opcua_ops`, name `"opcua"`) - Experimental

As the header says, this connector **only performs the OPC-UA TCP Hello/Acknowledge transport handshake**. There is no SecureChannel (OPN), no Session, and no Read, Write or Browse service. `subscribe` is `NULL`.

**connect params**

| Key | Default | Notes |
|-----|---------|-------|
| `endpoint` | `opc.tcp://localhost:4840` | non-empty, < 256 chars. Parsed as `[opc.tcp://]host[:port][/path]`; port defaults to 4840. The host is cut to 127 chars. Host must be non-empty and port 1..65535, otherwise `EAI_ERR_INVALID`. |
| `timeout_ms` | `5000` | decimal integer 1..3600000 |

Before validating, connect tears down any earlier socket. Every failure with a non-NULL `conn` sets `EAI_CONN_ERROR`: `EAI_ERR_INVALID` for bad params, `EAI_ERR_CONNECT` for network or handshake failures. The HEL message advertises 64 KiB send and receive buffers and no message or chunk limits. The reply must start with `ACK` and report a length of exactly 28 bytes. The ACK body is read but its fields are not checked.

**read / write** check their arguments (`EAI_ERR_INVALID` for an empty node id, or for `data == NULL` with `data_len > 0`) and the connection (`EAI_ERR_CONNECT`). Otherwise they log a warning and return `EAI_ERR_UNSUPPORTED`. They never touch the caller's buffer and never send anything (`tests/test_framework.c:989-1110`).

**disconnect** closes the socket and returns `EAI_OK`, even when the connector was never connected.

## Modbus TCP (`eai_connector_modbus_ops`, name `"modbus"`)

**connect params** (`connector_modbus.c:110-133`)

| Key | Default | Parsing |
|-----|---------|---------|
| `host` | `localhost` | copied, cut to 255 chars |
| `port` | `502` | `atoi`, not range-checked |
| `slave_id` | `1` | `atoi`, sent as the MBAP Unit ID (low 8 bits) |
| `timeout_ms` | `5000` | `atoi`; ignored unless > 0 |

Unlike MQTT and OPC-UA, Modbus `connect` does not check `conn`, `params` or `NULL` keys and values. On failure it returns `EAI_ERR_CONNECT` but leaves `conn->state` unchanged. It does `memset` the shared context without closing an earlier socket.

**read** sends function code 0x03 (Read Holding Registers) for **one** register. `address` is parsed with `strtoul(addr, NULL, 0)`, so decimal, `0x` hex or leading-0 octal work, and invalid text becomes 0. The response is checked: transaction id, protocol id 0, Unit ID, MBAP length 2..254, function code, and byte count 2. The 16-bit value is written to `buf` as a **decimal ASCII string** (for example `"1234"`), and `*bytes_read` is the string length. Return codes:
- `EAI_ERR_INVALID` if `address` or `buf` is `NULL`, `buf_size` is 0, the string does not fit in `buf`, or the device sent a Modbus exception response.
- `EAI_ERR_PROTOCOL` for malformed or mismatched frames.
- `EAI_ERR_CONNECT` if not connected, or on an I/O failure or timeout (the connection is dropped).

**write** sends function code 0x06 (Write Single Register). The value comes from `data` like this:
- if `data_len == 2`, the two bytes are a **raw big-endian uint16**. A 2-byte string such as `"7\0"` or `"12"` is therefore *not* parsed as text.
- otherwise, the bytes up to the first NUL (or `data_len`) must be 1..31 chars and are parsed with `strtoul(..., 0)`. The result is truncated to 16 bits.

The device's echo must match the address and value, otherwise `EAI_ERR_PROTOCOL`. An exception response gives `EAI_ERR_INVALID`.

Function codes 0x04 and 0x10 are defined but not used. There is no multi-register, coil or discrete-input access. `subscribe` is `NULL`.

Bare-metal stub: `connect`, `disconnect`, `read` and `write` all point to one function with the `connect` signature, which returns `EAI_ERR_UNSUPPORTED` (see Limitations).

## CAN (`eai_connector_can_ops`, name `"can"`)

**connect params**: `interface` (default `can0`, cut to 31 chars) and `bitrate` (default `500000`, `atoi`). `bitrate` is only logged. It is **not applied** to the interface. Set the bitrate outside the program (for example with `ip link set can0 type can bitrate 500000`).

**On Linux** (`__linux__`), connect opens a `PF_CAN`/`SOCK_RAW`/`CAN_RAW` socket and binds it to the interface. On failure it returns `EAI_ERR_CONNECT` without changing `conn->state`.
- `read` blocks on `read()` for one classic `struct can_frame`. A short read returns `EAI_ERR_INVALID`.
- If `address` is not `NULL`, it is parsed with `strtoul(..., 0)` and compared with the frame's 11-bit standard id (`can_id & CAN_SFF_MASK`). A frame that does not match is **consumed and discarded**, and the call returns `EAI_OK` with `*bytes_read = 0`.
- Up to `min(can_dlc, buf_size)` data bytes are copied.
- `write` sends one frame. `address` is parsed as the CAN id and passed straight into `can_id`, so the EFF, RTR and ERR flag bits are whatever the parsed value contains. `data_len` must be 8 or less (`EAI_ERR_INVALID` otherwise).
- There are no kernel CAN filters, no CAN FD and no extended-id filtering.

**On other hosts** (Windows, macOS, and anything without `__linux__`), the connector has no real CAN access:
- `connect` logs a warning and always succeeds.
- `read` always returns the fixed bytes `01 02 03 04 05 06 07 08` (cut to `buf_size`) with `EAI_OK`. This data is invented.
- `write` only logs and returns `EAI_OK`.

Do not treat data from this mode as real bus traffic. `subscribe` is `NULL`.

None of the CAN ops checks for a `NULL` `conn`, `buf` or (in `write`) `address`.

## Example

The snippet below follows `tests/test_mqtt.c:294-350` (the test runs a mock broker on loopback). It uses only public APIs:

```c
#include "eai_fw/connector.h"
#include <stdio.h>

int publish_and_poll(void)
{
    eai_fw_connector_mgr_t mgr;
    eai_fw_conn_mgr_init(&mgr);
    eai_fw_conn_add(&mgr, "plant-mqtt", &eai_connector_mqtt_ops);

    eai_fw_connector_t *c = eai_fw_conn_find(&mgr, "plant-mqtt");
    eai_kv_t params[] = {
        { "broker", "127.0.0.1" },
        { "port", "1883" },
        { "timeout_ms", "1000" },
    };
    if (c->ops->connect(c, params, 3) != EAI_OK || c->state != EAI_CONN_CONNECTED)
        return -1;

    c->ops->subscribe(c, "sensors/temp", NULL);      /* callback is ignored */
    c->ops->write(c, "sensors/temp", "23.5", 4);     /* QoS 0 publish */

    char buf[64];
    size_t n = 0;
    eai_status_t s = c->ops->read(c, "sensors/temp", buf, sizeof(buf), &n);
    if (s == EAI_OK && n > 0)
        printf("got: %s\n", buf);                    /* buf is NUL-terminated */
    else
        printf("read: %s\n", eai_status_str(s));

    eai_fw_conn_disconnect_all(&mgr);
    return 0;
}
```

The CLI framework mode (`cli/src/main.c:186-224`) adds connectors by name from the config and calls `eai_fw_conn_connect_all(&conn_mgr, NULL, 0)`, so every connector there uses its defaults.

## Adding a connector

1. Write the five functions with the exact vtable signatures, and define a `const eai_connector_ops_t` using type `EAI_CONN_CUSTOM` (or a new enum value, if you add one to `connector.h`). Set `subscribe` (or any op you do not support) to `NULL`, or to a function that returns `EAI_ERR_UNSUPPORTED`. The manager and orchestrator check for `NULL` `connect`, `disconnect`, `read` and `write` before calling them.
2. Keep per-instance state behind `conn->ctx`. Prefer allocating it per instance over a single static, so that several instances can coexist.
3. Follow the conventions the newer connectors use (MQTT, OPC-UA):
   - check `conn`, `params` and keys first;
   - return `EAI_ERR_INVALID` for bad input, `EAI_ERR_CONNECT` for transport failures or when not connected, `EAI_ERR_PROTOCOL` for malformed peer data, and `EAI_ERR_UNSUPPORTED` for missing features;
   - set `conn->state` to `EAI_CONN_CONNECTED`, `EAI_CONN_ERROR` or `EAI_CONN_DISCONNECTED`;
   - set `*bytes_read = 0` on early exits;
   - never return made-up data.
4. Put any socket code inside `#ifdef EAI_HAS_HOST_SOCKETS`, with stubs that have the **correct** signatures, so that `Generic` cross builds still compile.
5. To ship it as a built-in, add the `.c` file to `add_library(eai_framework ...)` in `framework/CMakeLists.txt` and an `extern const eai_connector_ops_t ...;` line in `connector.h`. To make it selectable from the CLI config, extend the name dispatch in `cli/src/main.c`. Otherwise, register it at run time with `eai_fw_conn_add(&mgr, "name", &my_ops)`.
6. Add a test with a loopback mock peer, in the style of `tests/test_modbus.c` or `tests/test_mqtt.c`.

## Limitations

- OPC-UA cannot read or write data. Modbus reads and writes only one holding register per call. MQTT is QoS-0 publish, poll-based receive with no topic routing, no keep-alive pings and no TLS. CAN has no real I/O off Linux.
- There is one global session per protocol, and the code has no locking.
- `eai_fw_conn_connect_all` always returns `EAI_OK` and passes the same parameters to every connector.
- The Modbus and CAN connectors check their inputs less strictly than MQTT and OPC-UA. Modbus and CAN connect failures do not set `EAI_CONN_ERROR`.
- In the bare-metal Modbus stub, one function of type `eai_status_t (*)(eai_fw_connector_t *, const eai_kv_t *, int)` is assigned to the `disconnect`, `read` and `write` slots, whose types differ. That is an incompatible-pointer assignment in C. CI does not catch it, because `ci/build-arm-cross.sh` builds with `-DEAI_BUILD_FRAMEWORK=OFF`.
- There are no tests for the manager functions or the CAN connector.
