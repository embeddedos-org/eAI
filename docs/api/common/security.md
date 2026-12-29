# common: security context and permission checks

`security.h` provides an in-memory permission set for a named identity (an
agent, a tool caller, and so on), with string-match checks. You grant
permission strings such as `"sensor:read"` or the prefix wildcard
`"sensor:*"` to an `eai_security_ctx_t`, then ask whether a single permission,
or a whole list of permissions required by a tool, is granted. That is the
whole module: about 70 lines of C with no authentication, no cryptography, no
persistence and no revocation. Checks fail closed when arguments are invalid.
This is an access-control helper that callers must invoke themselves. The tool
registry does not call it (see [Who calls it](#who-calls-it)).

## Source files

- `common/include/eai/security.h`
- `common/src/security.c`
- Related: `common/include/eai/tool.h` (`eai_tool_t.permissions[]`),
  `min/include/eai_min/security_lite.h` / `min/src/security_lite.c`
  (`eai_min_sec_check_tool()`, which wraps `eai_security_check_tool()` and adds
  an audit log)
- Tests: `tests/test_common.c` (`test_security_ctx`)

## Types and limits

```c
#define EAI_PERM_MAX 32

typedef struct {
    const char *permissions[EAI_PERM_MAX];
    int         count;
} eai_permission_set_t;

typedef struct {
    const char         *identity;
    eai_permission_set_t granted;
} eai_security_ctx_t;
```

- A context holds at most `EAI_PERM_MAX` (32) distinct granted permissions.
- **Ownership:** `identity` and every granted permission string are stored as
  borrowed pointers; nothing is copied. Each string must stay valid and
  unchanged for as long as the context is used. Granting from a stack buffer
  that later goes out of scope leaves a dangling pointer.
- The struct is plain data, and callers can read `granted.count` and
  `granted.permissions[]`. The functions treat a negative `count`, or one above
  `EAI_PERM_MAX`, as corruption and fail closed.

## API

```c
eai_status_t eai_security_ctx_init(eai_security_ctx_t *ctx, const char *identity);
eai_status_t eai_security_grant(eai_security_ctx_t *ctx, const char *permission);
bool         eai_security_check(const eai_security_ctx_t *ctx, const char *permission);
bool         eai_security_check_tool(const eai_security_ctx_t *ctx,
                                     const char **required_perms, int count);
```

### `eai_security_ctx_init`

Zeroes `*ctx`, stores the `identity` pointer, and leaves the context with no
permissions. Returns `EAI_ERR_INVALID` if `ctx` or `identity` is NULL, and
`EAI_OK` otherwise. Re-initialising a context drops all of its grants.

### `eai_security_grant`

Appends `permission` to the granted set.

| Condition | Result |
|---|---|
| `ctx` or `permission` is NULL | `EAI_ERR_INVALID` |
| `ctx->granted.count < 0` | `EAI_ERR_INVALID` |
| `ctx->granted.count >= EAI_PERM_MAX` | `EAI_ERR_NOMEM`, logged at ERROR (`permission set full for <identity>`) |
| an identical string is already granted | `EAI_OK`, nothing added |
| otherwise | `EAI_OK`; pointer stored and logged at DEBUG |

The "full" check comes before the duplicate check. Re-granting a permission
that is already present therefore returns `EAI_ERR_NOMEM` once the set holds
32 entries.

The string is stored exactly as given. Granting does not validate the
permission syntax. Any string is accepted, including an empty one.

### `eai_security_check`

Returns `true` if any granted entry matches `permission`, and `false`
otherwise. Returns `false` (fail closed) if `ctx` or `permission` is NULL, or
if `granted.count` is outside `0..EAI_PERM_MAX`. NULL slots in
`granted.permissions[]` are skipped.

An entry matches when either:

1. **Exact match:** `strcmp(granted, permission) == 0`. Comparison is
   case-sensitive and byte-wise.
2. **Trailing-star prefix:** the granted entry is at least 2 characters long
   and ends in `*`. Everything before the `*` must be a prefix of
   `permission`.

Wildcard behaviour to be aware of:

| Granted | Requested | Result | Why |
|---|---|---|---|
| `sensor:*` | `sensor:read` | true | prefix `sensor:` |
| `sensor:*` | `sensor:` | true | prefix matches an empty remainder |
| `sensor:*` | `sensor` | false | `sensor` lacks the `:` |
| `sens*` | `sensor:read` | true | plain string prefix; not split on `:` |
| `*` | anything except `*` | false | a lone `*` is shorter than 2 characters, so it is not a wildcard and only matches the literal `"*"` |
| `sensor:read` | `sensor:*` | false | the *requested* string is never treated as a pattern |
| `a*b` | `a-b` | false | `*` is special only as the last character |

There is no "grant everything" wildcard. A superuser context has to be
granted each top-level prefix (for example `mqtt:*`, `sensor:*`).

### `eai_security_check_tool`

Returns `true` only if every entry in `required_perms[0..count-1]` passes
`eai_security_check()`.

- Returns `false` if `ctx` or `required_perms` is NULL or `count < 0`.
- Returns `false` if any entry is NULL (`eai_security_check` rejects it).
- With `count == 0` it returns `true`: a tool that requires nothing is allowed.
  Even then, `required_perms` must not be NULL.
- On the first denied permission it logs at WARN
  (`denied '<perm>' for <identity>`) and returns `false`.

It is shaped to take a tool descriptor directly:
`eai_security_check_tool(ctx, tool->permissions, tool->permission_count)`.

## Who calls it

- `min/src/security_lite.c` `eai_min_sec_check_tool()` wraps
  `eai_security_check_tool()`, writes an audit entry
  (`EAI_AUDIT_TOOL_CALL` / `EAI_AUDIT_TOOL_DENIED`) and counts violations. With
  no security context attached it denies.
- As observed, **nothing in `min/`, `framework/` or `cli/` calls
  `eai_min_sec_check_tool()` or `eai_security_check_tool()` before executing a
  tool**. `min/src/agent.c` and `framework/src/orchestrator.c` call
  `eai_tool_exec()` directly. An application that wants tool permissions
  enforced must add the check itself.

## Thread safety

There is no locking. `eai_security_grant()` changes the context. Calling it
while another thread runs `eai_security_check()` on the same context is a data
race. Concurrent checks on a context that is no longer changing only read it.
The functions use no global state apart from the logger.

## Example

Based on `tests/test_common.c`:

```c
#include "eai/common.h"

static const char *const k_identity = "agent-1";

int demo(void)
{
    eai_security_ctx_t ctx;
    if (eai_security_ctx_init(&ctx, k_identity) != EAI_OK) return 1;

    eai_security_grant(&ctx, "sensor:*");      /* string literals: static lifetime */
    eai_security_grant(&ctx, "mqtt:write");

    bool a = eai_security_check(&ctx, "sensor:read");   /* true  */
    bool b = eai_security_check(&ctx, "network:http");  /* false */

    const char *needs[] = { "mqtt:write", "sensor:read" };
    bool c = eai_security_check_tool(&ctx, needs, 2);   /* true  */

    return (a && !b && c) ? 0 : 1;
}
```

## Limitations

- Identity is a label only. Nothing authenticates the caller or binds the
  context to a process, key or credential.
- There is no revoke or remove operation. To narrow a context, call
  `eai_security_ctx_init()` again and re-grant what it should keep.
- The set is fixed at 32 entries with a linear scan.
- Wildcards are plain trailing-`*` prefix matches, with no segment awareness
  and no global `*`.
- Strings are borrowed, not copied.
- No persistence: permissions have to be granted in code every run.
- Enforcement is opt-in. The tool registry does not consult this module.
