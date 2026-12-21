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
    CHECK(eai_ekf_const_velocity_F(scratch, 0, 0.1f) == EAI_ERR_INVALID,
          "zero dimension rejected");
    CHECK(eai_ekf_const_velocity_F(scratch, EAI_EKF_MAX_STATE + 2, 0.1f) == EAI_ERR_INVALID,
          "oversized dimension rejected");

    /* Individual NULL checks for F, Q, H, R */
    const float F[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    const float Q[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    CHECK(eai_ekf_predict(&ekf, NULL, Q) == EAI_ERR_INVALID, "NULL F alone");
    CHECK(eai_ekf_predict(&ekf, F, NULL) == EAI_ERR_INVALID, "NULL Q alone");
    CHECK(eai_ekf_update(&ekf, z, 1, NULL, R) == EAI_ERR_INVALID, "NULL H alone");
    CHECK(eai_ekf_update(&ekf, z, 1, H, NULL) == EAI_ERR_INVALID, "NULL R alone");

    /* Uninitialised filter rejected everywhere */
    eai_ekf_t uninit;
    memset(&uninit, 0, sizeof(uninit));
    CHECK(eai_ekf_predict(&uninit, F, Q) == EAI_ERR_INVALID, "uninit predict");
    CHECK(eai_ekf_update(&uninit, z, 1, H, R) == EAI_ERR_INVALID, "uninit update");
    CHECK(eai_ekf_state(&uninit, 0) == 0.0f, "uninit state reads 0");
    CHECK(eai_ekf_variance(&uninit, 0) == 0.0f, "uninit variance reads 0");

    /* Boundary read at index == n */
    CHECK(eai_ekf_state(&ekf, 2) == 0.0f, "state at index == n reads 0");
    CHECK(eai_ekf_variance(&ekf, 2) == 0.0f, "variance at index == n reads 0");

    printf("  [PASS] update validation\n");
    return 0;
}

static int test_exact_predict_closed_form(void)
{
    printf("-- exact single-step predict closed form --\n");
    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 2, 1.0f) == EAI_OK, "init");
    ekf.x[0] = 1.0f; ekf.x[1] = 2.0f;
    ekf.P[0] = 2.0f; ekf.P[1] = 0.5f;
    ekf.P[2] = 0.5f; ekf.P[3] = 4.0f;

    const float F[4] = { 1.0f, 0.5f, 0.0f, 1.0f };
    const float Q[4] = { 0.1f, 0.02f, 0.02f, 0.2f };

    CHECK(eai_ekf_predict(&ekf, F, Q) == EAI_OK, "predict");
    CHECK(fabsf(ekf.x[0] - 2.0f) < 1e-6f, "x[0] == 2.0");
    CHECK(fabsf(ekf.x[1] - 2.0f) < 1e-6f, "x[1] == 2.0");
    CHECK(fabsf(ekf.P[0] - 3.6f) < 1e-5f, "P[0,0] == 3.6");
    CHECK(fabsf(ekf.P[1] - 2.52f) < 1e-5f, "P[0,1] == 2.52");
    CHECK(fabsf(ekf.P[2] - 2.52f) < 1e-5f, "P[1,0] == 2.52");
    CHECK(fabsf(ekf.P[3] - 4.2f) < 1e-5f, "P[1,1] == 4.2");
    printf("  [PASS] exact predict closed form\n");
    return 0;
}

static int test_exact_update_closed_form(void)
{
    printf("-- exact single-step update closed form --\n");
    eai_ekf_t ekf;
    CHECK(eai_ekf_init(&ekf, 2, 1.0f) == EAI_OK, "init");
    ekf.x[0] = 1.0f; ekf.x[1] = 2.0f;
    ekf.P[0] = 4.0f; ekf.P[1] = 0.0f;
    ekf.P[2] = 0.0f; ekf.P[3] = 1.0f;

    const float H[2] = { 1.0f, 1.0f };
    const float R[1] = { 3.0f };
    const float z[1] = { 6.0f };

    CHECK(eai_ekf_update(&ekf, z, 1, H, R) == EAI_OK, "update");
    CHECK(fabsf(ekf.x[0] - 2.5f) < 1e-6f, "x[0] == 2.5");
    CHECK(fabsf(ekf.x[1] - 2.375f) < 1e-6f, "x[1] == 2.375");
    CHECK(fabsf(ekf.P[0] - 2.0f) < 1e-5f, "P[0,0] == 2.0");
    CHECK(fabsf(ekf.P[1] - (-0.5f)) < 1e-5f, "P[0,1] == -0.5");
    CHECK(fabsf(ekf.P[2] - (-0.5f)) < 1e-5f, "P[1,0] == -0.5");
    CHECK(fabsf(ekf.P[3] - 0.875f) < 1e-5f, "P[1,1] == 0.875");
    printf("  [PASS] exact update closed form\n");
    return 0;
}

