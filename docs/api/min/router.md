# EAI-Min router API (`eai_min/router.h`)

The EAI-Min router does two separate things. First, `eai_min_router_decide()` chooses whether a request should run locally or in the cloud, based on a configured default target and, in AUTO mode, the size of the input. Second, `eai_min_router_infer_cloud()` sends the request to an OpenAI-style chat-completions endpoint using a minimal hand-written HTTP/1.1 client. The router never runs local inference and never calls the cloud by itself: the caller calls `decide`, then either an `eai_min_runtime_*` function or `eai_min_router_infer_cloud`. The cloud client supports **plain `http://` only**. It refuses `https://` endpoints because the minimal build has no TLS. On bare-metal builds (no host sockets) the cloud call is a stub that returns `EAI_ERR_UNSUPPORTED`.

## Source files

- `min/include/eai_min/router.h`: types and functions
- `min/src/router.c`: implementation
- `common/CMakeLists.txt`: defines `EAI_HAS_HOST_SOCKETS` (PUBLIC on `eai_common`) unless `CMAKE_SYSTEM_NAME` is `Generic`
- `min/CMakeLists.txt`: links `ws2_32` on Windows
- `tests/test_min.c`: `test_router_mode`, `test_cloud_https_not_downgraded`

## Types

```c
typedef enum {
    EAI_ROUTE_LOCAL,
    EAI_ROUTE_CLOUD,
    EAI_ROUTE_AUTO,
} eai_route_target_t;

typedef struct {
    const char       *cloud_endpoint;
    const char       *api_key;
    uint32_t          timeout_ms;
    bool              cloud_available;
    eai_route_target_t default_target;
} eai_min_router_t;
```

- `cloud_endpoint` and `api_key` are **borrowed** pointers. The strings are not copied and must stay valid while the router is used.
- `timeout_ms` is set to 5000 by `eai_min_router_init` but **is not applied** to any socket. Connect, send and receive all block with the OS default timeouts.
- `cloud_available` is set to true by `eai_min_router_set_cloud`. Nothing checks whether the endpoint can actually be reached, and nothing sets the flag back to false after a failure.

Input and output use the runtime contract types from `eai/runtime_contract.h`: `eai_inference_input_t` (`text`, `text_len`, `binary`, `binary_len`) and `eai_inference_output_t` (`text[4096]`, `text_len`, `confidence`, `tokens_used`, `latency_ms`).

## Functions

```c
eai_status_t eai_min_router_init(eai_min_router_t *router, eai_route_target_t default_target);
eai_status_t eai_min_router_set_cloud(eai_min_router_t *router,
                                       const char *endpoint, const char *api_key);
eai_route_target_t eai_min_router_decide(const eai_min_router_t *router,
                                          const eai_inference_input_t *input);
eai_status_t eai_min_router_infer_cloud(eai_min_router_t *router,
                                         const eai_inference_input_t *in,
                                         eai_inference_output_t *out);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_min_router_init` | Zeroes the struct, sets `default_target`, `timeout_ms = 5000`, `cloud_available = false`. The target value is not range-checked. | `EAI_ERR_INVALID` if `router` is NULL, otherwise `EAI_OK` |
| `eai_min_router_set_cloud` | Stores `endpoint` and `api_key` (which may be NULL, meaning no `Authorization` header) and sets `cloud_available = true`. Logs the endpoint at INFO level (not the key). The URL is not checked here. | `EAI_ERR_INVALID` if `router` or `endpoint` is NULL, otherwise `EAI_OK` |
| `eai_min_router_decide` | Returns the target to use (rules below). It never returns `EAI_ROUTE_AUTO`. | an `eai_route_target_t` |
| `eai_min_router_infer_cloud` | Sends one HTTP request and parses the reply (see below). | see the error table |

### Decision rules

| `default_target` | `cloud_available` | Input | Result |
|---|---|---|---|
| any (router NULL) | n/a | n/a | `EAI_ROUTE_LOCAL` |
| `EAI_ROUTE_LOCAL` | any | any | `EAI_ROUTE_LOCAL` |
| `EAI_ROUTE_CLOUD` | true | any | `EAI_ROUTE_CLOUD` |
| `EAI_ROUTE_CLOUD` | false | any | `EAI_ROUTE_LOCAL` (logs a warning) |
| `EAI_ROUTE_AUTO` (or any other value) | true | `input != NULL` and `input->text_len > 2048` | `EAI_ROUTE_CLOUD` |
| `EAI_ROUTE_AUTO` (or any other value) | otherwise | | `EAI_ROUTE_LOCAL` |

The 2048-byte threshold is fixed in the code. It looks only at `text_len`, not at `binary_len` or the content. The decision does not consider battery, network state or the power manager.

## Cloud inference

`eai_min_router_infer_cloud` is only compiled with sockets when `EAI_HAS_HOST_SOCKETS` is defined. That is every target except `CMAKE_SYSTEM_NAME=Generic`. Without it, the function ignores its arguments and returns `EAI_ERR_UNSUPPORTED`.

### Endpoint parsing

