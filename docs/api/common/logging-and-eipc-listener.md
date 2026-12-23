# common: logging and the EIPC listener

This page covers two small, unrelated parts of `common/`. **Logging**
(`log.h`, `log.c`) is the process-wide logger used by every eAI module: a
global severity threshold, a global output stream (default `stderr`), and the
`EAI_LOG_*` macros, which print timestamped, ANSI-coloured lines. The
**EIPC listener** (`eipc_listener.h`, `eipc_listener.c`) is an optional
server-side adapter over the external eIPC C SDK. It lets eAI accept one
client connection (for example from ENI, the neural interface, or ebot) and
receive *intent* or *chat* messages and send replies. It exists only when the
build is configured with `-DEAI_EIPC_ENABLED=ON`. With the default `OFF`
there is no stub: the header declares nothing and the source file is not
compiled.

## Source files

- `common/include/eai/log.h`, `common/src/log.c`
- `common/include/eai/eipc_listener.h`, `common/src/eipc_listener.c`
- Build wiring: `CMakeLists.txt` (`EAI_EIPC_ENABLED` option and eIPC SDK
  subdirectory), `common/CMakeLists.txt` (adds the listener source and the
  compile definition)
- User of the listener: `cli/src/main.c` (`eai serve`)
- CI: `.github/workflows/ci.yml` job `build-eipc`, which only compiles with
  EIPC on and runs no tests

---

## Logging

### API

```c
void eai_log_set_level(eai_log_level_t level);
eai_log_level_t eai_log_get_level(void);
void eai_log_set_output(FILE *fp);
FILE *eai_log_get_output(void);
void eai_log_write(eai_log_level_t level, const char *module, const char *fmt, ...);

#define EAI_LOG_TRACE(mod, ...) eai_log_write(EAI_LVL_TRACE, mod, __VA_ARGS__)
#define EAI_LOG_DEBUG(mod, ...) eai_log_write(EAI_LVL_DEBUG, mod, __VA_ARGS__)
#define EAI_LOG_INFO(mod, ...)  eai_log_write(EAI_LVL_INFO,  mod, __VA_ARGS__)
#define EAI_LOG_WARN(mod, ...)  eai_log_write(EAI_LVL_WARN,  mod, __VA_ARGS__)
#define EAI_LOG_ERROR(mod, ...) eai_log_write(EAI_LVL_ERROR, mod, __VA_ARGS__)
#define EAI_LOG_FATAL(mod, ...) eai_log_write(EAI_LVL_FATAL, mod, __VA_ARGS__)
```

Levels come from `eai_log_level_t` in `types.h`, in ascending order:
`EAI_LVL_TRACE`, `EAI_LVL_DEBUG`, `EAI_LVL_INFO`, `EAI_LVL_WARN`,
`EAI_LVL_ERROR`, `EAI_LVL_FATAL`.

### State and defaults

| State | Default | Set with |
|---|---|---|
| threshold | `EAI_LVL_INFO`: TRACE and DEBUG are dropped | `eai_log_set_level()` |
| output stream | `NULL`, meaning write to `stderr` | `eai_log_set_output()` |

Both live in file-scope globals in `log.c`, so they apply to the whole process
and every module.

- `eai_log_set_level()` stores the value without checking it. A value above
  `EAI_LVL_FATAL`, such as `(eai_log_level_t)6`, therefore silences all
  output.
- `eai_log_get_output()` returns exactly what was set. With the default it
  returns `NULL`, not `stderr`.
- `eai_log_set_output(NULL)` goes back to `stderr`. The logger never opens or
  closes streams: the caller owns the `FILE *` and must keep it open while it
  is installed.

### `eai_log_write()` behaviour

1. It returns without output if `level` is outside `EAI_LVL_TRACE..EAI_LVL_FATAL`,
   if `level` is below the threshold, or if `fmt` is NULL.
2. It formats the local time as `HH:MM:SS` with `localtime()` and `strftime`.
   If `localtime()` fails, it prints `??:??:??`.
3. It writes `<colour>HH:MM:SS [LEVEL] module: `, then the formatted message,
   then `\033[0m\n`, and calls `fflush()`. A NULL `module` prints as `?`.

Colours: TRACE gray `\033[90m`, DEBUG cyan `\033[36m`, INFO green
`\033[32m`, WARN yellow `\033[33m`, ERROR red `\033[31m`, FATAL magenta
`\033[35m`. **The escape codes are always written**, including when the
output is a file or pipe; there is no TTY detection and no way to turn colour
off. Strip them when parsing logs, for example with
`sed 's/\x1b\[[0-9;]*m//g'`.

Example line (escape codes removed):

```
19:48:38 [INFO] tools: registered 7 built-in tools
```

- `EAI_LVL_FATAL` only logs. It does not abort or exit.
- The message has no length limit of its own (it is passed straight to
  `vfprintf`). A trailing newline is always added, so do not end `fmt` with
  `\n`.
- Each call makes three separate stdio writes (prefix, message, suffix). Lines
  from different threads can interleave.

### Thread safety

