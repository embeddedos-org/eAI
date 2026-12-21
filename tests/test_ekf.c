// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_ekf.c
 * @brief Tests for the multi-state Kalman filter.
 *
 * The headline case is constant-velocity tracking: feed the filter noisy
 * *positions* only, and check it recovers *velocity*, which it never sees. That
 * is the capability the scalar filter in sensor_fusion.c cannot have — it holds
 * one float, so there is nowhere for a second state to live.
 */

#include "eai_fw/ekf.h"

#include <assert.h>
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

/* Deterministic pseudo-noise. A real RNG would make failures unreproducible,
 * and the point of these tests is that a failure can be re-run. */
static float noise(uint32_t i)
{
    const float table[8] = {
        0.42f, -0.31f, 0.18f, -0.55f, 0.27f, -0.12f, 0.61f, -0.38f
    };
    return table[i % 8u];
}

static int test_init_rejects_bad_args(void)
{
    printf("-- init argument validation --\n");
    eai_ekf_t ekf;

    CHECK(eai_ekf_init(NULL, 2, 1.0f) == EAI_ERR_INVALID, "NULL filter rejected");
    CHECK(eai_ekf_init(&ekf, 0, 1.0f) == EAI_ERR_INVALID, "zero dimension rejected");
    CHECK(eai_ekf_init(&ekf, EAI_EKF_MAX_STATE + 1, 1.0f) == EAI_ERR_INVALID,
          "oversized dimension rejected");
    CHECK(eai_ekf_init(&ekf, 2, 100.0f) == EAI_OK, "valid init accepted");
    CHECK(fabsf(eai_ekf_variance(&ekf, 0) - 100.0f) < 1e-6f, "P diagonal seeded");
    CHECK(fabsf(eai_ekf_state(&ekf, 0)) < 1e-6f, "state starts at zero");
    CHECK(fabsf(eai_ekf_state(&ekf, 9)) < 1e-6f, "out-of-range state reads 0");

    printf("  [PASS] init validation\n");
    return 0;
}

static int test_recovers_unobserved_velocity(void)
{
    printf("-- constant-velocity tracking from position alone --\n");

    /* Truth: starts at 0, moves at 2.0 units/second. dt = 0.1s. */
    const float true_velocity = 2.0f;
    const float dt = 0.1f;

    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 2, 500.0f) == EAI_OK, "init");

    float F[4];
    CHECK(eai_ekf_const_velocity_F(F, 2, dt) == EAI_OK, "build F");
    CHECK(fabsf(F[1] - dt) < 1e-6f, "F couples position to velocity");

    /* Small process noise: the model really is constant velocity. */
    const float Q[4] = { 1e-4f, 0.0f,
                         0.0f,  1e-4f };
    /* We observe position only. H picks state 0 out of the state vector. */
    const float H[2] = { 1.0f, 0.0f };
    const float R[1] = { 0.25f };   /* position sensor variance */

    for (uint32_t k = 1; k <= 200u; k++) {
        const float truth = true_velocity * dt * (float)k;
        const float z[1] = { truth + noise(k) * 0.5f };

        CHECK(eai_ekf_predict(&ekf, F, Q) == EAI_OK, "predict");
        CHECK(eai_ekf_update(&ekf, z, 1, H, R) == EAI_OK, "update");
    }

    const float est_pos = eai_ekf_state(&ekf, 0);
    const float est_vel = eai_ekf_state(&ekf, 1);
    const float true_pos = true_velocity * dt * 200.0f;

    printf("     true pos %.3f  est %.3f   |   true vel %.3f  est %.3f\n",
           (double)true_pos, (double)est_pos,
           (double)true_velocity, (double)est_vel);

    CHECK(fabsf(est_pos - true_pos) < 0.5f, "position tracked");

    /* The whole point: velocity was never measured. */
    CHECK(fabsf(est_vel - true_velocity) < 0.2f, "velocity recovered from position");

    /* Uncertainty must shrink as evidence accumulates. */
    CHECK(eai_ekf_variance(&ekf, 0) < 500.0f, "position variance fell");
    CHECK(eai_ekf_variance(&ekf, 1) < 500.0f, "velocity variance fell");

    printf("  [PASS] velocity recovered without ever being measured\n");
    return 0;
}

