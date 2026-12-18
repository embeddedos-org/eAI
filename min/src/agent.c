// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_min/agent.h"
#include "eai/log.h"
#include <string.h>
#include <stdio.h>

#ifdef _MSC_VER
#define strtok_r strtok_s
#endif

#define LOG_MOD "min-agent"

eai_status_t eai_min_agent_init(eai_min_agent_t *agent,
                                 eai_min_runtime_t *runtime,
                                 eai_tool_registry_t *tools,
                                 eai_mem_lite_t *memory)
{
    if (!agent || !runtime) return EAI_ERR_INVALID;
    memset(agent, 0, sizeof(*agent));
    agent->runtime  = runtime;
    agent->tools    = tools;
    agent->memory   = memory;
    agent->preferences = NULL;
    agent->feedback = NULL;
    agent->state    = EAI_AGENT_IDLE;
    agent->iteration = 0;
    return EAI_OK;
}

eai_status_t eai_min_agent_set_adaptive(eai_min_agent_t *agent,
                                         eai_preference_store_t *prefs,
                                         eai_feedback_buffer_t *feedback)
{
    if (!agent) return EAI_ERR_INVALID;
    agent->preferences = prefs;
    agent->feedback = feedback;
    return EAI_OK;
}

static void append_preferences_to_prompt(const eai_min_agent_t *agent, char *prompt, size_t prompt_size)
{
    if (!agent->preferences || agent->preferences->count == 0) return;

    size_t plen = strlen(prompt);
    int written = snprintf(prompt + plen, prompt_size - plen, "\n[User Preferences]\n");
    if (written <= 0) return;
    plen += (size_t)written;

    /* sort by weight descending — simple selection of top 10 */
    int indices[EAI_PREF_MAX_ENTRIES];
    int count = agent->preferences->count;
    for (int i = 0; i < count; i++) indices[i] = i;

    for (int i = 0; i < count - 1 && i < 10; i++) {
        int max_idx = i;
        for (int j = i + 1; j < count; j++) {
            if (agent->preferences->entries[indices[j]].weight >
                agent->preferences->entries[indices[max_idx]].weight)
                max_idx = j;
        }
        if (max_idx != i) {
            int tmp = indices[i];
            indices[i] = indices[max_idx];
            indices[max_idx] = tmp;
        }
    }

    int max_prefs = count < 10 ? count : 10;
    for (int i = 0; i < max_prefs && plen < prompt_size - 64; i++) {
        const eai_preference_t *p = &agent->preferences->entries[indices[i]];
        written = snprintf(prompt + plen, prompt_size - plen,
                           "- %s: %s (w=%.2f)\n", p->key, p->value, p->weight);
        if (written > 0) plen += (size_t)written;
    }
}

/* tool_result: what the tool called in the previous step returned, or NULL */
static eai_status_t agent_think(eai_min_agent_t *agent, const char *goal,
                                const char *tool_result)
{
    char prompt[EAI_AGENT_PROMPT_MAX];
    snprintf(prompt, sizeof(prompt),
             "You are an embedded AI agent. Goal: %s\n"
             "Available tools: ", goal);

    /* append tool names */
    if (agent->tools) {
        /* Carry the prompt length forward instead of re-measuring the whole
         * prompt once per tool (up to EAI_TOOL_REGISTRY_MAX passes over up to
         * EAI_AGENT_PROMPT_MAX bytes). snprintf reports the length it wanted
         * to write; once output is truncated the buffer holds size - 1
         * characters, which is exactly what strlen() returned before. */
        size_t plen = strlen(prompt);
        for (int i = 0; i < agent->tools->count; i++) {
            int n = snprintf(prompt + plen, sizeof(prompt) - plen,
                             "%s%s", i > 0 ? ", " : "", agent->tools->tools[i].name);
            if (n < 0) {
                plen = strlen(prompt);
            } else if ((size_t)n >= sizeof(prompt) - plen) {
                plen = sizeof(prompt) - 1;
            } else {
                plen += (size_t)n;
            }
        }
    }

    /* the result of the tool the model asked for */
    if (tool_result && tool_result[0] != '\0') {
        size_t plen = strlen(prompt);
        snprintf(prompt + plen, sizeof(prompt) - plen, "\n%s", tool_result);
    }

    /* check memory for context */
    if (agent->memory) {
        const char *ctx = eai_mem_lite_get(agent->memory, "last_context");
        if (ctx) {
            size_t plen = strlen(prompt);
            snprintf(prompt + plen, sizeof(prompt) - plen,
                     "\nPrevious context: %s", ctx);
        }
    }

    /* inject user preferences */
    append_preferences_to_prompt(agent, prompt, sizeof(prompt));

    /* append feedback summary */
    if (agent->feedback && agent->feedback->count > 0) {
        float avg = eai_feedback_avg_score(agent->feedback, 10);
        size_t plen = strlen(prompt);
        snprintf(prompt + plen, sizeof(prompt) - plen,
                 "\n[Feedback] avg_score=%.2f (last %d entries)\n",
                 avg, agent->feedback->count < 10 ? agent->feedback->count : 10);
    }

    char output[4096];
    eai_status_t s = eai_min_runtime_infer(agent->runtime, prompt, output, sizeof(output));
    if (s != EAI_OK) {
        agent->state = EAI_AGENT_ERROR;
        return s;
    }

    strncpy(agent->last_output, output, sizeof(agent->last_output) - 1);
    agent->last_output[sizeof(agent->last_output) - 1] = '\0';

    /* check if output contains tool call pattern "CALL:<tool_name>(<args>)" */
    if (strncmp(output, "CALL:", 5) == 0) {
        agent->state = EAI_AGENT_TOOL_CALL;
    } else {
        agent->state = EAI_AGENT_DONE;
    }

    return EAI_OK;
}

