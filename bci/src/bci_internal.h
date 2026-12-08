// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EAI_BCI_INTERNAL_H
#define EAI_BCI_INTERNAL_H

#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>

/** Parse a base-10 integer within [min_val, max_val] with strict syntax checking. */
static inline bool bci_parse_int_range(const char *s, int min_val, int max_val, int *out)
{
    if (!s || s[0] < '0' || s[0] > '9') return false;
    errno = 0;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (errno == ERANGE || !end || *end != '\0' || v < min_val || v > max_val) {
        return false;
    }
    *out = (int)v;
    return true;
}

#endif /* EAI_BCI_INTERNAL_H */