Not thread-safe as observed. The threshold and stream are unsynchronised
globals. `localtime()` returns a pointer to shared static storage and is not
reentrant. Each line takes several `fprintf` calls with no lock around them.
Per-call stdio locking keeps a single `fprintf` intact on most C libraries,
but a whole line can still be split by output from another thread.

### Module tags used in `common/`

`"runtime"`, `"manifest"`, `"tool-reg"`, `"tools"`, `"security"`,
`"eipc-listener"` (and `"config"` in `config.c`). Most other modules define
their own `LOG_MOD` string.

### Example

From the `log.h` header comment:

```c
eai_log_set_level(EAI_LVL_INFO);
eai_log_write(EAI_LVL_WARN,  "net", "link down after %d retries", 3);
eai_log_write(EAI_LVL_DEBUG, "net", "below threshold, dropped");
eai_log_write(EAI_LVL_WARN,  NULL,  "module tag omitted");
eai_log_write(EAI_LVL_WARN,  "net", NULL);   /* no-op */
```

Sending logs to a file:

```c
FILE *fp = fopen("eai.log", "a");
if (fp) eai_log_set_output(fp);
EAI_LOG_INFO("app", "started");
/* ... */
eai_log_set_output(NULL);   /* back to stderr before closing */
if (fp) fclose(fp);
```

---

## EIPC listener

### Build option `EAI_EIPC_ENABLED`

| | `EAI_EIPC_ENABLED=OFF` (default) | `EAI_EIPC_ENABLED=ON` |
|---|---|---|
| eIPC SDK | not referenced | top-level `CMakeLists.txt` runs `add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../eipc/sdk/c ...)`, so a sibling checkout named `eipc/` next to `eAI/` is **required** |
| `common/src/eipc_listener.c` | not compiled | added to `eai_common` |
| `EAI_EIPC_ENABLED` macro | not defined | defined `PUBLIC` on `eai_common` |
| link | n/a | `eai_common` links `eipc_c` `PUBLIC` |
| `eai/eipc_listener.h` | includes `eai/types.h` and declares **nothing** | includes `eipc.h` and declares the type and functions below |
| `eai serve` (CLI) | prints `EIPC not enabled. Rebuild with -DEAI_EIPC_ENABLED=ON` and exits 1 | runs the server loop |

There is no stub implementation. Code that uses the listener must itself be
wrapped in `#ifdef EAI_EIPC_ENABLED`, as `cli/src/main.c` is. The same flag
also enables `bci/src/bci_eipc.c` (not covered here). The CI job `build-eipc`
checks out `embeddedos-org/eIPC` at a pinned commit next to eAI and only
builds. No listener tests exist.

### Type

```c
typedef struct {
    eipc_server_t server;
    eipc_conn_t   active_conn;
    bool          listening;
    bool          has_client;
    uint64_t      received_count;
    uint64_t      ack_count;
} eai_eipc_listener_t;
```

A listener holds one server socket and **one** active client connection.
`received_count` counts intents and chats received successfully. `ack_count`
counts acks **and** chat responses sent successfully.

### API

```c
eai_status_t eai_eipc_listener_init(eai_eipc_listener_t *listener);
eai_status_t eai_eipc_listener_start(eai_eipc_listener_t *listener,
                                      const char *address, const char *hmac_key);
eai_status_t eai_eipc_listener_accept(eai_eipc_listener_t *listener);
eai_status_t eai_eipc_listener_receive_intent(eai_eipc_listener_t *listener,
                                               char *intent, size_t intent_size,
                                               float *confidence);
eai_status_t eai_eipc_listener_send_ack(eai_eipc_listener_t *listener,
                                         const char *request_id, const char *status);
void         eai_eipc_listener_close(eai_eipc_listener_t *listener);
void         eai_eipc_listener_stats(const eai_eipc_listener_t *listener);
eai_status_t eai_eipc_listener_receive_chat(eai_eipc_listener_t *listener,
                                             char *prompt, size_t prompt_size,
                                             char *session_id, size_t session_size);
eai_status_t eai_eipc_listener_send_chat_response(eai_eipc_listener_t *listener,
                                                    const char *session_id,
                                                    const char *response);
```

