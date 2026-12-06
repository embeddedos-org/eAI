// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_LOG_H
#define EAI_LOG_H

#include "eai/types.h"
#include <stdio.h>

void eai_log_set_level(eai_log_level_t level);
eai_log_level_t eai_log_get_level(void);
void eai_log_set_output(FILE *fp);
FILE *eai_log_get_output(void);
/*
 * Write a formatted log line to the active log output.
 *
 * Emits "HH:MM:SS [LEVEL] module: text", colourised by level, followed by a
 * colour reset and a newline, then flushes. The destination is the stream
 * given to eai_log_set_output(), or stderr when none has been set.
 *
 * Parameters:
 *   level  - Severity of the line. Values outside EAI_LVL_TRACE..EAI_LVL_FATAL
 *            are rejected; levels below eai_log_get_level() are dropped.
 *   module - Short subsystem tag. Printed as "?" when NULL.
 *   fmt    - printf-style format string. NULL is rejected, so vfprintf() is
 *            never reached with a NULL format.
 *   ...    - Arguments consumed by fmt.
 *
 * Returns:
 *   Nothing. The call is a no-op when fmt is NULL, when level is out of range,
 *   or when level is below the configured threshold.
 *
 * Example:
 *   eai_log_set_level(EAI_LVL_INFO);
 *   eai_log_write(EAI_LVL_WARN,  "net", "link down after %d retries", 3);
 *   eai_log_write(EAI_LVL_DEBUG, "net", "below threshold, dropped");
 *   eai_log_write(EAI_LVL_WARN,  NULL,  "module tag omitted");
 *   eai_log_write(EAI_LVL_WARN,  "net", NULL);
 *
 *   Produces exactly two lines (colour escapes omitted here):
 *     15:29:01 [WARN] net: link down after 3 retries
 *     15:29:01 [WARN] ?: module tag omitted
 *   The EAI_LVL_DEBUG call is below the threshold and the NULL-fmt call is a
 *   no-op, so neither emits anything.
 */
void eai_log_write(eai_log_level_t level, const char *module, const char *fmt, ...);

#define EAI_LOG_TRACE(mod, ...) eai_log_write(EAI_LVL_TRACE, mod, __VA_ARGS__)
#define EAI_LOG_DEBUG(mod, ...) eai_log_write(EAI_LVL_DEBUG, mod, __VA_ARGS__)
#define EAI_LOG_INFO(mod, ...)  eai_log_write(EAI_LVL_INFO,  mod, __VA_ARGS__)
#define EAI_LOG_WARN(mod, ...)  eai_log_write(EAI_LVL_WARN,  mod, __VA_ARGS__)
#define EAI_LOG_ERROR(mod, ...) eai_log_write(EAI_LVL_ERROR, mod, __VA_ARGS__)
#define EAI_LOG_FATAL(mod, ...) eai_log_write(EAI_LVL_FATAL, mod, __VA_ARGS__)

#endif /* EAI_LOG_H */
