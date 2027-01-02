// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_ekf_nonfinite.c
 * @brief A reading that is not a finite number must not reach the estimate.
 *
 * eai_ekf_update() adds K * (z - H x) to every state. With a NaN or infinite
 * z that sum is NaN, it stays NaN through every later predict and update, and
 * each call still returns EAI_OK. One dropped sample must cost one update, not
 * the filter.
 */

#include "eai_fw/ekf.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int checks_run = 0;
static int checks_failed = 0;

/* Unlike an assert, a failed check does not stop the run: every case is
 * reported, so one run shows everything that is wrong. */
#define CHECK(cond, msg)                                                  \
    do {                                                                  \
        checks_run++;                                                     \
        if (cond) {                                                       \
            printf("  [PASS] %s\n", (msg));                               \
        } else {                                                          \
            checks_failed++;                                              \
            printf("  [FAIL] %s (line %d)\n", (msg), __LINE__);           \
        }                                                                 \
    } while (0)

static const float Q2[4] = { 0.001f, 0.0f, 0.0f, 0.001f };
static const float H_POS[2] = { 1.0f, 0.0f };
static const float R1[1] = { 0.25f };
#define DT 0.1f
#define TRUE_VELOCITY 2.0f

/* A position/velocity filter that has already seen `steps` good positions of
 * a target moving at TRUE_VELOCITY. */
static void tracking_filter(eai_ekf_t *ekf, float *F, int steps)
{
    eai_ekf_init(ekf, 2, 500.0f);
    eai_ekf_const_velocity_F(F, 2, DT);
    for (int k = 1; k <= steps; k++) {
        const float z[1] = { TRUE_VELOCITY * DT * (float)k };
        eai_ekf_predict(ekf, F, Q2);
        eai_ekf_update(ekf, z, 1, H_POS, R1);
    }
}

static void check_reading_refused(float bad, const char *refused_msg,
                                  const char *untouched_msg)
{
    eai_ekf_t ekf;
    float F[4];
    tracking_filter(&ekf, F, 6);
    eai_ekf_predict(&ekf, F, Q2);

    eai_ekf_t before;
    memcpy(&before, &ekf, sizeof(ekf));

    const float z[1] = { bad };
    CHECK(eai_ekf_update(&ekf, z, 1, H_POS, R1) == EAI_ERR_INVALID, refused_msg);
    CHECK(memcmp(ekf.x, before.x, sizeof(ekf.x)) == 0 &&
          memcmp(ekf.P, before.P, sizeof(ekf.P)) == 0, untouched_msg);
}

static void test_nonfinite_reading_is_refused(void)
{
    printf("-- a reading that is not a finite number --\n");

    check_reading_refused(NAN, "NaN reading returns EAI_ERR_INVALID",
                          "NaN reading leaves state and covariance as they were");
    check_reading_refused(INFINITY, "+infinity reading returns EAI_ERR_INVALID",
                          "+infinity reading leaves state and covariance as they were");
    check_reading_refused(-INFINITY, "-infinity reading returns EAI_ERR_INVALID",
                          "-infinity reading leaves state and covariance as they were");
}

static void test_one_bad_reading_of_two(void)
{
    printf("-- two readings in one update, one of them NaN --\n");

    eai_ekf_t ekf;
    eai_ekf_init(&ekf, 2, 10.0f);
    eai_ekf_t before;
    memcpy(&before, &ekf, sizeof(ekf));

    const float H[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    const float R[4] = { 0.25f, 0.0f, 0.0f, 0.25f };
    const float z[2] = { 1.0f, NAN };

    CHECK(eai_ekf_update(&ekf, z, 2, H, R) == EAI_ERR_INVALID,
          "update with one NaN among two readings returns EAI_ERR_INVALID");
    CHECK(memcmp(ekf.x, before.x, sizeof(ekf.x)) == 0 &&
          memcmp(ekf.P, before.P, sizeof(ekf.P)) == 0,
          "the good reading of that update is not applied either");
}

static void test_filter_survives_a_dropout(void)
{
    printf("-- tracking goes on after a dropped sample --\n");

    eai_ekf_t ekf;
    float F[4];
    tracking_filter(&ekf, F, 6);

    /* Sample 7 is lost. */
    const float lost[1] = { NAN };
    eai_ekf_predict(&ekf, F, Q2);
    (void)eai_ekf_update(&ekf, lost, 1, H_POS, R1);

    int all_ok = 1;
    for (int k = 8; k <= 40; k++) {
        const float z[1] = { TRUE_VELOCITY * DT * (float)k };
        eai_ekf_predict(&ekf, F, Q2);
        if (eai_ekf_update(&ekf, z, 1, H_POS, R1) != EAI_OK) all_ok = 0;
    }

    const float pos = eai_ekf_state(&ekf, 0);
    const float vel = eai_ekf_state(&ekf, 1);
    printf("  after 33 more good samples: position %.3f (true 8.000), "
           "velocity %.3f (true 2.000)\n", (double)pos, (double)vel);

    CHECK(all_ok, "later good samples are accepted");
    CHECK(isfinite(pos) && isfinite(vel), "position and velocity are numbers");
    CHECK(fabsf(pos - 8.0f) < 0.05f, "position is back on the target");
    CHECK(fabsf(vel - TRUE_VELOCITY) < 0.05f, "velocity is back on the target");
    CHECK(isfinite(eai_ekf_variance(&ekf, 0)) && isfinite(eai_ekf_variance(&ekf, 1)),
          "variances are numbers");
}

static void test_finite_readings_still_accepted(void)
{
    printf("-- finite readings are accepted as before --\n");

    const float values[5] = { 0.0f, -0.0f, 1.5f, -1.0e6f, 1.0e6f };
    const char *names[5] = {
        "reading 0 accepted", "reading -0 accepted", "reading 1.5 accepted",
        "reading -1e6 accepted", "reading 1e6 accepted"
    };

    for (int i = 0; i < 5; i++) {
        eai_ekf_t ekf;
        eai_ekf_init(&ekf, 2, 500.0f);
        const float z[1] = { values[i] };
        const int ok = eai_ekf_update(&ekf, z, 1, H_POS, R1) == EAI_OK;
        /* P = 500 against R = 0.25: the first reading all but replaces the
         * zeroed position. */
        const float want = values[i] * (500.0f / 500.25f);
        const float tol = 1e-4f * (fabsf(values[i]) + 1.0f);
        /* A reading of 0 leaves the position at 0, so the state alone does not
         * show that it was applied: the variance falls from 500 to P R / (P + R). */
        const float want_var = 500.0f * 0.25f / 500.25f;
        CHECK(ok && fabsf(eai_ekf_state(&ekf, 0) - want) <= tol &&
              fabsf(eai_ekf_variance(&ekf, 0) - want_var) <= 1e-3f, names[i]);
    }
}

int main(void)
{
    printf("=== eAI EKF non-finite reading tests ===\n");

    test_nonfinite_reading_is_refused();
    test_one_bad_reading_of_two();
    test_filter_survives_a_dropout();
    test_finite_readings_still_accepted();

    printf("\n=== %d of %d checks failed ===\n", checks_failed, checks_run);
    return checks_failed == 0 ? 0 : 1;
}
