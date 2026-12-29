# common: tool registry and built-in tools

A *tool* in eAI is a named C function that an agent can call with key/value
string arguments, for example `mqtt.publish(topic=..., payload=...)`. The tool
registry (`tool.h`, `tool_registry.c`) is a fixed-size array of tool
descriptors held in caller-owned memory. It supports register, find, execute
and list operations. `tools_builtin.c` registers seven built-in tools. Most of
them are **simulations**: they check their arguments, log, and return a JSON
string, but do not talk to MQTT, sensors or a preference store. Only
`http.get` does real I/O. The registry stores a parameter schema and a
permission list for each tool, but **does not enforce either**. Argument
checks happen inside each tool, and permission checks are left to the caller
(see `security.h`).

## Source files

- `common/include/eai/tool.h`: types, limits and registry API
- `common/src/tool_registry.c`: registry implementation
- `common/include/eai/tools_builtin.h`: built-in registration functions
- `common/src/tools_builtin.c`: built-in tool implementations
- Callers: `min/src/agent.c` (parses `CALL:name(k=v, ...)` from model output),
  `framework/src/orchestrator.c` (`EAI_STEP_TOOL_CALL` steps),
  `cli/src/main.c` (`eai tools` lists the built-ins)
- Tests: `tests/test_common.c` (`test_tool_registry`, `test_tool_exec`),
  `tests/test_tool.c`

## Limits

| Macro | Value | Meaning |
|---|---:|---|
| `EAI_TOOL_MAX_PARAMS` | 16 | size of `eai_tool_t.params[]` |
| `EAI_TOOL_MAX_PERMISSIONS` | 8 | size of `eai_tool_t.permissions[]` |
| `EAI_TOOL_NAME_MAX` | 64 | size of `eai_tool_t.name` (63 chars + NUL) |
| `EAI_TOOL_REGISTRY_MAX` | 64 | most tools a registry can hold |

`eai_tool_result_t.data` is a fixed 4096-byte buffer.

## Types

```c
typedef enum {
    EAI_PARAM_STRING,
    EAI_PARAM_INT,
    EAI_PARAM_FLOAT,
    EAI_PARAM_BOOL,
    EAI_PARAM_BYTES,
} eai_param_type_t;

typedef struct {
    const char      *name;
    eai_param_type_t type;
    bool             required;
} eai_tool_param_t;

typedef struct {
    char             data[4096];
    size_t           len;
    eai_status_t     status;
} eai_tool_result_t;

typedef eai_status_t (*eai_tool_exec_fn)(
    const eai_kv_t    *args,
    int                arg_count,
    eai_tool_result_t *result
);

typedef struct {
    char              name[EAI_TOOL_NAME_MAX];
    const char       *description;
    eai_tool_param_t  params[EAI_TOOL_MAX_PARAMS];
    int               param_count;
    const char       *permissions[EAI_TOOL_MAX_PERMISSIONS];
    int               permission_count;
    eai_tool_exec_fn  exec;
} eai_tool_t;

typedef struct {
    eai_tool_t tools[EAI_TOOL_REGISTRY_MAX];
    int        count;
} eai_tool_registry_t;
```

How the fields are used:

- `params[]` / `param_count` is a **descriptive schema only**. Nothing in
  `common/` reads it after registration: `eai_tool_exec()` does not check that
  required parameters are present, that types match, or that unknown keys are
  rejected. Every argument arrives as a string (`eai_kv_t`), whatever its
  declared type, and each tool's `exec` function parses and checks it.
- `permissions[]` / `permission_count` holds permission strings such as
  `"mqtt:write"`. The registry does not check them. A caller that wants
  enforcement passes `tool->permissions` and `tool->permission_count` to
  `eai_security_check_tool()` (`security.h`) before calling `eai_tool_exec()`.
  As observed, neither `min/src/agent.c` nor `framework/src/orchestrator.c`
  does this before executing a tool.
- `description`, `params[i].name` and `permissions[i]` are **borrowed
  pointers**. Registration copies the struct with `memcpy`, so only `name` (an
  inline array) is copied as a string. The pointed-to strings must outlive the
  registry. The built-ins use string literals.
- `eai_tool_registry_t` is large: on x86_64 MinGW, `sizeof(eai_tool_t)` is
  416 bytes and `sizeof(eai_tool_registry_t)` is 26632 bytes. Avoid putting it
  on small embedded stacks.

## Registry API

```c
eai_status_t eai_tool_registry_init(eai_tool_registry_t *reg);
eai_status_t eai_tool_register(eai_tool_registry_t *reg, const eai_tool_t *tool);
eai_tool_t  *eai_tool_find(eai_tool_registry_t *reg, const char *name);
eai_status_t eai_tool_exec(eai_tool_t *tool, const eai_kv_t *args, int arg_count, eai_tool_result_t *result);
void         eai_tool_registry_list(const eai_tool_registry_t *reg);
```