- If the URL starts with `https://`, the call returns `EAI_ERR_UNSUPPORTED` before any network activity, and `out` is left untouched. It never falls back to plain HTTP, because the request would carry the Bearer key in cleartext. `test_cloud_https_not_downgraded` covers this.
- `http://` is optional. Without a scheme the URL is treated as HTTP. The default port is 80.
- `host[:port][/path]`: the host is cut to 255 bytes. The port is read with `atoi` (an invalid port gives 0). The path is everything from the first `/`, cut to 255 bytes. If there is no path, `/v1/chat/completions` is used.
- Name lookup uses `getaddrinfo` with `AF_INET` only, so IPv6-only hosts do not work. IPv6 literal addresses are not handled by the parser either.
- A warning `Using unencrypted HTTP for cloud inference (INSECURE)` is logged on every call.
- On Windows `WSAStartup` is called on every request and `WSACleanup` is never called.

### Request

The request body is built with `snprintf`:

```json
{"model":"default","messages":[{"role":"user","content":"<first min(text_len,3000) bytes of in->text>"}],"max_tokens":256,"temperature":0.7}
```

- The prompt is placed in the JSON **without any escaping**. A prompt containing `"`, `\`, a newline or control characters produces invalid JSON, or lets the prompt add its own JSON fields.
- Prompts longer than 3000 bytes are cut to 3000 bytes without warning.
- `model`, `max_tokens` and `temperature` are fixed values.

Headers: `POST <path> HTTP/1.1`, `Host: <host>` (without the port), `Content-Type: application/json`, `Content-Length`, `Authorization: Bearer <api_key>` (only if `api_key` is not NULL), and `Connection: close`. The key and endpoint are not checked for CR/LF characters.

### Response handling

- The client reads until the server closes the connection or 8191 bytes have arrived. Anything after that is lost. Chunked transfer encoding is not decoded.
- **The HTTP status code is not checked.** A 4xx/5xx reply with a body is handled the same way as a 200.
- If there is no `\r\n\r\n` separator, `out->text` is set to `[cloud] malformed HTTP response` and the call returns `EAI_ERR_RUNTIME`.
- Otherwise the client looks for the first `"content":` in the body, skips to the next `"`, and copies text up to the next `"`. JSON escapes are not decoded, and an escaped quote (`\"`) ends the text early. The first `"content":` found may not be the assistant message. On success: `out->text`, `text_len`, `confidence = 0.9`, `tokens_used = text_len / 4` (a rough estimate, not a count), and the call returns `EAI_OK`.
- If no `"content":` string is found, the raw body (cut to 4095 bytes) is copied to `out->text` with `confidence = 0.5`, and the call **still returns `EAI_OK`**.
- `out` is not cleared first, and `latency_ms` is never set, so fields the client does not write keep whatever the caller left in them. Clear `out` with `memset` before the call.

### Errors

| Return | When |
|---|---|
| `EAI_ERR_CONNECT` | `router` is NULL, `cloud_available` is false, DNS lookup failed, `socket()`/`connect()` failed, or `send()` failed |
| `EAI_ERR_UNSUPPORTED` | `https://` endpoint, or built without `EAI_HAS_HOST_SOCKETS` |
| `EAI_ERR_RUNTIME` | the response has no header/body separator |
| `EAI_OK` | any response with a separator, including HTTP error replies |

`in` and `out` are **not NULL-checked**. Passing NULL crashes. `in->text` must point to at least `min(text_len, 3000)` readable bytes.

## Example

Adapted from `tests/test_min.c`.

```c
#include "eai_min/router.h"
#include <string.h>

eai_status_t route_and_run(const char *prompt)
{
    eai_min_router_t router;
    eai_min_router_init(&router, EAI_ROUTE_AUTO);
    eai_min_router_set_cloud(&router, "http://192.168.1.10:8080/v1/chat/completions", NULL);

    eai_inference_input_t in = {0};
    in.text = prompt;
    in.text_len = strlen(prompt);

    if (eai_min_router_decide(&router, &in) == EAI_ROUTE_LOCAL) {
        return EAI_OK;   /* run eai_min_runtime_infer() here instead */
    }

    eai_inference_output_t out;
    memset(&out, 0, sizeof(out));     /* infer_cloud does not clear out */
    return eai_min_router_infer_cloud(&router, &in, &out);
}
```

## Limitations

- No TLS. Sending an API key over `http://` exposes it to anyone on the network path. Use only on trusted local networks, or put a TLS-terminating proxy on the same host.
- No timeouts (`timeout_ms` is not used). A server that never replies blocks the caller indefinitely.
- No JSON escaping for the request and no real JSON parser for the response.
- One request per call, with no retries, no connection reuse and no streaming.
- Uses about 20 KiB of stack (4 KiB body, 8 KiB request, 8 KiB response buffers).
- The router has no locking, so it is not thread-safe as observed. Concurrent `infer_cloud` calls on separate routers do not share buffers.
- Only `EAI_ROUTE_LOCAL` with no cloud set and the https refusal are covered by tests. The HTTP request/response path has no test in `tests/`.
