// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/* Internal to eai_min: not part of the public API. */
#ifndef EAI_MIN_SHA256_FILE_H
#define EAI_MIN_SHA256_FILE_H

#include "eai/types.h"

#define EAI_MIN_SHA256_HEX_LEN 64

/* Hash the file at path with SHA-256 and write the digest to out_hex as
 * 64 lowercase hex characters plus a terminating NUL. Returns
 * EAI_ERR_NOT_FOUND if the file cannot be opened. */
eai_status_t eai_min_sha256_file_hex(const char *path,
                                     char out_hex[EAI_MIN_SHA256_HEX_LEN + 1]);

#endif /* EAI_MIN_SHA256_FILE_H */
