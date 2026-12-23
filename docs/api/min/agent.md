# EAI-Min agent API (`eai_min/agent.h`)

The EAI-Min agent is a small, single-threaded loop that sends a text prompt to an `eai_min_runtime_t`, reads the reply, and either treats it as the final answer or, when the reply starts with `CALL:`, runs a tool from an `eai_tool_registry_t` and feeds the tool's result into the next prompt. Optionally it adds a "last context" entry from an `eai_mem_lite_t` store, the top user preferences from an `eai_preference_store_t`, and an average feedback score from an `eai_feedback_buffer_t`. All state lives in a caller-owned `eai_min_agent_t`. The agent allocates nothing on the heap. It has no locking, so it is not thread-safe as observed.

## Source files

- `min/include/eai_min/agent.h`: public types and functions
- `min/src/agent.c`: implementation
- `tests/test_min.c`: tests that run the real agent against scripted runtimes (`test_agent_tool_result_reaches_model`, `test_agent_tool_failure_reaches_model`, `test_agent_unknown_tool_failure_reaches_model`)
- `tests/test_agent.c`: defines its own copies of the agent types and functions and tests those, not `min/src/agent.c` (see Limitations)
- Related headers: `common/include/eai/tool.h`, `common/include/eai/adaptive.h`, `min/include/eai_min/runtime.h`, `min/include/eai_min/memory_lite.h`

The agent is built into the `eai_min` static library (`min/CMakeLists.txt`) when `EAI_BUILD_MIN=ON` (the default).

## Constants

| Macro | Value | Meaning |
|---|---|---|
| `EAI_AGENT_MAX_ITERATIONS` | `10` | Iteration limit used when `task->max_iterations <= 0` |
| `EAI_AGENT_PROMPT_MAX` | `4096` | Size of the prompt buffer built on the stack for each model call |

## Types

```c
typedef enum {
    EAI_AGENT_IDLE,
    EAI_AGENT_THINKING,
    EAI_AGENT_TOOL_CALL,
    EAI_AGENT_DONE,
    EAI_AGENT_ERROR,
    EAI_AGENT_LEARNING,
} eai_agent_state_t;

typedef struct {
    const char *goal;
    bool        offline_only;
    int         max_iterations;
} eai_agent_task_t;

typedef struct {
    eai_min_runtime_t       *runtime;
    eai_tool_registry_t     *tools;
    eai_mem_lite_t          *memory;
    eai_preference_store_t  *preferences;
    eai_feedback_buffer_t   *feedback;
    eai_agent_state_t        state;
    int                      iteration;
    char                     last_output[4096];
} eai_min_agent_t;
```

- `EAI_AGENT_LEARNING` is declared but no code in `agent.c` sets it.
- `eai_agent_task_t.offline_only` is not read anywhere in `agent.c`. The agent always uses the local runtime it was given. Routing to a cloud endpoint is a separate module (`eai_min/router.h`) and the agent does not call it.
- All pointers in `eai_min_agent_t` are borrowed. The caller owns the runtime, tool registry, memory store, preference store and feedback buffer, and must keep them alive while the agent uses them.

## Functions

```c
eai_status_t eai_min_agent_init(eai_min_agent_t *agent,
                                 eai_min_runtime_t *runtime,
                                 eai_tool_registry_t *tools,
                                 eai_mem_lite_t *memory);

eai_status_t eai_min_agent_set_adaptive(eai_min_agent_t *agent,
                                         eai_preference_store_t *prefs,
                                         eai_feedback_buffer_t *feedback);

eai_status_t eai_min_agent_run(eai_min_agent_t *agent, const eai_agent_task_t *task);
eai_status_t eai_min_agent_step(eai_min_agent_t *agent);
const char  *eai_min_agent_output(const eai_min_agent_t *agent);
void         eai_min_agent_reset(eai_min_agent_t *agent);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_min_agent_init` | Zeroes `*agent` and stores `runtime`, `tools`, `memory`. Sets `preferences` and `feedback` to NULL, `state` to `EAI_AGENT_IDLE`, `iteration` to 0. `tools` and `memory` may be NULL. | `EAI_ERR_INVALID` if `agent` or `runtime` is NULL, otherwise `EAI_OK` |
| `eai_min_agent_set_adaptive` | Stores the preference store and feedback buffer pointers. Either may be NULL, which turns that prompt section off. | `EAI_ERR_INVALID` if `agent` is NULL, otherwise `EAI_OK` |
| `eai_min_agent_run` | Runs the loop described below until the model gives a final answer, an inference error occurs, or the iteration limit is reached. | See "Run loop" |
| `eai_min_agent_step` | Runs one model call with the fixed goal `"continue previous task"` and no tool result. It does not run tools: if the reply starts with `CALL:`, the state becomes `EAI_AGENT_TOOL_CALL` and nothing else happens. If the state is already `EAI_AGENT_DONE` or `EAI_AGENT_ERROR`, it does nothing. It increments `iteration` but does not check any limit. | `EAI_ERR_INVALID` if `agent` is NULL. `EAI_OK` if already DONE/ERROR. Otherwise the status of the model call. |
| `eai_min_agent_output` | Returns `agent->last_output`: a pointer into the agent struct, valid until the next call that changes the agent. Before any run it is an empty string, not NULL. | NULL only if `agent` is NULL |
| `eai_min_agent_reset` | Sets `state` to `EAI_AGENT_IDLE`, `iteration` to 0, and clears `last_output`. Keeps the runtime, tools, memory, preferences and feedback pointers. No-op on NULL. | none |