| Function | Preconditions (else `EAI_ERR_INVALID`) | Behaviour and errors |
|---|---|---|
| `init` | `listener` non-NULL | Zeroes the struct and calls `eipc_server_init()`. SDK failure gives `EAI_ERR_RUNTIME`. |
| `start` | `listener`, `address`, `hmac_key` non-NULL | `eipc_server_listen(&server, address, hmac_key)`. Failure gives `EAI_ERR_CONNECT`. Success sets `listening` and logs `listening on <address>`. The address format and HMAC handling belong to the eIPC SDK. |
| `accept` | `listening` | Calls `eipc_server_accept()`, which waits for a client (the blocking behaviour belongs to the SDK transport). Failure gives `EAI_ERR_CONNECT`. Success sets `has_client`. Calling it again overwrites `active_conn` **without closing** the previous connection. |
| `receive_intent` | `has_client`, `intent`, `confidence` non-NULL | Calls `eipc_server_receive()` for the next message; failure gives `EAI_ERR_IO`. If `msg_type != EIPC_MSG_INTENT`, it returns `EAI_ERR_PROTOCOL` and the message is **discarded**. The payload is parsed with `eipc_intent_from_json()`; a parse failure gives `EAI_ERR_PROTOCOL`. The intent string is copied into `intent` (truncated to `intent_size - 1`, NUL-terminated) and the confidence into `*confidence`. The intent's `session_id` is not returned. |
| `send_ack` | `has_client`, `status` non-NULL | If `request_id` is NULL or `""`, it generates one with `eipc_generate_request_id()`. Then `eipc_server_send_ack()`; failure gives `EAI_ERR_IO`. |
| `receive_chat` | `has_client`, `prompt` non-NULL | Like `receive_intent`, but expects `EIPC_MSG_CHAT` and parses with `eipc_chat_request_from_json()`. Copies `user_prompt` into `prompt`, and `session_id` into `session_id` when that pointer is non-NULL and `session_size > 0`. The request's `model` and `max_tokens` are ignored. |
| `send_chat_response` | `has_client`, `response` non-NULL | Builds an `eipc_chat_response_t` (session id, response text; `model` and `tokens_used` left zero), serialises it to JSON in a stack buffer of `EIPC_MAX_PAYLOAD` bytes (failure gives `EAI_ERR_IO`), and sends an `EIPC_MSG_CHAT` message with source `"eai-server"`. A send failure gives `EAI_ERR_IO`. |
| `close` | (no-op on NULL) | Closes the client connection if `has_client` and the server if `listening`, clears both flags, and logs the counters. The counters are kept. |
| `stats` | (no-op on NULL) | Prints `listening`, `has_client`, `received` and `acked` to **stdout**. |

**What it listens for:** only two inbound message types are handled,
`EIPC_MSG_INTENT` (an intent label plus confidence, for example from a
neural interface) and `EIPC_MSG_CHAT` (a user prompt plus session id). Each
receive call expects one specific type. Any other message type, including
the other of the two, is rejected with `EAI_ERR_PROTOCOL` and lost.
Callers that need both types on one connection cannot do it with this API.

**Buffer sizes:** `intent_size` and `prompt_size` **must be at least 1**. The
code computes `size - 1` with no zero check, so `0` wraps to `SIZE_MAX` and
writes out of bounds. In the eIPC checkout inspected for this page, intents
are limited to 64 bytes (`EIPC_INTENT_MAX`), session ids to 64
(`EIPC_SESSION_ID_MAX`) and payloads to 4096 (`EIPC_MAX_PAYLOAD`). Those
constants come from the SDK, not from eAI, and may change with it. A response
close to 4096 bytes may not fit once wrapped in JSON, and then
`send_chat_response` returns `EAI_ERR_IO`.

**Blocking and threading:** `accept` and both receive calls wait inside the eIPC SDK (inferred from the SDK transport; not tested here), and there
are no timeouts at this layer. Nothing is locked: use one listener from one
thread, or synchronise externally.

### How `eai serve` uses it

`cli/src/main.c` with EIPC enabled: `eai serve --port PORT --hmac-key KEY`
(`--port` defaults to `9090`; `--hmac-key` is required). It listens on
`127.0.0.1:<port>`, which is hard-coded to loopback, and accepts one client.
It then loops: `receive_intent` into a 64-byte buffer, run the min agent with
goal `"Execute neural intent: <intent> (confidence: <c>)"`, and
`send_ack(listener, "", "ok")`. The loop ends on the first receive error,
including a non-intent message. The CLI ignores the return values of `init`,
`start` and `accept`. Chat messages are not handled by `eai serve`.

### Example

The same sequence the CLI uses, with error checks added:

```c
#ifdef EAI_EIPC_ENABLED
#include "eai/eipc_listener.h"

int serve_once(const char *addr, const char *key)
{
    eai_eipc_listener_t l;
    if (eai_eipc_listener_init(&l) != EAI_OK) return 1;
    if (eai_eipc_listener_start(&l, addr, key) != EAI_OK) return 1;
    if (eai_eipc_listener_accept(&l) != EAI_OK) { eai_eipc_listener_close(&l); return 1; }

    char intent[64];
    float conf = 0.0f;
    eai_status_t s = eai_eipc_listener_receive_intent(&l, intent, sizeof(intent), &conf);
    if (s == EAI_OK)
        eai_eipc_listener_send_ack(&l, NULL, "ok");   /* request id auto-generated */

    eai_eipc_listener_close(&l);
    return s == EAI_OK ? 0 : 1;
}
#endif
```

## Limitations

- Logging: global state with no locking. ANSI colour is always on.
  `localtime()` is not reentrant. FATAL does not stop the process.
- Listener: one client at a time. eAI adds no timeout to the accept and receive calls. Messages of
  the wrong type are discarded. A zero output buffer size is undefined
  behaviour. A second `accept` leaks the previous connection. Building
  requires an external sibling `eipc/` checkout. There is no stub when
  disabled and no automated test coverage beyond a compile-only CI job.
