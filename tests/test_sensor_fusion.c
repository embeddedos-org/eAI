// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_sensor_fusion.c
 * @brief Tests for the sensor fusion groups in framework/src/sensor_fusion.c.
 */

#include "eai_fw/sensor_fusion.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int tests_run = 0;
static int tests_passed = 0;

#define CHECK(cond, msg)                                                  \
    do {                                                                  \
        tests_run++;                                                      \
        if (!(cond)) {                                                    \
            printf("  [FAIL] %s (line %d)\n", (msg), __LINE__);           \
            return 1;                                                     \
        }                                                                 \
        tests_passed++;                                                   \
    } while (0)

/* Two sources in one group; only "a" has ever reported a value. */
static int setup_one_reported(eai_fw_sensor_fusion_t *sf, eai_fusion_algorithm_t algo)
{
    if (eai_fw_fusion_init(sf) != EAI_OK) return 0;
    if (eai_fw_fusion_create_group(sf, "temp", algo) != EAI_OK) return 0;
    if (eai_fw_fusion_add_source(sf, "temp", "a", 1.0f) != EAI_OK) return 0;
    if (eai_fw_fusion_add_source(sf, "temp", "b", 1.0f) != EAI_OK) return 0;
    if (eai_fw_fusion_update_source(sf, "temp", "a", 20.0f) != EAI_OK) return 0;
    return 1;
}

static int test_weighted_avg_ignores_unreported_source(void)
{
    eai_fw_sensor_fusion_t sf;
    float value = 0.0f, confidence = 0.0f;

    CHECK(setup_one_reported(&sf, EAI_FUSION_WEIGHTED_AVG), "setup");
    CHECK(eai_fw_fusion_fuse(&sf, "temp") == EAI_OK, "fuse succeeds");
    eai_fw_fusion_get(&sf, "temp", &value, &confidence);
    printf("  weighted_avg: value=%.2f confidence=%.2f\n", value, confidence);
    CHECK(fabsf(value - 20.0f) < 1e-4f, "weighted average is the one reported value");
    CHECK(fabsf(confidence - 0.5f) < 1e-4f, "confidence is 1 of 2 sources");
    CHECK(eai_fw_fusion_active_sources(&sf, "temp") == 1,
          "a source that never reported is not counted as active");
    return 0;
}

static int test_min_value_ignores_unreported_source(void)
{
    eai_fw_sensor_fusion_t sf;
    float value = 0.0f;

    CHECK(setup_one_reported(&sf, EAI_FUSION_MIN_VALUE), "setup");
    CHECK(eai_fw_fusion_fuse(&sf, "temp") == EAI_OK, "fuse succeeds");
    eai_fw_fusion_get(&sf, "temp", &value, NULL);
    printf("  min_value:    value=%.2f\n", value);
    CHECK(fabsf(value - 20.0f) < 1e-4f, "minimum is not the unreported source's 0");
    return 0;
}

static int test_no_reported_source_is_not_fused(void)
{
    eai_fw_sensor_fusion_t sf;
    float confidence = 1.0f;

    CHECK(eai_fw_fusion_init(&sf) == EAI_OK, "init");
    CHECK(eai_fw_fusion_create_group(&sf, "temp", EAI_FUSION_WEIGHTED_AVG) == EAI_OK, "group");
    CHECK(eai_fw_fusion_add_source(&sf, "temp", "a", 1.0f) == EAI_OK, "source a");
    CHECK(eai_fw_fusion_fuse(&sf, "temp") == EAI_ERR_NOT_FOUND,
          "a group with no reported value has nothing to fuse");
    eai_fw_fusion_get(&sf, "temp", NULL, &confidence);
    CHECK(confidence == 0.0f, "confidence is 0 with no data");
    return 0;
}