static int test_covariance_stays_symmetric(void)
{
    printf("-- covariance symmetry over a long run --\n");

    /* This is what the Joseph form buys. The short update form drifts
     * asymmetric over thousands of iterations and the filter then diverges
     * with nothing reporting an error. */
    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 4, 10.0f) == EAI_OK, "init 4-state");

    float F[16];
    CHECK(eai_ekf_const_velocity_F(F, 4, 0.05f) == EAI_OK, "build F");

    float Q[16] = { 0 };
    for (int i = 0; i < 4; i++) Q[i * 4 + i] = 1e-3f;

    /* Observe both positions. */
    const float H[8] = { 1.0f, 0.0f, 0.0f, 0.0f,
                         0.0f, 1.0f, 0.0f, 0.0f };
    const float R[4] = { 0.1f, 0.0f,
                         0.0f, 0.1f };

    for (uint32_t k = 1; k <= 5000u; k++) {
        const float z[2] = { 0.05f * (float)k + noise(k) * 0.2f,
                             0.02f * (float)k + noise(k + 3u) * 0.2f };
        CHECK(eai_ekf_predict(&ekf, F, Q) == EAI_OK, "predict");
        CHECK(eai_ekf_update(&ekf, z, 2, H, R) == EAI_OK, "update");
    }

    float worst = 0.0f;
    for (uint8_t i = 0; i < 4; i++) {
        for (uint8_t j = 0; j < 4; j++) {
            const float a = ekf.P[i * 4 + j];
            const float b = ekf.P[j * 4 + i];
            const float d = fabsf(a - b);
            if (d > worst) worst = d;
        }
    }
    printf("     worst |P[i][j] - P[j][i]| after 5000 updates: %.3e\n", (double)worst);
    CHECK(worst < 1e-6f, "P remained symmetric");

    for (uint8_t i = 0; i < 4; i++) {
        CHECK(eai_ekf_variance(&ekf, i) > 0.0f, "variance stayed positive");
        CHECK(isfinite(eai_ekf_variance(&ekf, i)), "variance stayed finite");
    }

    printf("  [PASS] covariance symmetric and positive after 5000 updates\n");
    return 0;
}

static int test_singular_innovation_is_refused(void)
{
    printf("-- singular innovation covariance --\n");

    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 2, 0.0f) == EAI_OK, "init with zero P");

    /* P is zero and R is zero, so S = H P Hᵀ + R is zero: the gain is
     * undefined. The filter must refuse rather than divide by zero. */
    const float H[2] = { 1.0f, 0.0f };
    const float R[1] = { 0.0f };
    const float z[1] = { 5.0f };

    CHECK(eai_ekf_update(&ekf, z, 1, H, R) == EAI_ERR_RUNTIME, "singular S refused");
    CHECK(fabsf(eai_ekf_state(&ekf, 0)) < 1e-6f, "state left untouched");

    printf("  [PASS] singular update refused without corrupting the estimate\n");
    return 0;
}

static int test_update_argument_validation(void)
{
    printf("-- update argument validation --\n");

    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 2, 1.0f) == EAI_OK, "init");

    const float H[2] = { 1.0f, 0.0f };
    const float R[1] = { 1.0f };
    const float z[1] = { 1.0f };

    CHECK(eai_ekf_update(NULL, z, 1, H, R) == EAI_ERR_INVALID, "NULL filter");
    CHECK(eai_ekf_update(&ekf, NULL, 1, H, R) == EAI_ERR_INVALID, "NULL z");
    CHECK(eai_ekf_update(&ekf, z, 0, H, R) == EAI_ERR_INVALID, "zero m");
    CHECK(eai_ekf_update(&ekf, z, EAI_EKF_MAX_MEAS + 1, H, R) == EAI_ERR_INVALID,
          "oversized m");
    CHECK(eai_ekf_predict(&ekf, NULL, NULL) == EAI_ERR_INVALID, "NULL F/Q");
    float scratch[EAI_EKF_MAX_STATE * EAI_EKF_MAX_STATE];
    CHECK(eai_ekf_const_velocity_F(NULL, 2, 0.1f) == EAI_ERR_INVALID, "NULL F out");
    CHECK(eai_ekf_const_velocity_F(scratch, 3, 0.1f) == EAI_ERR_INVALID,
          "odd dimension rejected — constant velocity needs paired pos/vel states");

    printf("  [PASS] update validation\n");
    return 0;
}