static eai_status_t agent_handle_tool_call(eai_min_agent_t *agent)
{
    /* parse "CALL:<tool_name>(<key>=<val>)" first: the tool name is needed
     * for the failure message even when there is no registry to search. */
    char tool_name[EAI_TOOL_NAME_MAX];

    const char *p = agent->last_output + 5;  /* skip "CALL:" */
    const char *paren = strchr(p, '(');
    if (!paren) {
        /* Malformed CALL: — no tool name to report. Feed the failure back
         * to the model (state THINKING) instead of erroring out: the model
         * can retry with a well-formed call or stop. */
        snprintf(agent->last_output, sizeof(agent->last_output),
                 "Tool call failed: %d", (int)EAI_ERR_INVALID);
        agent->state = EAI_AGENT_THINKING;
        return EAI_ERR_INVALID;
    }

    size_t name_len = (size_t)(paren - p);
    if (name_len >= sizeof(tool_name)) name_len = sizeof(tool_name) - 1;
    memcpy(tool_name, p, name_len);
    tool_name[name_len] = '\0';

    if (!agent->tools) {
        snprintf(agent->last_output, sizeof(agent->last_output),
                 "Tool %s failed: %d", tool_name, (int)EAI_ERR_NOT_FOUND);
        agent->state = EAI_AGENT_THINKING;
        return EAI_ERR_NOT_FOUND;
    }

    eai_tool_t *tool = eai_tool_find(agent->tools, tool_name);
    if (!tool) {
        EAI_LOG_ERROR(LOG_MOD, "tool not found: %s", tool_name);
        snprintf(agent->last_output, sizeof(agent->last_output),
                 "Tool %s failed: %d", tool_name, (int)EAI_ERR_NOT_FOUND);
        agent->state = EAI_AGENT_THINKING;
        return EAI_ERR_NOT_FOUND;
    }

    /* parse arguments from "CALL:tool_name(key=val, key2=val2)" */
    char args_str[1024];
    static char key_bufs[EAI_TOOL_MAX_PARAMS][128];
    static char val_bufs[EAI_TOOL_MAX_PARAMS][256];
    eai_kv_t args[EAI_TOOL_MAX_PARAMS];
    int arg_count = 0;

    const char *args_start = paren + 1;
    const char *args_end = strchr(args_start, ')');
    if (args_end && args_end > args_start) {
        size_t args_len = (size_t)(args_end - args_start);
        if (args_len >= sizeof(args_str)) args_len = sizeof(args_str) - 1;
        memcpy(args_str, args_start, args_len);
        args_str[args_len] = '\0';

        char *saveptr = NULL;
        char *token = strtok_r(args_str, ",", &saveptr);
        while (token && arg_count < EAI_TOOL_MAX_PARAMS) {
            while (*token == ' ') token++;
            char *eq = strchr(token, '=');
            if (eq) {
                size_t klen = (size_t)(eq - token);
                while (klen > 0 && token[klen - 1] == ' ') klen--;
                if (klen >= sizeof(key_bufs[0])) klen = sizeof(key_bufs[0]) - 1;
                memcpy(key_bufs[arg_count], token, klen);
                key_bufs[arg_count][klen] = '\0';

                const char *vstart = eq + 1;
                while (*vstart == ' ') vstart++;
                size_t vlen = strlen(vstart);
                while (vlen > 0 && vstart[vlen - 1] == ' ') vlen--;
                if (vlen >= sizeof(val_bufs[0])) vlen = sizeof(val_bufs[0]) - 1;
                memcpy(val_bufs[arg_count], vstart, vlen);
                val_bufs[arg_count][vlen] = '\0';

                args[arg_count].key   = key_bufs[arg_count];
                args[arg_count].value = val_bufs[arg_count];
                arg_count++;
            }
            token = strtok_r(NULL, ",", &saveptr);
        }
    }

    eai_tool_result_t result;
    eai_status_t s = eai_tool_exec(tool, args, arg_count, &result);

    if (s == EAI_OK) {
        snprintf(agent->last_output, sizeof(agent->last_output),
                 "Tool %s returned: %.*s", tool_name, (int)result.len, result.data);
    } else {
        /* Feed the failure back to the model on the next think: without
         * this the run loop rebuilds the prompt byte-identical and a
         * deterministic model repeats the same CALL: until
         * max_iterations (#101). */
        snprintf(agent->last_output, sizeof(agent->last_output),
                 "Tool %s failed: %d", tool_name, (int)s);
    }

    agent->state = EAI_AGENT_THINKING;
    return s;
}