static int test_validation_and_nan_guards(void)
{
    eai_fw_sensor_fusion_t sf;
    char long_name[EAI_FUSION_NAME_MAX + 8];
    memset(long_name, 's', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';

    CHECK(eai_fw_fusion_init(&sf) == EAI_OK, "init");
    CHECK(eai_fw_fusion_create_group(&sf, "", EAI_FUSION_WEIGHTED_AVG) == EAI_ERR_INVALID,
          "empty group name rejected");
    CHECK(eai_fw_fusion_create_group(&sf, long_name, EAI_FUSION_WEIGHTED_AVG) == EAI_ERR_INVALID,
          "over-long group name rejected");
    CHECK(eai_fw_fusion_create_group(&sf, "bad", (eai_fusion_algorithm_t)99) == EAI_ERR_INVALID,
          "invalid algorithm rejected");
    CHECK(eai_fw_fusion_create_group(&sf, "k", EAI_FUSION_KALMAN) == EAI_OK, "valid group");

    CHECK(eai_fw_fusion_add_source(&sf, "k", "", 1.0f) == EAI_ERR_INVALID,
          "empty source name rejected");
    CHECK(eai_fw_fusion_add_source(&sf, "k", long_name, 1.0f) == EAI_ERR_INVALID,
          "over-long source name rejected");
    CHECK(eai_fw_fusion_add_source(&sf, "k", "s1", NAN) == EAI_ERR_INVALID,
          "NaN weight rejected");
    CHECK(eai_fw_fusion_add_source(&sf, "k", "s1", INFINITY) == EAI_ERR_INVALID,
          "Inf weight rejected");
    CHECK(eai_fw_fusion_add_source(&sf, "k", "s1", 0.0f) == EAI_ERR_INVALID,
          "zero weight rejected");
    CHECK(eai_fw_fusion_add_source(&sf, "k", "s1", -2.0f) == EAI_ERR_INVALID,
          "negative weight rejected");
    CHECK(eai_fw_fusion_add_source(&sf, "k", "s1", 1.0f) == EAI_OK, "valid source");
    CHECK(eai_fw_fusion_add_source(&sf, "k", "s1", 2.0f) == EAI_ERR_INVALID,
          "duplicate source rejected");

    CHECK(eai_fw_fusion_update_source(&sf, "k", "s1", 10.0f) == EAI_OK, "valid update");
    CHECK(eai_fw_fusion_update_source(&sf, "k", "s1", NAN) == EAI_ERR_INVALID,
          "NaN reading rejected");
    CHECK(eai_fw_fusion_update_source(&sf, "k", "s1", INFINITY) == EAI_ERR_INVALID,
          "Inf reading rejected");
    CHECK(eai_fw_fusion_fuse(&sf, "k") == EAI_OK, "fuse after rejected NaN succeeds");
    float val = 0.0f;
    CHECK(eai_fw_fusion_get(&sf, "k", &val, NULL) == EAI_OK && isfinite(val),
          "fused Kalman estimate remains finite");

    /* Backwards clock step (last_update_ts in the future) must not mark source stale. */
    sf.groups[0].sources[0].last_update_ts = UINT64_MAX;
    CHECK(eai_fw_fusion_fuse(&sf, "k") == EAI_OK, "future timestamp not marked stale");
    CHECK(sf.groups[0].sources[0].status == EAI_FUSION_SRC_OK,
          "source status stays OK on backwards clock step");

    /* Duplicate group on a full registry must return EAI_ERR_INVALID, not EAI_ERR_NOMEM. */
    for (int i = 1; i < EAI_FUSION_MAX_GROUPS; i++) {
        char gname[16];
        snprintf(gname, sizeof(gname), "g%d", i);
        CHECK(eai_fw_fusion_create_group(&sf, gname, EAI_FUSION_WEIGHTED_AVG) == EAI_OK,
              "fill fusion groups");
    }
    CHECK(eai_fw_fusion_create_group(&sf, "k", EAI_FUSION_KALMAN) == EAI_ERR_INVALID,
          "duplicate group on full table returns EAI_ERR_INVALID");

    /* Corrupt group_count must fail closed. */
    sf.group_count = -1;
    CHECK(eai_fw_fusion_active_sources(&sf, "k") == 0, "corrupt count returns 0 active");
    CHECK(eai_fw_fusion_fuse(&sf, "k") == EAI_ERR_INVALID, "corrupt count rejected on fuse");
    CHECK(eai_fw_fusion_get(&sf, "k", &val, NULL) == EAI_ERR_INVALID,
          "corrupt count rejected on get");
    CHECK(eai_fw_fusion_set_stale_timeout(&sf, "k", "s1", 1000) == EAI_ERR_INVALID,
          "corrupt count rejected on set_stale_timeout");
    return 0;
}

int main(void)
{
    int failed = 0;

    printf("=== Sensor fusion tests ===\n");
    failed |= test_weighted_avg_ignores_unreported_source();
    failed |= test_min_value_ignores_unreported_source();
    failed |= test_no_reported_source_is_not_fused();
    failed |= test_validation_and_nan_guards();

    printf("=== Results: %d/%d checks passed ===\n", tests_passed, tests_run);
    return failed ? 1 : 0;
}