static int test_uninitialised_and_null_args(void)
{
    printf("-- uninitialised filter and per-argument NULL checks --\n");

    eai_ekf_t raw;
    memset(&raw, 0, sizeof(raw));
    raw.n = 2;
    raw.x[0] = 7.0f;
    raw.P[0] = 3.0f;

    float F[4];
    CHECK(eai_ekf_const_velocity_F(F, 2, 0.1f) == EAI_OK, "build F");
    const float Q[4] = { 0.0f };
    const float H[2] = { 1.0f, 0.0f };
    const float R[1] = { 1.0f };
    const float z[1] = { 1.0f };

    CHECK(eai_ekf_predict(&raw, F, Q) == EAI_ERR_INVALID, "predict on uninitialised filter refused");
    CHECK(eai_ekf_update(&raw, z, 1, H, R) == EAI_ERR_INVALID, "update on uninitialised filter refused");
    CHECK(eai_ekf_state(&raw, 0) == 0.0f, "uninitialised state reads 0");
    CHECK(eai_ekf_variance(&raw, 0) == 0.0f, "uninitialised variance reads 0");
    CHECK(raw.x[0] == 7.0f && raw.P[0] == 3.0f, "refused calls left the struct alone");
    CHECK(eai_ekf_state(NULL, 0) == 0.0f && eai_ekf_variance(NULL, 0) == 0.0f,
          "NULL filter reads 0");

    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 2, 1.0f) == EAI_OK, "init");
    CHECK(eai_ekf_predict(NULL, F, Q) == EAI_ERR_INVALID, "predict NULL filter");
    CHECK(eai_ekf_predict(&ekf, NULL, Q) == EAI_ERR_INVALID, "predict NULL F alone");
    CHECK(eai_ekf_predict(&ekf, F, NULL) == EAI_ERR_INVALID, "predict NULL Q alone");
    CHECK(eai_ekf_update(&ekf, z, 1, NULL, R) == EAI_ERR_INVALID, "update NULL H");
    CHECK(eai_ekf_update(&ekf, z, 1, H, NULL) == EAI_ERR_INVALID, "update NULL R");
    CHECK(eai_ekf_update(&ekf, z, EAI_EKF_MAX_MEAS, H, NULL) == EAI_ERR_INVALID,
          "max m with NULL R still refused");
    /* Put values in the unused slots just past n so a bound of `i > n` would show. */
    ekf.x[2] = 5.0f;
    ekf.P[2 * 2 + 2] = 5.0f;
    CHECK(eai_ekf_state(&ekf, 2) == 0.0f, "state index == n reads 0");
    CHECK(eai_ekf_variance(&ekf, 2) == 0.0f, "variance index == n reads 0");

    printf("  [PASS] uninitialised and NULL arguments refused\n");
    return 0;
}

static int test_init_bounds_and_reinit(void)
{
    printf("-- init at max dimension, re-init resets --\n");

    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, EAI_EKF_MAX_STATE, 2.5f) == EAI_OK, "max dimension accepted");
    for (uint8_t i = 0; i < EAI_EKF_MAX_STATE; i++) {
        for (uint8_t j = 0; j < EAI_EKF_MAX_STATE; j++) {
            const float want = (i == j) ? 2.5f : 0.0f;
            CHECK(ekf.P[i * EAI_EKF_MAX_STATE + j] == want, "P = initial_variance * I");
        }
    }
    CHECK(eai_ekf_variance(&ekf, EAI_EKF_MAX_STATE - 1) == 2.5f, "last variance readable");

    /* Move the state, then re-init with a smaller n: everything starts over and
     * P uses the new row stride. */
    const float H[EAI_EKF_MAX_STATE] = { 1.0f };
    const float R[1] = { 1.0f };
    const float z[1] = { 10.0f };
    CHECK(eai_ekf_update(&ekf, z, 1, H, R) == EAI_OK, "update");
    CHECK(eai_ekf_state(&ekf, 0) != 0.0f, "state moved");
    CHECK(eai_ekf_init(&ekf, 3, 4.0f) == EAI_OK, "re-init");
    CHECK(ekf.n == 3 && eai_ekf_state(&ekf, 0) == 0.0f, "state reset");
    CHECK(eai_ekf_variance(&ekf, 1) == 4.0f && eai_ekf_variance(&ekf, 2) == 4.0f,
          "variance read with the new stride");
    CHECK(ekf.P[1] == 0.0f && ekf.P[3] == 0.0f, "off-diagonal zero after re-init");

    printf("  [PASS] init bounds and re-init\n");
    return 0;
}