static int test_pivoting_and_multidim_updates(void)
{
    printf("-- partial pivoting (m=2) and m=3 update --\n");
    eai_ekf_t ekf;

    /* Force row swap in Gauss-Jordan: S = P + R = [[0, 1], [1, 0]]. */
    CHECK(eai_ekf_init(&ekf, 2, 1.0f) == EAI_OK, "init m=2");
    const float H2[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    const float R2[4] = { -1.0f, 1.0f, 1.0f, -1.0f };
    const float z2[2] = { 2.0f, 5.0f };
    CHECK(eai_ekf_update(&ekf, z2, 2, H2, R2) == EAI_OK, "m=2 pivot update");
    CHECK(fabsf(ekf.x[0] - 5.0f) < 1e-5f, "pivot swapped x[0] == 5.0");
    CHECK(fabsf(ekf.x[1] - 2.0f) < 1e-5f, "pivot swapped x[1] == 2.0");

    /* m = 3 diagonal update against closed form. */
    CHECK(eai_ekf_init(&ekf, 3, 1.0f) == EAI_OK, "init m=3");
    ekf.P[0] = 1.0f; ekf.P[4] = 2.0f; ekf.P[8] = 3.0f;
    const float H3[9] = {
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 1.0f
    };
    const float R3[9] = {
        1.0f, 0.0f, 0.0f,
        0.0f, 2.0f, 0.0f,
        0.0f, 0.0f, 1.0f
    };
    const float z3[3] = { 2.0f, 4.0f, 8.0f };
    CHECK(eai_ekf_update(&ekf, z3, 3, H3, R3) == EAI_OK, "m=3 update");
    CHECK(fabsf(ekf.x[0] - 1.0f) < 1e-5f, "m=3 x[0] == 1.0");
    CHECK(fabsf(ekf.x[1] - 2.0f) < 1e-5f, "m=3 x[1] == 2.0");
    CHECK(fabsf(ekf.x[2] - 6.0f) < 1e-5f, "m=3 x[2] == 6.0");
    CHECK(fabsf(ekf.P[0] - 0.5f) < 1e-5f, "m=3 P[0,0] == 0.5");
    CHECK(fabsf(ekf.P[4] - 1.0f) < 1e-5f, "m=3 P[1,1] == 1.0");
    CHECK(fabsf(ekf.P[8] - 0.75f) < 1e-5f, "m=3 P[2,2] == 0.75");

    printf("  [PASS] pivoting and m=3 update\n");
    return 0;
}

static int test_max_state_reinit_and_singular_covariance(void)
{
    printf("-- max state, re-init, const_velocity_F(6), singular P preservation --\n");
    eai_ekf_t ekf;

    /* Init at EAI_EKF_MAX_STATE and verify const_velocity_F(6, dt). */
    CHECK(eai_ekf_init(&ekf, EAI_EKF_MAX_STATE, 5.0f) == EAI_OK, "init max state");
    float F6[EAI_EKF_MAX_STATE * EAI_EKF_MAX_STATE];
    const float dt = 0.25f;
    CHECK(eai_ekf_const_velocity_F(F6, EAI_EKF_MAX_STATE, dt) == EAI_OK, "build F6");
    for (uint8_t i = 0; i < EAI_EKF_MAX_STATE; i++) {
        for (uint8_t j = 0; j < EAI_EKF_MAX_STATE; j++) {
            float want = (i == j) ? 1.0f : ((i < 3 && j == i + 3) ? dt : 0.0f);
            CHECK(fabsf(F6[i * EAI_EKF_MAX_STATE + j] - want) < 1e-6f, "F6 layout");
        }
    }

    /* Re-init with smaller n clears previous entries. */
    CHECK(eai_ekf_init(&ekf, 2, 7.0f) == EAI_OK, "re-init smaller n");
    CHECK(ekf.n == 2, "n updated to 2");
    CHECK(fabsf(ekf.P[0] - 7.0f) < 1e-6f && fabsf(ekf.P[3] - 7.0f) < 1e-6f, "re-init P diag");
    CHECK(fabsf(ekf.P[4]) < 1e-6f, "old slots cleared on re-init");

    /* Refused singular update must preserve full P as well as x. */
    ekf.x[0] = 3.0f; ekf.x[1] = -2.0f;
    ekf.P[0] = 0.0f; ekf.P[1] = 0.0f;
    ekf.P[2] = 0.0f; ekf.P[3] = 4.0f;
    const float H[2] = { 1.0f, 0.0f };
    const float R[1] = { 0.0f };
    const float z[1] = { 9.0f };
    CHECK(eai_ekf_update(&ekf, z, 1, H, R) == EAI_ERR_RUNTIME, "singular refused");
    CHECK(fabsf(ekf.x[0] - 3.0f) < 1e-6f && fabsf(ekf.x[1] + 2.0f) < 1e-6f, "x unchanged");
    CHECK(fabsf(ekf.P[0]) < 1e-6f && fabsf(ekf.P[1]) < 1e-6f &&
          fabsf(ekf.P[2]) < 1e-6f && fabsf(ekf.P[3] - 4.0f) < 1e-6f,
          "full P matrix unchanged");

    printf("  [PASS] max state, re-init, F6 layout, singular P preservation\n");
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
    if (test_exact_predict_closed_form()) return 1;
    if (test_exact_update_closed_form()) return 1;
    if (test_pivoting_and_multidim_updates()) return 1;
    if (test_max_state_reinit_and_singular_covariance()) return 1;

    printf("\n=== %d/%d checks passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