| Function | Behaviour |
|---|---|
| `eai_tool_registry_init` | Zeroes the whole registry. `EAI_ERR_INVALID` if `reg` is NULL. |
| `eai_tool_register` | `EAI_ERR_INVALID` if `reg` or `tool` is NULL. `EAI_ERR_NOMEM` (logged at ERROR) if `count >= EAI_TOOL_REGISTRY_MAX`. `EAI_ERR_INVALID` (logged at WARN) if a tool with the same `name` is already registered; the comparison is exact and case-sensitive. Otherwise it copies `*tool` into the next slot. There is no check that `name` is non-empty or NUL-terminated, or that `exec` is non-NULL. |
| `eai_tool_find` | Linear search by exact name. Returns a pointer into `reg->tools[]`, or NULL if not found or if either argument is NULL. The pointer stays valid as long as the registry does. There is no unregister function, so entries never move. |
| `eai_tool_exec` | `EAI_ERR_INVALID` if `tool` or `result` is NULL. `EAI_ERR_UNSUPPORTED` (logged) if `tool->exec` is NULL. Otherwise it zeroes `*result`, calls `tool->exec(args, arg_count, result)`, stores the return value in `result->status`, and returns it. `args` may be NULL only when `arg_count` is 0. The built-ins dereference `args[i].key` with no NULL check. |
| `eai_tool_registry_list` | Prints `Registered tools (N):` and then `  [i] name — description` for each entry to **stdout** (not the log stream). No-op on NULL. |

Thread safety: nothing is locked. Registering while another thread finds or
executes tools is a data race. Concurrent `eai_tool_find` and `eai_tool_exec`
calls on a registry that is no longer changing only read it. Whether the tools
themselves are reentrant depends on each tool: `device.read_sensor` calls
`rand()`, for example.

### Writing a tool

```c
static eai_status_t echo_exec(const eai_kv_t *args, int arg_count,
                              eai_tool_result_t *result)
{
    const char *text = NULL;
    for (int i = 0; i < arg_count; i++)
        if (strcmp(args[i].key, "text") == 0) text = args[i].value;

    if (!text) {                       /* required-arg check is the tool's job */
        snprintf(result->data, sizeof(result->data), "error: text required");
        result->len = strlen(result->data);
        return EAI_ERR_INVALID;
    }
    snprintf(result->data, sizeof(result->data), "%s", text);
    result->len = strlen(result->data);
    return EAI_OK;
}

eai_tool_t tool = {0};
strncpy(tool.name, "demo.echo", EAI_TOOL_NAME_MAX - 1);
tool.description = "Echo the text argument";
tool.params[0] = (eai_tool_param_t){"text", EAI_PARAM_STRING, true};
tool.param_count = 1;
tool.exec = echo_exec;
eai_tool_register(&reg, &tool);
```

The convention used by every built-in: on failure, write a short message to
`result->data`, set `result->len`, and return a non-OK status. On success,
write JSON. `eai_tool_exec()` copies the return value into `result->status`
afterwards, so the tool does not need to set it.

## Built-in tools

```c
eai_status_t eai_tools_register_builtins(eai_tool_registry_t *reg);

eai_status_t eai_tool_mqtt_publish_register(eai_tool_registry_t *reg);
eai_status_t eai_tool_device_read_sensor_register(eai_tool_registry_t *reg);
eai_status_t eai_tool_http_get_register(eai_tool_registry_t *reg);
```

`eai_tools_register_builtins()` returns `EAI_ERR_INVALID` for a NULL `reg`.
Otherwise it registers the tools below in table order and returns the first
failure. Tools registered before a failure stay registered, so calling it
twice on the same registry returns `EAI_ERR_INVALID` (duplicate name) and
changes nothing. On success it logs `registered N built-in tools`. On a host
build it registers 7 tools. Without `EAI_HAS_HOST_SOCKETS`, `http.get` is
skipped and it registers 6.

Only three tools have public per-tool registration functions. The
`preference.*`, `feedback.record` and `model.status` registration functions
are `static` and can only be reached through `eai_tools_register_builtins()`.

| Name | Params (type, required) | Permission | What it actually does |
|---|---|---|---|
| `mqtt.publish` | `topic` (STRING, yes), `payload` (STRING, yes), `qos` (INT, no; default 0) | `mqtt:write` | **Simulated.** Logs the topic, QoS and payload at INFO and returns `{"status":"published","topic":"<topic>","qos":<n>}`. Nothing is sent to a broker. `qos` is parsed with `atoi` and is not range-checked. |
| `device.read_sensor` | `sensor_id` (STRING, yes), `type` (STRING, no) | `sensor:read` | **Simulated.** Returns `{"sensor_id":"<id>","value":<v>,"unit":"C","timestamp":<unix>}`, where `v = 23.5 + (rand() % 100) / 10.0`, a pseudo-random 23.5 to 33.4. `type` is only logged. No hardware is read. |
| `http.get` | `url` (STRING, yes), `timeout` (INT, no; default 5000) | `network:http` | **Real plain-HTTP request** over BSD sockets or Winsock; details below. Only built when `EAI_HAS_HOST_SOCKETS` is defined. |
| `preference.set` | `key` (STRING, yes), `value` (STRING, yes) | `preference:write` | **Simulated.** Logs and returns `{"status":"stored","key":"<key>"}`. Nothing is stored. It does not call `eai_pref_set()`. |
| `preference.get` | `key` (STRING, yes) | `preference:read` | **Simulated.** Always returns `{"key":"<key>","value":null,"found":false}`. |
| `feedback.record` | `score` (FLOAT, yes), `context` (STRING, no) | `feedback:write` | **Simulated.** Parses `score` with `atof` (no range check; non-numeric text becomes 0), logs, and returns `{"status":"recorded","score":<s>}`. It does not call `eai_feedback_record()`. |
| `model.status` | none | `model:read` | **Fixed response.** Always returns `{"model":"unknown","adapter_loaded":false,"training_steps":0}`. |

