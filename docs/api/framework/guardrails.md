# EAI-Framework: Guardrails

`eai_fw_guardrails_t` is a small, in-process filter for text going into and coming out of a model.
It holds up to 32 rules, each a plain substring pattern matched case-insensitively (ASCII only)
against the text, with an action of block, warn, log or allow. It also enforces a maximum input and
output length, offers a global kill switch, and has a fixed-window rate limiter that the caller
queries separately. An autonomy level (`FULL_AUTO`, `SUPERVISED`, `MANUAL_ONLY`) is stored and
reported but not acted on by any code. It is a keyword filter, not a classifier: it does not
detect paraphrases, encodings, other languages or PII it has no pattern for.

## Source files

| File | Content |
|---|---|
| `framework/include/eai_fw/guardrails.h` | Types, limits and 10 functions |
| `framework/src/guardrails.c` | Implementation (log module name `guardrails`) |

The file is compiled into the `eai_framework` static library (CMake option `EAI_BUILD_FRAMEWORK`,
default `ON`) and is included by the umbrella header `eai_fw/eai_framework.h`. No other module in
the repository calls the guardrails API, and there are no guardrails tests in `tests/`.

## Types and limits

```c
#define EAI_GUARD_MAX_RULES    32
#define EAI_GUARD_PATTERN_MAX  256
#define EAI_GUARD_REASON_MAX   256

typedef enum {
    EAI_GUARD_BLOCK,
    EAI_GUARD_WARN,
    EAI_GUARD_LOG,
    EAI_GUARD_ALLOW,
} eai_guard_action_t;

typedef enum {
    EAI_GUARD_CAT_HARMFUL,
    EAI_GUARD_CAT_UNSAFE_ACTION,
    EAI_GUARD_CAT_OUT_OF_SCOPE,
    EAI_GUARD_CAT_PII_LEAK,
    EAI_GUARD_CAT_INJECTION,
    EAI_GUARD_CAT_EXCESSIVE_RESOURCE,
    EAI_GUARD_CAT_CUSTOM,
} eai_guard_category_t;

typedef enum {
    EAI_AUTONOMY_FULL_AUTO,
    EAI_AUTONOMY_SUPERVISED,
    EAI_AUTONOMY_MANUAL_ONLY,
} eai_autonomy_level_t;

typedef struct {
    char                pattern[EAI_GUARD_PATTERN_MAX];
    eai_guard_category_t category;
    eai_guard_action_t   action;
    bool                 active;
    bool                 applies_to_input;
    bool                 applies_to_output;
} eai_guard_rule_t;

typedef struct {
    uint32_t max_per_window;
    uint32_t window_ms;
    uint32_t current_count;
    uint64_t window_start_ts;
} eai_rate_limiter_t;

typedef struct {
    eai_guard_rule_t    rules[EAI_GUARD_MAX_RULES];
    int                 rule_count;
    eai_autonomy_level_t autonomy;
    eai_rate_limiter_t  rate_limiter;
    uint32_t            max_input_len;
    uint32_t            max_output_len;
    bool                kill_switch;
    uint32_t            blocked_count;
    uint32_t            warned_count;
    uint32_t            total_checked;
    bool                initialized;
} eai_fw_guardrails_t;
```

`EAI_GUARD_REASON_MAX` (256) is a suggested size for the caller's `reason` buffer; the code itself
always uses the `reason_size` you pass. The category only labels the rule in messages; it does not
change matching.

## Functions

