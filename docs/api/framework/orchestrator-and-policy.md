# EAI-Framework: Orchestrator and Policy

The orchestrator (`eai_fw_orchestrator_t`) runs a *workflow*: a fixed array of up to 32 steps
(inference, tool call, connector read/write, adaptive-learning hooks) executed one after another
on the calling thread. Each step can jump to another step on success or failure. Before every
step, the orchestrator asks the policy engine (`eai_fw_policy_t`) whether the subject
`"orchestrator"` may perform operation `"exec"` on the step's `target`; a `DENY` stops the step.
The policy engine is a first-match rule table with `*` wildcards plus a set of numeric/boolean
"knobs" that other modules read (only the adaptive engine reads any of them today). Both modules
are small, synchronous and hold no locks; several step types are placeholders (see
[Limitations](#limitations)).

## Source files

| File | Content |
|---|---|
| `framework/include/eai_fw/orchestrator.h` | Workflow, step and orchestrator types; 7 functions |
| `framework/src/orchestrator.c` | Step dispatcher and run loop |
| `framework/include/eai_fw/policy.h` | Rule and policy types; 4 functions |
| `framework/src/policy.c` | Rule matching, defaults, dump |
| `cli/src/main.c` (framework branch) | Only in-tree caller: initialises a policy and an orchestrator, does not load a workflow |
| `tests/test_framework.c` | `test_policy_init`, `test_policy_check` (no orchestrator tests exist) |

Both files are compiled into the `eai_framework` static library, which is built when the CMake
option `EAI_BUILD_FRAMEWORK` is `ON` (the default). Both headers are pulled in by
`eai_fw/eai_framework.h`.

---

## Policy engine

### Types

```c
#define EAI_POLICY_MAX_RULES 32

typedef enum {
    EAI_POLICY_ALLOW,
    EAI_POLICY_DENY,
    EAI_POLICY_AUDIT,
} eai_policy_action_t;

typedef struct {
    const char        *subject;
    const char        *resource;
    const char        *operation;
    eai_policy_action_t action;
} eai_policy_rule_t;

typedef struct {
    eai_policy_rule_t rules[EAI_POLICY_MAX_RULES];
    int               rule_count;
    bool              cloud_fallback;
    bool              allow_external_tools;
    uint32_t          max_inference_ms;
    uint32_t          max_memory_mb;

    /* Adaptive policy knobs */
    bool              allow_on_device_learning;
    uint32_t          max_training_steps_per_cycle;
    uint32_t          user_data_retention_days;
    bool              allow_adapter_updates;
} eai_fw_policy_t;
```

### Functions

```c
eai_status_t      eai_fw_policy_init(eai_fw_policy_t *policy);
eai_status_t      eai_fw_policy_add_rule(eai_fw_policy_t *policy, const eai_policy_rule_t *rule);
eai_policy_action_t eai_fw_policy_check(const eai_fw_policy_t *policy,
                                         const char *subject,
                                         const char *resource,
                                         const char *operation);
void              eai_fw_policy_dump(const eai_fw_policy_t *policy);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_fw_policy_init` | Zeroes the struct (no rules) and sets the defaults below. | `EAI_OK`; `EAI_ERR_INVALID` if `policy` is NULL |
| `eai_fw_policy_add_rule` | Copies the rule struct (shallow: the three strings are **borrowed** and must outlive the policy) into the next slot. | `EAI_OK`; `EAI_ERR_INVALID` on NULL; `EAI_ERR_NOMEM` when 32 rules are already stored |
| `eai_fw_policy_check` | Walks rules in insertion order and returns the action of the **first** rule whose subject, resource and operation all match. An `AUDIT` match is logged at INFO level (`fw-policy` module) and `EAI_POLICY_AUDIT` is returned. | First matching action; `EAI_POLICY_ALLOW` if nothing matches or `policy` is NULL |
| `eai_fw_policy_dump` | Prints the knobs and every rule to `stdout` with `printf`. | nothing |

There is no function to remove or reorder rules; edit `rules[]`/`rule_count` directly if needed.

### Matching rules

Each field is compared by an internal `matches(pattern, value)`:

- pattern `"*"` matches any non-NULL value;
- otherwise exact, case-sensitive `strcmp` equality;
- if either the pattern **or the value** is NULL the field does not match, so a rule never
  matches a request whose `resource` is NULL, even with `"*"`.

The default when nothing matches is **allow**. To build a deny-by-default policy, add a final
catch-all rule `{"*", "*", "*", EAI_POLICY_DENY}` after the allow rules (first match wins).

### Defaults set by `eai_fw_policy_init`

| Field | Default | Read by |
|---|---|---|
| `rule_count` | 0 | policy engine |
| `cloud_fallback` | `false` | nothing in `framework/` |
| `allow_external_tools` | `false` | nothing in `framework/` |
| `max_inference_ms` | 30000 | nothing (not enforced) |
| `max_memory_mb` | 512 | nothing (not enforced) |
| `allow_on_device_learning` | `true` | `eai_fw_adaptive_should_train()` |
| `max_training_steps_per_cycle` | 100 | `eai_fw_adaptive_run_training_cycle()` (overrides the adaptive config value whenever a policy is attached) |
| `user_data_retention_days` | 30 | nothing (not enforced) |
| `allow_adapter_updates` | `true` | nothing (not enforced) |

The knobs marked "nothing" are stored and printed by `eai_fw_policy_dump` but no code acts on
them as of this revision.

### Example (from `tests/test_framework.c`)

```c
eai_fw_policy_t pol;
eai_fw_policy_init(&pol);

eai_policy_rule_t rule = {
    .subject   = "orchestrator",
    .resource  = "tool1",
    .operation = "exec",
    .action    = EAI_POLICY_ALLOW,
};
eai_fw_policy_add_rule(&pol, &rule);

eai_fw_policy_check(&pol, "orchestrator", "tool1", "exec"); /* EAI_POLICY_ALLOW (rule) */
eai_fw_policy_check(&pol, "orchestrator", "tool2", "exec"); /* EAI_POLICY_ALLOW (default) */
```

---

## Orchestrator

### Types

```c
#define EAI_FW_MAX_WORKFLOW_STEPS 32

typedef enum {
    EAI_STEP_INFER,
    EAI_STEP_TOOL_CALL,
    EAI_STEP_CONNECTOR_READ,
    EAI_STEP_CONNECTOR_WRITE,
    EAI_STEP_CONDITION,
    EAI_STEP_DELAY,
    EAI_STEP_LEARN,
    EAI_STEP_FEEDBACK,
    EAI_STEP_PREFERENCE,
} eai_step_type_t;

typedef struct {
    eai_step_type_t type;
    const char     *name;
    const char     *target;
    eai_kv_t        params[8];
    int             param_count;
    int             next_on_success;
    int             next_on_failure;
} eai_workflow_step_t;

typedef struct {
    const char         *name;
    eai_workflow_step_t steps[EAI_FW_MAX_WORKFLOW_STEPS];
    int                 step_count;
    bool                repeat;
    uint32_t            interval_ms;
} eai_workflow_t;

typedef enum {
    EAI_ORCH_IDLE,
    EAI_ORCH_RUNNING,
    EAI_ORCH_PAUSED,
    EAI_ORCH_ERROR,
} eai_orch_state_t;

typedef struct {
    eai_fw_runtime_manager_t *rt_mgr;
    eai_tool_registry_t      *tools;
    eai_fw_connector_mgr_t   *connectors;
    eai_fw_policy_t          *policy;
    void                     *adaptive;
    eai_workflow_t           *active_workflow;
    int                       current_step;
    eai_orch_state_t          state;
} eai_fw_orchestrator_t;
```

`eai_kv_t` is `{ const char *key; const char *value; }` from `eai/types.h`. `repeat` and
`interval_ms` exist in the struct but are **not read** by `orchestrator.c`: a workflow always runs
once per `eai_fw_orch_run()` call.

### Functions

```c
eai_status_t eai_fw_orch_init(eai_fw_orchestrator_t *orch,
                               eai_fw_runtime_manager_t *rt_mgr,
                               eai_tool_registry_t *tools,
                               eai_fw_connector_mgr_t *connectors,
                               eai_fw_policy_t *policy);
eai_status_t eai_fw_orch_load_workflow(eai_fw_orchestrator_t *orch, eai_workflow_t *wf);
eai_status_t eai_fw_orch_run(eai_fw_orchestrator_t *orch);
eai_status_t eai_fw_orch_step(eai_fw_orchestrator_t *orch);
eai_status_t eai_fw_orch_pause(eai_fw_orchestrator_t *orch);
eai_status_t eai_fw_orch_resume(eai_fw_orchestrator_t *orch);
void         eai_fw_orch_reset(eai_fw_orchestrator_t *orch);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_fw_orch_init` | Zeroes `*orch`, stores the four pointers (any may be NULL), sets `adaptive = NULL`, state `IDLE`. | `EAI_OK`; `EAI_ERR_INVALID` if `orch` is NULL |
| `eai_fw_orch_load_workflow` | Stores the pointer `wf` (borrowed, not copied) and resets `current_step` to 0. Does not validate steps or change `state`. | `EAI_OK`; `EAI_ERR_INVALID` on NULL |
| `eai_fw_orch_step` | Executes `steps[current_step]` and moves `current_step` (see below). If `current_step >= step_count` it sets state `IDLE` and returns `EAI_OK`. | `EAI_OK`, or the step's error when the step failed and has no failure branch (state becomes `ERROR`); `EAI_ERR_INVALID` if no workflow |
| `eai_fw_orch_run` | Sets state `RUNNING`, `current_step = 0`, then calls `eai_fw_orch_step` while state is `RUNNING` and `current_step < step_count`. Sets state `IDLE` at the end. | `EAI_OK`; the failing step's status on an unhandled failure; `EAI_ERR_INVALID` if no workflow |
| `eai_fw_orch_pause` | Only valid in state `RUNNING`; sets `PAUSED`. | `EAI_OK`; `EAI_ERR_INVALID` otherwise |
| `eai_fw_orch_resume` | Only valid in state `PAUSED`; sets `RUNNING` and continues the same loop as `run` from `current_step`. | as `run`; `EAI_ERR_INVALID` if not paused |
| `eai_fw_orch_reset` | Clears `active_workflow`, `current_step = 0`, state `IDLE`. Does not touch the attached managers. | nothing |

### Step transitions

After a step returns:

- **success** (`EAI_OK`): `current_step = next_on_success` if it is `>= 0`, otherwise
  `current_step + 1`;
- **failure**: `current_step = next_on_failure` if it is `>= 0` (and `eai_fw_orch_step` returns
  `EAI_OK`, so the failure is absorbed); otherwise state becomes `EAI_ORCH_ERROR` and the step's
  status is returned.

Any index `>= step_count` ends the workflow normally. **Set both fields to `-1` for "fall
through".** A zero-initialised step has `next_on_success == 0`, which jumps back to step 0: a
workflow built with `= {0}` and no explicit `-1` loops forever inside `eai_fw_orch_run()`.

### Policy gate

When `orch->policy` is non-NULL, every step first calls
`eai_fw_policy_check(policy, "orchestrator", step->target, "exec")`. Only `EAI_POLICY_DENY`
stops the step (returns `EAI_ERR_PERMISSION`, which then follows the failure branch); `ALLOW`
and `AUDIT` proceed. Because a NULL resource never matches, steps with `target == NULL` (typical
for `INFER`, `DELAY`, `CONDITION`) are always allowed.

### What each step type does

| Type | `target` | `params` keys read | Action / result |
|---|---|---|---|
| `EAI_STEP_INFER` | unused (policy only) | `text` | Calls `eai_fw_rtmgr_infer(rt_mgr, -1, &in, &out)` on the active runtime. The output is placed in a stack buffer and **discarded**. `EAI_ERR_INVALID` if `rt_mgr` is NULL; the runtime returns `EAI_ERR_RUNTIME` if no model is loaded. |
| `EAI_STEP_TOOL_CALL` | tool name | all params passed as tool args | `eai_tool_find()` then `eai_tool_exec(tool, step->params, step->param_count, &result)`. Result discarded. `EAI_ERR_NOT_FOUND` if no such tool, `EAI_ERR_INVALID` if `tools` is NULL. |
| `EAI_STEP_CONNECTOR_READ` | connector name | `address` | `conn->ops->read(conn, addr, buf, EAI_CONNECTOR_BUF_MAX, &n)` into a 4096-byte stack buffer; data discarded. `EAI_ERR_NOT_FOUND` if the connector or its `read` op is missing. |
| `EAI_STEP_CONNECTOR_WRITE` | connector name | `address`, `data` | `conn->ops->write(conn, addr, data, strlen(data))` (length 0 if `data` absent). |
| `EAI_STEP_CONDITION` | - | - | **Placeholder**: logs and returns `EAI_OK` (always the success branch). |
| `EAI_STEP_DELAY` | - | - | **Placeholder**: no sleep, returns `EAI_OK`. |
| `EAI_STEP_LEARN` | - | - | If `orch->adaptive` is set, `eai_fw_adaptive_run_training_cycle()`; otherwise logs a warning and returns `EAI_OK`. |
| `EAI_STEP_FEEDBACK` | - | `score`, `context` | If `adaptive` is set, `eai_fw_adaptive_record_feedback(a, atof(score), context, NULL, NULL)` (score must be within [-1, 1] or the feedback buffer rejects it). No training sample is generated because input/output are NULL. |
| `EAI_STEP_PREFERENCE` | - | `key`, `value` | If `adaptive` and its `prefs` are set and both keys are present, `eai_pref_set(prefs, key, value, EAI_PREF_STRING, 0.8f)`; otherwise `EAI_OK`. |
| any other value | | | `EAI_ERR_UNSUPPORTED` |

Parameter lookup uses `strcmp` on `params[i].key` for `i < param_count`; every key in that range
must be non-NULL. Later duplicates of a key override earlier ones. Values must be NUL-terminated.

There is no `eai_fw_orch_set_adaptive()`; assign the field directly after `eai_fw_orch_init()`:
`orch.adaptive = &my_adaptive;` (an `eai_fw_adaptive_t *`, see `eai_fw/adaptive.h`).

### Example

Uses the built-in `device.read_sensor` tool from `common/src/tools_builtin.c` (which returns a
simulated reading) and no runtime, so only the tool and delay steps do anything. A policy rule
denies a connector write that is reached only on failure.

```c
#include "eai/tools_builtin.h"
#include "eai_fw/orchestrator.h"

static eai_workflow_t wf = {
    .name = "demo",
    .step_count = 3,
    .steps = {
        { .type = EAI_STEP_TOOL_CALL, .name = "read", .target = "device.read_sensor",
          .params = { { "sensor_id", "temp0" } }, .param_count = 1,
          .next_on_success = 2, .next_on_failure = 1 },
        { .type = EAI_STEP_CONNECTOR_WRITE, .name = "alarm", .target = "mqtt",
          .next_on_success = -1, .next_on_failure = -1 },
        { .type = EAI_STEP_DELAY, .name = "wait",
          .next_on_success = -1, .next_on_failure = -1 },
    },
};

eai_status_t run_demo(void)
{
    static eai_tool_registry_t tools;   /* large: keep off the stack */
    eai_tool_registry_init(&tools);
    eai_tool_device_read_sensor_register(&tools);

    eai_fw_policy_t pol;
    eai_fw_policy_init(&pol);
    eai_policy_rule_t deny_mqtt = { "orchestrator", "mqtt", "exec", EAI_POLICY_DENY };
    eai_fw_policy_add_rule(&pol, &deny_mqtt);

    eai_fw_orchestrator_t orch;
    eai_fw_orch_init(&orch, NULL, &tools, NULL, &pol);
    eai_fw_orch_load_workflow(&orch, &wf);
    return eai_fw_orch_run(&orch);  /* runs step 0, then step 2; EAI_OK */
}
```

## Threading and ownership

- All pointers given to `eai_fw_orch_init`, `eai_fw_orch_load_workflow` and the rule strings
  given to `eai_fw_policy_add_rule` are borrowed; the caller keeps them alive.
- Neither module uses locks. `eai_fw_orch_run` blocks the calling thread until the workflow ends.
  `eai_fw_orch_pause` can only be reached from another thread or from inside a step callback,
  and the `state` field is a plain enum (no atomics): not thread-safe as observed.
- `exec_step` places up to ~8 KB of buffers on the stack (`eai_inference_output_t` with a 4096-byte
  text field, a 4096-byte connector buffer, or a 4 KB `eai_tool_result_t`), which matters on
  small RTOS stacks.

## Limitations

- No orchestrator unit tests exist in `tests/`; behaviour above is from reading `orchestrator.c`.
- Step outputs (inference text, tool result, connector data) are not stored or passed to later
  steps; there is no data flow between steps.
- `CONDITION` and `DELAY` are placeholders; `repeat` and `interval_ms` are ignored.
- Pausing from inside a running `eai_fw_orch_run()` loop exits the loop, but the loop then
  overwrites the state with `EAI_ORCH_IDLE`, so a subsequent `eai_fw_orch_resume()` returns
  `EAI_ERR_INVALID`. Pause/resume only works as intended when driving the workflow with
  `eai_fw_orch_step()` yourself.
- The policy subject and operation are hard-coded to `"orchestrator"` / `"exec"`.
- Policy knobs other than the two adaptive ones are not enforced anywhere.
- `eai_fw_policy_dump` indexes a 3-entry name table with `r->action` and passes rule strings to
  `printf("%s")` unchecked: an out-of-range action or NULL pattern is undefined behaviour there.