static int test_scalar_update_exact(void)
{
    printf("-- one scalar update against the closed form --\n");

    /* P = 4, R = 1, z = 2, x = 0:  K = 4/5,  x = 1.6,  P = (1-K)^2*4 + K^2*1 = 0.8 */
    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 1, 4.0f) == EAI_OK, "init n=1");
    const float H[1] = { 1.0f };
    const float R[1] = { 1.0f };
    const float z[1] = { 2.0f };
    CHECK(eai_ekf_update(&ekf, z, 1, H, R) == EAI_OK, "update");
    CHECK(fabsf(eai_ekf_state(&ekf, 0) - 1.6f) < 1e-6f, "x = K z");
    CHECK(fabsf(eai_ekf_variance(&ekf, 0) - 0.8f) < 1e-6f, "P = (1-K)P");

    /* A second identical measurement: P = 0.8, K = 0.8/1.8, x = 1.6 + K*0.4. */
    CHECK(eai_ekf_update(&ekf, z, 1, H, R) == EAI_OK, "update 2");
    const float k2 = 0.8f / 1.8f;
    CHECK(fabsf(eai_ekf_state(&ekf, 0) - (1.6f + k2 * 0.4f)) < 1e-5f, "second x");
    CHECK(fabsf(eai_ekf_variance(&ekf, 0) - (1.0f - k2) * 0.8f) < 1e-5f, "second P");

    printf("  [PASS] scalar update exact\n");
    return 0;
}

static int test_predict_exact(void)
{
    printf("-- predict against hand-computed F P F^T + Q --\n");

    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 2, 1.0f) == EAI_OK, "init");
    ekf.x[0] = 1.0f;
    ekf.x[1] = 2.0f;

    float F[4];
    CHECK(eai_ekf_const_velocity_F(F, 2, 0.5f) == EAI_OK, "build F");
    const float Q[4] = { 0.1f, 0.0f,
                         0.0f, 0.2f };
    CHECK(eai_ekf_predict(&ekf, F, Q) == EAI_OK, "predict");

    /* x = [1 + 0.5*2, 2] = [2, 2].
     * F P F^T with P = I, F = [[1, .5], [0, 1]]: [[1.25, .5], [.5, 1]]; plus Q. */
    CHECK(fabsf(eai_ekf_state(&ekf, 0) - 2.0f) < 1e-6f, "position advanced by v*dt");
    CHECK(fabsf(eai_ekf_state(&ekf, 1) - 2.0f) < 1e-6f, "velocity unchanged");
    CHECK(fabsf(ekf.P[0] - 1.35f) < 1e-6f, "P00");
    CHECK(fabsf(ekf.P[1] - 0.5f)  < 1e-6f, "P01");
    CHECK(fabsf(ekf.P[2] - 0.5f)  < 1e-6f, "P10");
    CHECK(fabsf(ekf.P[3] - 1.2f)  < 1e-6f, "P11");

    printf("  [PASS] predict exact\n");
    return 0;
}

static int test_two_measurement_update_with_pivot(void)
{
    printf("-- 2-measurement update needing a pivot swap --\n");

    /* P = I, x = 0, H = [[1, 0], [2, 1]], R = 0.5 I.
     * S = H H^T + R = [[1.5, 2], [2, 5.5]]. |S10| > |S00|, so the inverse must
     * pivot. The expected values below use the 2x2 closed form, independent of
     * the library's Gauss-Jordan. */
    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 2, 1.0f) == EAI_OK, "init");
    const float H[4] = { 1.0f, 0.0f,
                         2.0f, 1.0f };
    const float R[4] = { 0.5f, 0.0f,
                         0.0f, 0.5f };
    const float z[2] = { 1.0f, 3.0f };
    CHECK(eai_ekf_update(&ekf, z, 2, H, R) == EAI_OK, "update m=2");

    const double s00 = 1.5, s01 = 2.0, s11 = 5.5;
    const double det = s00 * s11 - s01 * s01;
    const double i00 = s11 / det, i01 = -s01 / det, i11 = s00 / det;
    /* K = H^T S^-1 (P = I). */
    const double k00 = 1.0 * i00 + 2.0 * i01, k01 = 1.0 * i01 + 2.0 * i11;
    const double k10 = 0.0 * i00 + 1.0 * i01, k11 = 0.0 * i01 + 1.0 * i11;
    const double x0 = k00 * 1.0 + k01 * 3.0;
    const double x1 = k10 * 1.0 + k11 * 3.0;
    /* P = (I - K H) for an optimal gain with P = I. */
    const double p00 = 1.0 - (k00 * 1.0 + k01 * 2.0);
    const double p01 = 0.0 - (k00 * 0.0 + k01 * 1.0);
    const double p11 = 1.0 - (k10 * 0.0 + k11 * 1.0);

    CHECK(fabs(eai_ekf_state(&ekf, 0) - x0) < 1e-5, "x0 matches closed form");
    CHECK(fabs(eai_ekf_state(&ekf, 1) - x1) < 1e-5, "x1 matches closed form");
    CHECK(fabs(ekf.P[0] - p00) < 1e-5, "P00 matches closed form");
    CHECK(fabs(ekf.P[1] - p01) < 1e-5 && fabs(ekf.P[2] - p01) < 1e-5,
          "P01 = P10 matches closed form");
    CHECK(fabs(ekf.P[3] - p11) < 1e-5, "P11 matches closed form");

    printf("  [PASS] m=2 update with pivoting\n");
    return 0;
}