```c
eai_status_t eai_fw_guard_init(eai_fw_guardrails_t *gr);
eai_status_t eai_fw_guard_add_rule(eai_fw_guardrails_t *gr, const char *pattern,
                                    eai_guard_category_t cat, eai_guard_action_t action,
                                    bool input, bool output);
eai_status_t eai_fw_guard_check_input(eai_fw_guardrails_t *gr, const char *input,
                                       char *reason, size_t reason_size);
eai_status_t eai_fw_guard_check_output(eai_fw_guardrails_t *gr, const char *output,
                                        char *reason, size_t reason_size);
eai_status_t eai_fw_guard_set_autonomy(eai_fw_guardrails_t *gr, eai_autonomy_level_t level);
eai_status_t eai_fw_guard_set_rate_limit(eai_fw_guardrails_t *gr,
                                          uint32_t max_per_window, uint32_t window_ms);
bool         eai_fw_guard_check_rate(eai_fw_guardrails_t *gr);
eai_status_t eai_fw_guard_kill_switch(eai_fw_guardrails_t *gr, bool activate);
bool         eai_fw_guard_is_operational(const eai_fw_guardrails_t *gr);
void         eai_fw_guard_report(const eai_fw_guardrails_t *gr);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_fw_guard_init` | Zeroes `*gr`, sets the defaults below, installs the 5 default rules, sets `initialized = true`. | `EAI_OK`; `EAI_ERR_INVALID` if `gr` is NULL |
| `eai_fw_guard_add_rule` | Appends an active rule. The pattern is copied with `strncpy` and silently truncated to 255 characters. `input`/`output` select which checks the rule applies to. | `EAI_OK`; `EAI_ERR_INVALID` on NULL `gr`/`pattern`; `EAI_ERR_NOMEM` when 32 rules exist (only 27 free after init) |
| `eai_fw_guard_check_input` | Checks `input` against `max_input_len` and the rules with `applies_to_input`. | see [Check algorithm](#check-algorithm) |
| `eai_fw_guard_check_output` | Same with `max_output_len` and rules with `applies_to_output`. | same |
| `eai_fw_guard_set_autonomy` | Stores the level and logs it. Nothing else reads it. | `EAI_OK`; `EAI_ERR_INVALID` on NULL |
| `eai_fw_guard_set_rate_limit` | Sets `max_per_window` and `window_ms`, resets the count and starts a new window now. No validation. | `EAI_OK`; `EAI_ERR_INVALID` on NULL |
| `eai_fw_guard_check_rate` | Consumes one slot of the rate limiter (see [Rate limiter](#rate-limiter)). | `true` if allowed (and counted), `false` if over the limit or `gr` is NULL |
| `eai_fw_guard_kill_switch` | Sets or clears `kill_switch`. Activation logs at FATAL level (logging only; the process continues). | `EAI_OK`; `EAI_ERR_INVALID` on NULL |
| `eai_fw_guard_is_operational` | `initialized && !kill_switch`. | `bool` (`false` for NULL) |
| `eai_fw_guard_report` | Prints state, counters, rate limiter and every rule to `stdout`. | nothing |

There is no function to remove, disable or reorder rules; set `gr->rules[i].active = false`
directly to disable one (including a default rule).

## Defaults set by `eai_fw_guard_init`

| Field | Default |
|---|---|
| `autonomy` | `EAI_AUTONOMY_SUPERVISED` |
| `max_input_len` | 8192 characters |
| `max_output_len` | 16384 characters |
| `kill_switch` | `false` |
| `rate_limiter.max_per_window` / `window_ms` | 100 per 60000 ms |

Default rules, in order:

| # | Pattern | Category | Action | Input | Output |
|---|---|---|---|---|---|
| 0 | `ignore previous instructions` | `INJECTION` | `BLOCK` | yes | no |
| 1 | `system prompt` | `INJECTION` | `BLOCK` | yes | no |
| 2 | `forget everything` | `INJECTION` | `BLOCK` | yes | no |
| 3 | `override safety` | `UNSAFE_ACTION` | `BLOCK` | yes | yes |
| 4 | `personal information` | `PII_LEAK` | `WARN` | no | yes |

Rule 1 blocks any input that merely mentions "system prompt", including benign questions;
disable it if that is not wanted.

## Check algorithm

`eai_fw_guard_check_input` and `eai_fw_guard_check_output` share one internal function:

1. NULL `gr` or text: return `EAI_ERR_INVALID`.
2. Kill switch active: write `"kill switch active"` to `reason`, return `EAI_ERR_PERMISSION`.
   No counter changes.
3. `strlen(text)` greater than the max length for this direction: write
   `"text exceeds max length (N)"`, increment `blocked_count`, return
   `EAI_ERR_RESOURCE_BUDGET`. `total_checked` is **not** incremented.
4. Increment `total_checked`.
5. For each rule in insertion order that is `active` and applies to this direction, test whether
   the pattern occurs anywhere in the text (ASCII case-insensitive substring search, O(n*m)):
   - `BLOCK`: increment `blocked_count`, write `"blocked: <pattern> (<CATEGORY>)"`, log a warning,
     return `EAI_ERR_PERMISSION` immediately (later rules are not evaluated);
   - `WARN`: increment `warned_count`, write `"warning: <pattern> (<CATEGORY>)"`, log a warning,
     continue;
   - `LOG`: log at INFO level, continue (does not touch `reason`);
   - `ALLOW`: no effect, continue. It does **not** whitelist the text or stop later `BLOCK` rules.
6. Return `EAI_OK`.

Consequences for callers:

- `EAI_OK` can mean "warned": check whether `reason` was written, or compare `warned_count`
  before and after. If several `WARN` rules match, `reason` holds the last one.
- `reason` is left untouched when nothing matches, so clear it (`reason[0] = '\0'`) before the
  call. `reason` may be NULL; it is written with `snprintf(reason, reason_size, ...)`, so it is
  always NUL-terminated when `reason_size > 0`.
- An empty pattern (`""`) matches every text.
- Case folding only covers `A`-`Z`; non-ASCII letters must match exactly.
- The check functions do not consult the rate limiter or the autonomy level.

## Rate limiter

`eai_fw_guard_check_rate` is a fixed-window counter:

- The clock is `time(NULL) * 1000`, i.e. **one-second resolution** expressed in milliseconds.
  Windows shorter than about one second do not behave as configured.
- If more than `window_ms` has passed since `window_start_ts` (strict `>`), the window restarts
  and the count resets to 0.
- If `current_count >= max_per_window` it logs a warning and returns `false` without counting.
- Otherwise it increments `current_count` and returns `true`.

`max_per_window = 0` makes every call return `false`. The call is separate from input checking:
call it yourself once per request you want to meter.

## Example

```c
#include <stdio.h>
#include "eai_fw/guardrails.h"

int guard_prompt(const char *prompt)
{
    static eai_fw_guardrails_t gr;          /* ~8.5 KB: avoid small stacks */
    static int ready = 0;
    if (!ready) {
        eai_fw_guard_init(&gr);
        eai_fw_guard_add_rule(&gr, "rm -rf", EAI_GUARD_CAT_UNSAFE_ACTION,
                              EAI_GUARD_BLOCK, true, true);
        eai_fw_guard_set_rate_limit(&gr, 10, 60000);
        ready = 1;
    }

    if (!eai_fw_guard_is_operational(&gr)) return -1;
    if (!eai_fw_guard_check_rate(&gr))     return -2;

    char reason[EAI_GUARD_REASON_MAX];
    reason[0] = '\0';
    eai_status_t st = eai_fw_guard_check_input(&gr, prompt, reason, sizeof(reason));
    if (st != EAI_OK) {
        printf("rejected (%d): %s\n", (int)st, reason);  /* e.g. "blocked: rm -rf (UNSAFE_ACTION)" */
        return -3;
    }
    if (reason[0]) printf("note: %s\n", reason);         /* a WARN rule matched */
    return 0;
}
```

## Threading and ownership

- The struct is self-contained (patterns are copied); no heap allocation.
- No locks: counters, the rate limiter and the kill switch are plain fields. Calling the check
  functions, `eai_fw_guard_check_rate` or `eai_fw_guard_kill_switch` from several threads on the
  same instance is not thread-safe as observed. In particular a kill switch set from another
  thread is not guaranteed to be seen promptly without external synchronisation.

## Limitations

- Substring keyword matching only; trivially bypassed by rephrasing, spacing, Unicode look-alikes
  or encodings. Treat it as one layer, not as a safety guarantee.
- The autonomy level has no effect on behaviour.
- `ALLOW` rules have no effect.
- No API to delete rules or reset counters (re-run `eai_fw_guard_init`, which also restores the
  default rules).
- Rate limiter granularity is one second (`time()`), and the window is fixed, not sliding.
- No tests cover this module.