eai_status_t eai_min_agent_run(eai_min_agent_t *agent, const eai_agent_task_t *task)
{
    if (!agent || !task || !task->goal) return EAI_ERR_INVALID;

    int max_iter = task->max_iterations > 0 ? task->max_iterations : EAI_AGENT_MAX_ITERATIONS;
    agent->state = EAI_AGENT_THINKING;
    agent->iteration = 0;
    bool have_tool_result = false;

    EAI_LOG_INFO(LOG_MOD, "agent starting: goal='%s'", task->goal);

    while (agent->iteration < max_iter) {
        agent->iteration++;

        if (agent->state == EAI_AGENT_THINKING) {
            /* last_output holds "Tool <name> returned: ..." after a tool call */
            eai_status_t s = agent_think(agent, task->goal,
                                         have_tool_result ? agent->last_output : NULL);
            have_tool_result = false;
            if (s != EAI_OK) return s;
        }

        if (agent->state == EAI_AGENT_TOOL_CALL) {
            eai_status_t s = agent_handle_tool_call(agent);
            if (s != EAI_OK) {
                EAI_LOG_WARN(LOG_MOD, "tool call failed, continuing");
            }
            /* Success or failure, last_output now holds the tool's outcome
             * ("Tool <name> returned: ..." or "Tool <name> failed: <code>"),
             * so the next prompt carries it and the model can retry
             * differently or stop instead of repeating the same CALL:
             * until max_iterations (#101). */
            have_tool_result = true;
            continue;
        }

        if (agent->state == EAI_AGENT_DONE) {
            EAI_LOG_INFO(LOG_MOD, "agent completed in %d iterations", agent->iteration);

            /* store result in memory */
            if (agent->memory) {
                eai_mem_lite_set(agent->memory, "last_context",
                                 agent->last_output, false);
            }
            return EAI_OK;
        }

        if (agent->state == EAI_AGENT_ERROR) {
            EAI_LOG_ERROR(LOG_MOD, "agent error at iteration %d", agent->iteration);
            return EAI_ERR_RUNTIME;
        }
    }

    EAI_LOG_WARN(LOG_MOD, "agent reached max iterations (%d)", max_iter);
    agent->state = EAI_AGENT_DONE;
    return EAI_OK;
}

eai_status_t eai_min_agent_step(eai_min_agent_t *agent)
{
    if (!agent) return EAI_ERR_INVALID;
    if (agent->state == EAI_AGENT_DONE || agent->state == EAI_AGENT_ERROR)
        return EAI_OK;

    agent->iteration++;
    return agent_think(agent, "continue previous task", NULL);
}

const char *eai_min_agent_output(const eai_min_agent_t *agent)
{
    if (!agent) return NULL;
    return agent->last_output;
}

void eai_min_agent_reset(eai_min_agent_t *agent)
{
    if (!agent) return;
    agent->state = EAI_AGENT_IDLE;
    agent->iteration = 0;
    memset(agent->last_output, 0, sizeof(agent->last_output));
}