static int test_three_axis_update(void)
{
    printf("-- 3-measurement update (EAI_EKF_MAX_MEAS) --\n");

    /* P = diag(4, 9, 16) via predict(F = I, Q = diag) from a zero covariance. */
    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 3, 0.0f) == EAI_OK, "init n=3");
    const float I3[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
    const float Q[9]  = { 4, 0, 0, 0, 9, 0, 0, 0, 16 };
    CHECK(eai_ekf_predict(&ekf, I3, Q) == EAI_OK, "predict adds Q");
    CHECK(eai_ekf_variance(&ekf, 2) == 16.0f, "P = Q");

    const float z[3] = { 1.0f, 2.0f, 3.0f };
    CHECK(eai_ekf_update(&ekf, z, EAI_EKF_MAX_MEAS, I3, I3) == EAI_OK, "update m=3");
    const float p[3] = { 4.0f, 9.0f, 16.0f };
    for (uint8_t i = 0; i < 3; i++) {
        const float k = p[i] / (p[i] + 1.0f);
        CHECK(fabsf(eai_ekf_state(&ekf, i) - k * z[i]) < 1e-5f, "x_i = P/(P+R) z_i");
        CHECK(fabsf(eai_ekf_variance(&ekf, i) - (1.0f - k) * p[i]) < 1e-5f, "P_i = (1-K) P");
    }

    printf("  [PASS] m=3 update\n");
    return 0;
}

static int test_refused_update_leaves_covariance(void)
{
    printf("-- refused update leaves state and covariance --\n");

    /* P is non-zero but H observes nothing and R = 0, so S = 0. */
    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 2, 3.0f) == EAI_OK, "init");
    ekf.x[0] = 1.0f;
    const float H[2] = { 0.0f, 0.0f };
    const float R[1] = { 0.0f };
    const float z[1] = { 9.0f };
    eai_ekf_t before = ekf;
    CHECK(eai_ekf_update(&ekf, z, 1, H, R) == EAI_ERR_RUNTIME, "singular S refused");
    /* Field by field: struct padding is not guaranteed to be copied. */
    CHECK(memcmp(before.x, ekf.x, sizeof(ekf.x)) == 0, "state unchanged after refusal");
    CHECK(memcmp(before.P, ekf.P, sizeof(ekf.P)) == 0, "covariance unchanged after refusal");

    printf("  [PASS] refused update is side-effect free\n");
    return 0;
}

static int test_const_velocity_F_layout(void)
{
    printf("-- constant-velocity F for 3-D (n = 6) --\n");

    float F[EAI_EKF_MAX_STATE * EAI_EKF_MAX_STATE];
    memset(F, 0x7F, sizeof(F));
    CHECK(eai_ekf_const_velocity_F(F, 6, 0.25f) == EAI_OK, "n=6 accepted");
    for (uint8_t i = 0; i < 6; i++) {
        for (uint8_t j = 0; j < 6; j++) {
            float want = (i == j) ? 1.0f : 0.0f;
            if (i < 3 && j == i + 3) want = 0.25f;
            CHECK(F[i * 6 + j] == want, "F = [[I, dt I], [0, I]]");
        }
    }
    CHECK(eai_ekf_const_velocity_F(F, 0, 0.1f) == EAI_ERR_INVALID, "n=0 rejected");
    CHECK(eai_ekf_const_velocity_F(F, EAI_EKF_MAX_STATE + 2, 0.1f) == EAI_ERR_INVALID,
          "n above max rejected");

    printf("  [PASS] F layout\n");
    return 0;
}

int main(void)
{
    printf("=== eAI EKF Tests ===\n");

    if (test_init_rejects_bad_args()) return 1;
    if (test_recovers_unobserved_velocity()) return 1;
    if (test_covariance_stays_symmetric()) return 1;
    if (test_singular_innovation_is_refused()) return 1;
    if (test_update_argument_validation()) return 1;
    if (test_uninitialised_and_null_args()) return 1;
    if (test_init_bounds_and_reinit()) return 1;
    if (test_scalar_update_exact()) return 1;
    if (test_predict_exact()) return 1;
    if (test_two_measurement_update_with_pivot()) return 1;
    if (test_three_axis_update()) return 1;
    if (test_refused_update_leaves_covariance()) return 1;
    if (test_const_velocity_F_layout()) return 1;

    printf("\n=== %d/%d checks passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
