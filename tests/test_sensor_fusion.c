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

/* fuse() counts usable sources in the group it looked up: with several
 * groups, fusing a later one must use that group's sources only, a source
 * that went stale during this call must not be counted, and the other
 * groups must be left alone. */
static int test_fuse_later_group_counts_its_own_sources(void)
{
    eai_fw_sensor_fusion_t sf;
    float value = 0.0f, confidence = 0.0f;

    CHECK(eai_fw_fusion_init(&sf) == EAI_OK, "init");
    CHECK(eai_fw_fusion_create_group(&sf, "first", EAI_FUSION_WEIGHTED_AVG) == EAI_OK, "group first");
    CHECK(eai_fw_fusion_create_group(&sf, "second", EAI_FUSION_WEIGHTED_AVG) == EAI_OK, "group second");
    CHECK(eai_fw_fusion_add_source(&sf, "first", "x", 1.0f) == EAI_OK, "source first/x");
    CHECK(eai_fw_fusion_update_source(&sf, "first", "x", 5.0f) == EAI_OK, "update first/x");
    CHECK(eai_fw_fusion_add_source(&sf, "second", "a", 1.0f) == EAI_OK, "source second/a");
    CHECK(eai_fw_fusion_add_source(&sf, "second", "b", 3.0f) == EAI_OK, "source second/b");
    CHECK(eai_fw_fusion_add_source(&sf, "second", "c", 1.0f) == EAI_OK, "source second/c");
    CHECK(eai_fw_fusion_add_source(&sf, "second", "d", 1.0f) == EAI_OK, "source second/d");
    CHECK(eai_fw_fusion_update_source(&sf, "second", "a", 10.0f) == EAI_OK, "update second/a");
    CHECK(eai_fw_fusion_update_source(&sf, "second", "b", 30.0f) == EAI_OK, "update second/b");
    CHECK(eai_fw_fusion_update_source(&sf, "second", "c", 99.0f) == EAI_OK, "update second/c");
    /* "c" last reported long ago: fuse() must mark it stale and skip it.
     * "d" never reported. */
    sf.groups[1].sources[2].last_update_ts = 1;
    CHECK(eai_fw_fusion_set_stale_timeout(&sf, "second", "c", 1000) == EAI_OK, "timeout c");

    CHECK(eai_fw_fusion_fuse(&sf, "second") == EAI_OK, "fuse second succeeds");
    eai_fw_fusion_get(&sf, "second", &value, &confidence);
    printf("  second group: value=%.2f confidence=%.2f\n", value, confidence);
    CHECK(sf.groups[1].sources[2].status == EAI_FUSION_SRC_STALE, "c is marked stale");
    CHECK(fabsf(value - 25.0f) < 1e-4f, "weighted average of a and b only");
    CHECK(fabsf(confidence - 0.5f) < 1e-4f, "confidence is 2 of 4 sources");
    CHECK(eai_fw_fusion_active_sources(&sf, "second") == 2, "two usable sources");
    CHECK(sf.groups[0].confidence == 0.0f && sf.groups[0].last_fused_ts == 0,
          "the first group is not fused");
    CHECK(eai_fw_fusion_fuse(&sf, "missing") == EAI_ERR_NOT_FOUND, "unknown group");
    return 0;
}

int main(void)
{
    int failed = 0;

    printf("=== Sensor fusion tests ===\n");
    failed |= test_weighted_avg_ignores_unreported_source();
    failed |= test_min_value_ignores_unreported_source();
    failed |= test_no_reported_source_is_not_fused();
    failed |= test_fuse_later_group_counts_its_own_sources();

    printf("=== Results: %d/%d checks passed ===\n", tests_passed, tests_run);
    return failed ? 1 : 0;
}