When a required argument is missing, each tool returns `EAI_ERR_INVALID` with
a message such as `error: topic and payload required` in `result->data`.

None of the tools escape argument values before putting them into the JSON
string. A `topic`, `key`, `sensor_id` or URL containing `"` or `\` produces
invalid JSON. Output longer than the 4096-byte result buffer is cut off by
`snprintf`.

### `http.get` in detail

1. A URL beginning with `https://` returns `EAI_ERR_UNSUPPORTED` and
   `{"status":0,"error":"HTTPS requires TLS support"}`. The prefix `http://`
   is optional and is stripped if present.
2. The URL is split into `host` (up to 255 characters), optional `:port`
   (parsed with `atoi`, default 80) and `path` (up to 511 characters, default
   `/`).
3. On Windows, `WSAStartup` is called on every request. `WSACleanup` is never
   called.
4. The host is resolved with `getaddrinfo` using `AF_INET` only (no IPv6).
   Failure gives `EAI_ERR_CONNECT` and `{"status":0,"error":"DNS resolve failed for <host>"}`.
   A socket or `connect` failure also returns `EAI_ERR_CONNECT`, with a
   matching error JSON.
5. It sends `GET <path> HTTP/1.1` with `Host`, `User-Agent: eAI/1.0`,
   `Accept: */*` and `Connection: close`. The return value of `send` is not
   checked.
6. It reads up to 4095 bytes of the response; anything beyond that is
   discarded. **The `timeout` argument is parsed but ignored** (`(void)timeout`).
   No socket timeout is set, so a server that stalls can block the caller
   indefinitely.
7. The status code is taken from the first line when it starts with `HTTP/`.
   The body is whatever follows the first `\r\n\r\n`, capped at 3996 bytes.
   Chunked encoding is not decoded.
8. It returns `EAI_OK` with
   `{"status":<code>,"url":"<url>","body_len":<n>,"body":"<raw body>"}`. A
   non-2xx HTTP status still returns `EAI_OK`, so callers must inspect
   `status`. The raw body is not JSON-escaped.

Without `EAI_HAS_HOST_SOCKETS` (bare-metal, `CMAKE_SYSTEM_NAME=Generic`; see
`common/CMakeLists.txt`), `eai_tool_http_get_register()` returns
`EAI_ERR_UNSUPPORTED` and registers nothing.

## Example

Adapted from `tests/test_common.c` and the CLI `eai tools` command:

```c
#include <stdio.h>
#include "eai/common.h"
#include "eai/tools_builtin.h"

int main(void)
{
    static eai_tool_registry_t reg;      /* large: keep it off small stacks */
    eai_tool_registry_init(&reg);
    if (eai_tools_register_builtins(&reg) != EAI_OK) return 1;
    eai_tool_registry_list(&reg);

    eai_kv_t args[] = { {"topic", "plant/line1"}, {"payload", "start"} };
    eai_tool_t *t = eai_tool_find(&reg, "mqtt.publish");
    eai_tool_result_t res;
    eai_status_t s = eai_tool_exec(t, args, 2, &res);
    printf("%s -> %s\n", eai_status_str(s), res.data);
    /* OK -> {"status":"published","topic":"plant/line1","qos":0} */
    return 0;
}
```

To enforce the declared permissions, check them before executing:

```c
eai_security_ctx_t sec;
eai_security_ctx_init(&sec, "agent-1");
eai_security_grant(&sec, "mqtt:*");
if (!eai_security_check_tool(&sec, t->permissions, t->permission_count))
    return EAI_ERR_PERMISSION;
```

## Limitations

- Six of the seven built-ins are simulations that report success without
  doing the action their name describes. Do not rely on them for real device,
  MQTT or preference I/O.
- The parameter schema and permissions are metadata only. The registry does
  not validate arguments or enforce permissions.
- There is no unregister or replace operation, and duplicate names are
  rejected.
- `http.get` ignores `timeout`, has no TLS, supports IPv4 only, truncates
  responses at about 4 KB, and returns unescaped JSON.
- There is no locking.