## Run loop

`eai_min_agent_run` returns `EAI_ERR_INVALID` if `agent`, `task` or `task->goal` is NULL. An empty goal string is accepted. Otherwise:

1. The limit is `task->max_iterations` if it is greater than 0, else `EAI_AGENT_MAX_ITERATIONS` (10). `state` is set to `EAI_AGENT_THINKING` and `iteration` to 0.
2. Each iteration increments `iteration`, then:
   - **THINKING**: build a prompt (see below) and call `eai_min_runtime_infer()` into a 4096-byte buffer. The reply is copied into `last_output`. If the reply begins with exactly `CALL:` (case-sensitive, at offset 0, no leading whitespace), the state becomes `EAI_AGENT_TOOL_CALL`. Otherwise it becomes `EAI_AGENT_DONE`. If inference fails, the state becomes `EAI_AGENT_ERROR` and `run` returns that runtime status at once.
   - **TOOL_CALL** (in the same iteration as the model call that asked for it): parse and run the tool (see "Tool call format"). Whether it succeeds or fails, `last_output` is replaced with the outcome text, the state goes back to `EAI_AGENT_THINKING`, and the next model call gets that text. A failed tool call is only logged as a warning. It does not end the run.
   - **DONE**: if `memory` is set, store `last_output` under the key `"last_context"` as a non-persistent entry (`eai_mem_lite_set(..., false)`), then return `EAI_OK`.
3. If the limit is reached first, a warning is logged, the state is set to `EAI_AGENT_DONE`, and `run` returns **`EAI_OK`**. In that case `last_output` holds whatever was written last, often a `Tool <name> returned: ...` or `Tool <name> failed: <code>` line rather than a final answer, and nothing is saved to memory. To tell this case apart from a normal finish, check whether `agent->iteration` equals the limit.

So one iteration covers one model call plus at most one tool call. With the default limit, the model is called at most 10 times and tools are run at most 10 times.

### Prompt layout

Each model call builds a new prompt in a local `char[EAI_AGENT_PROMPT_MAX]`, in this order:

```text
You are an embedded AI agent. Goal: <goal>
Available tools: <name1>, <name2>, ...
<tool outcome line, only on the call right after a tool call>
Previous context: <memory "last_context">            (if memory set and key present)
[User Preferences]                                    (if preferences set and count > 0)
- <key>: <value> (w=<weight %.2f>)                    (up to 10 entries, highest weight first)
[Feedback] avg_score=<%.2f> (last <n> entries)        (if feedback set and count > 0; n = min(count, 10))
```

- Tool names are listed in registry order. Descriptions and parameters are not included.
- The preference list keeps the 10 entries with the highest `weight`, using a partial selection sort. Lines stop being added once the prompt is within 64 bytes of the end.
- The feedback score comes from `eai_feedback_avg_score(agent->feedback, 10)`.
- Every part is added with `snprintf`, so a prompt longer than 4095 bytes is cut short without any error. A long goal, a long tool result (up to 4095 bytes of `last_output`) or a long memory value can push the later sections out of the prompt.

### Tool call format

The parser expects `CALL:<tool_name>(<key>=<value>, <key>=<value>, ...)`:

- The tool name is everything between `CALL:` and the first `(`, with no trimming, cut to `EAI_TOOL_NAME_MAX - 1` (63) bytes. It is looked up with `eai_tool_find()`.
- Arguments are the text between `(` and the first `)` that follows it, cut to 1023 bytes. They are split on `,`. Each token must contain `=`, and tokens without one are skipped. Spaces (not other whitespace) around keys and values are trimmed. Keys are cut to 127 bytes, values to 255 bytes, and at most `EAI_TOOL_MAX_PARAMS` (16) arguments are passed. There is no quoting or escaping, so values cannot contain `,` or `)`.
- Arguments are passed to `eai_tool_exec()` as `eai_kv_t` pairs. They are not checked against the tool's declared `params`, and the tool's `permissions` are not checked. Use `eai_min_sec_check_tool()` from `eai_min/security_lite.h` yourself if you need a permission check. The agent does not call it.

What happens, and what `last_output` holds afterwards:

| Situation | `last_output` | Internal status |
|---|---|---|
| No `(` after `CALL:` | `Tool call failed: 2` (the value of `EAI_ERR_INVALID`) | `EAI_ERR_INVALID` |
| `tools` is NULL | `Tool <name> failed: 3` (`EAI_ERR_NOT_FOUND`) | `EAI_ERR_NOT_FOUND` |
| Tool not registered | `Tool <name> failed: 3` | `EAI_ERR_NOT_FOUND` (also logged as an error) |
| Tool ran and returned `EAI_OK` | `Tool <name> returned: <first result.len bytes of result.data>` | `EAI_OK` |
| Tool returned an error (or has no `exec`, which gives `EAI_ERR_UNSUPPORTED`) | `Tool <name> failed: <numeric status>` | that status |

The numeric codes are `eai_status_t` values from `common/include/eai/types.h`. The internal status is never returned by `eai_min_agent_run`. The text goes to the model, so it can try again differently or stop. This feedback on failure was added for issue #101 so that a model with fixed output does not repeat the same `CALL:` until the limit.

## Example

This is shortened from `test_agent_tool_result_reaches_model` in `tests/test_min.c`. The test puts a scripted `eai_runtime_ops_t` straight into the runtime so that it controls the replies. Normal code would call `eai_min_runtime_create()` and `eai_min_runtime_load()` instead.

```c
#include "eai_min/agent.h"
#include <stdio.h>
#include <string.h>

static eai_status_t clock_now_exec(const eai_kv_t *args, int arg_count,
                                   eai_tool_result_t *result)
{
    (void)args; (void)arg_count;
    snprintf(result->data, sizeof(result->data), "12:34");
    result->len = strlen(result->data);
    return EAI_OK;
}

void run_agent(eai_min_runtime_t *rt)   /* created and loaded by the caller */
{
    eai_tool_registry_t tools;
    eai_tool_registry_init(&tools);
    eai_tool_t clock_tool = {0};
    snprintf(clock_tool.name, sizeof(clock_tool.name), "clock.now");
    clock_tool.exec = clock_now_exec;
    eai_tool_register(&tools, &clock_tool);

    eai_mem_lite_t memory;
    eai_mem_lite_init(&memory, NULL);

    eai_min_agent_t agent;
    if (eai_min_agent_init(&agent, rt, &tools, &memory) != EAI_OK) return;

    eai_agent_task_t task = { .goal = "What time is it?", .max_iterations = 6 };
    eai_status_t st = eai_min_agent_run(&agent, &task);
    printf("status=%d iterations=%d output=%s\n",
           (int)st, agent.iteration, eai_min_agent_output(&agent));
}
```

If the model replies `CALL:clock.now()` and then, once the prompt contains `Tool clock.now returned: 12:34`, replies `It is 12:34.`, the run takes two model calls and the output is `It is 12:34.`.

With the stub runtime (`eai_min_runtime_create(&rt, EAI_RUNTIME_CUSTOM)` plus any `eai_min_runtime_load()`), the reply never starts with `CALL:`. The run then ends after one iteration with output `[stub] inference result for input`, or `class=<n> confidence=<f>` when a dense model file was loaded (see `min/src/runtime.c`).

## Behaviour notes and limitations

- **Iteration limit reports success.** Reaching the limit returns `EAI_OK` with state `EAI_AGENT_DONE`, the same as a real answer.
- **Not reentrant.** `agent_handle_tool_call()` keeps parsed argument keys and values in `static` buffers (`key_bufs`, `val_bufs`). Two agents running tool calls at the same time in different threads share these buffers. Treat all agents in a process as single-threaded.
- **Stack use.** Each model call uses about 8 KiB of stack for the prompt and output buffers, and a tool call adds about 5 KiB (`args_str` plus `eai_tool_result_t`). Keep this in mind on small RTOS task stacks.
- **No generation parameters.** The agent does not pass `max_tokens` or `temperature` to the runtime. `eai_min_runtime_infer()` has no such parameters.
- **Memory side effect.** A normal finish overwrites the `"last_context"` key, which is cut to `EAI_MEM_VALUE_MAX - 1` (511) bytes by `eai_mem_lite_set`. The next run's prompt then includes it as `Previous context:`.
- **`eai_min_agent_step` is not a step of `run`.** It uses its own fixed goal, ignores tool results and never runs tools.
- **Tests.** `tests/test_agent.c` defines its own `eai_min_agent_t`, `eai_agent_state_t` (without `EAI_AGENT_LEARNING`) and stub copies of every agent function. It tests those copies, so it does not cover `min/src/agent.c`, and some of its stub behaviour differs (for example, its `eai_min_agent_output` returns NULL before a run). The real agent is covered by the three agent tests in `tests/test_min.c`.
