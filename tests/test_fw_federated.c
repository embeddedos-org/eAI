// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_fw_federated.c
 * @brief Tests for federated learning coordination (framework/src/federated.c).
 *
 * Covers init defaults and custom config, participant registration, round
 * start/submit/complete, sample-weighted aggregation, the differential
 * privacy budget and the training-complete conditions.
 *
 * Deliberately not pinned here, because open PRs change them: rejoining after
 * removal, reusing a removed participant's slot, sample totals past
 * UINT32_MAX, max_rounds enforcement in start_round, and validation of
 * config / loss / sample values. Every case below holds before and after
 * those changes.
 */

#include "eai_fw/federated.h"
#include "eai/runtime_contract.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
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

#define NEAR(a, b) (fabsf((a) - (b)) < 1e-5f)

static eai_fw_federated_t g_fed;

static int test_init(void)
{
    printf("-- init --\n");

    CHECK(eai_fw_fed_init(NULL, EAI_FED_COORDINATOR, NULL) == EAI_ERR_INVALID,
          "NULL fed rejected");

    memset(&g_fed, 0xAB, sizeof(g_fed));
    CHECK(eai_fw_fed_init(&g_fed, EAI_FED_COORDINATOR, NULL) == EAI_OK, "default init");
    CHECK(g_fed.role == EAI_FED_COORDINATOR, "role stored");
    CHECK(g_fed.state == EAI_FED_IDLE, "state IDLE");
    CHECK(g_fed.participant_count == 0 && g_fed.current_round == 0, "state cleared");
    CHECK(g_fed.config.min_participants == 2, "default min_participants");
    CHECK(g_fed.config.max_rounds == 100, "default max_rounds");
    CHECK(g_fed.config.local_epochs == 5, "default local_epochs");
    CHECK(NEAR(g_fed.config.learning_rate, 0.001f), "default learning rate");
    CHECK(NEAR(g_fed.config.target_loss, 0.01f), "default target loss");
    CHECK(!g_fed.config.privacy.enabled, "privacy off by default");
    CHECK(NEAR(g_fed.privacy_budget, 10.0f), "budget = 10 * default epsilon");
    CHECK(NEAR(g_fed.global_loss, 1.0f), "global loss starts at 1.0");
    CHECK(g_fed.runtime == NULL, "no runtime attached");

    eai_fed_config_t cfg = {
        .learning_rate = 0.05f, .local_epochs = 3, .min_participants = 3,
        .max_rounds = 7, .target_loss = 0.2f,
        .privacy = { .epsilon = 0.5f, .delta = 1e-6f, .enabled = true },
    };
    CHECK(eai_fw_fed_init(&g_fed, EAI_FED_PARTICIPANT, &cfg) == EAI_OK, "custom init");
    CHECK(g_fed.role == EAI_FED_PARTICIPANT, "participant role stored");
    CHECK(g_fed.config.min_participants == 3 && g_fed.config.max_rounds == 7,
          "custom config copied");
    CHECK(g_fed.config.privacy.enabled, "custom privacy copied");
    CHECK(NEAR(g_fed.privacy_budget, 5.0f), "budget = 10 * custom epsilon");

    static eai_runtime_t rt;
    CHECK(eai_fw_fed_set_runtime(NULL, &rt) == EAI_ERR_INVALID, "set_runtime NULL fed");
    CHECK(eai_fw_fed_set_runtime(&g_fed, NULL) == EAI_ERR_INVALID, "set_runtime NULL rt");
    CHECK(eai_fw_fed_set_runtime(&g_fed, &rt) == EAI_OK && g_fed.runtime == &rt,
          "runtime attached");

    printf("  [PASS] init\n");
    return 0;
}

static int test_participants(void)
{
    printf("-- participants --\n");
    char id[EAI_FED_DEVICE_ID_MAX];

    eai_fw_fed_init(&g_fed, EAI_FED_COORDINATOR, NULL);

    CHECK(eai_fw_fed_add_participant(NULL, "a") == EAI_ERR_INVALID, "add NULL fed");
    CHECK(eai_fw_fed_add_participant(&g_fed, NULL) == EAI_ERR_INVALID, "add NULL id");
    CHECK(eai_fw_fed_add_participant(&g_fed, "dev-a") == EAI_OK, "add dev-a");
    CHECK(eai_fw_fed_add_participant(&g_fed, "dev-b") == EAI_OK, "add dev-b");
    CHECK(eai_fw_fed_add_participant(&g_fed, "dev-a") == EAI_ERR_INVALID,
          "active duplicate rejected");
    CHECK(g_fed.participant_count == 2, "duplicate not added");
    CHECK(strcmp(g_fed.participants[1].device_id, "dev-b") == 0 &&
              g_fed.participants[1].active,
          "participant stored active");

    CHECK(eai_fw_fed_remove_participant(NULL, "dev-a") == EAI_ERR_INVALID, "remove NULL fed");
    CHECK(eai_fw_fed_remove_participant(&g_fed, NULL) == EAI_ERR_INVALID, "remove NULL id");
    CHECK(eai_fw_fed_remove_participant(&g_fed, "dev-x") == EAI_ERR_NOT_FOUND,
          "remove unknown id");
    CHECK(eai_fw_fed_remove_participant(&g_fed, "dev-a") == EAI_OK, "remove dev-a");
    CHECK(!g_fed.participants[0].active, "removed participant inactive");
    CHECK(g_fed.participants[1].active, "other participant untouched");

    /* Fill the table with active participants. */
    eai_fw_fed_init(&g_fed, EAI_FED_COORDINATOR, NULL);
    for (int i = 0; i < EAI_FED_MAX_PARTICIPANTS; i++) {
        snprintf(id, sizeof(id), "dev-%02d", i);
        CHECK(eai_fw_fed_add_participant(&g_fed, id) == EAI_OK, "add below limit");
    }
    CHECK(g_fed.participant_count == EAI_FED_MAX_PARTICIPANTS, "table full");
    CHECK(eai_fw_fed_add_participant(&g_fed, "dev-extra") == EAI_ERR_NOMEM,
          "add past limit rejected");
    CHECK(g_fed.participant_count == EAI_FED_MAX_PARTICIPANTS, "count unchanged");

    printf("  [PASS] participants\n");
    return 0;
}

static int test_round_lifecycle(void)
{
    printf("-- round lifecycle --\n");

    eai_fw_fed_init(&g_fed, EAI_FED_COORDINATOR, NULL);
    CHECK(eai_fw_fed_start_round(NULL) == EAI_ERR_INVALID, "start NULL fed");

    eai_fw_fed_add_participant(&g_fed, "dev-a");
    CHECK(eai_fw_fed_start_round(&g_fed) == EAI_ERR_INVALID,
          "one participant below min_participants");
    CHECK(g_fed.current_round == 0, "refused start does not advance the round");

    eai_fw_fed_add_participant(&g_fed, "dev-b");
    eai_fw_fed_add_participant(&g_fed, "dev-c");
    eai_fw_fed_remove_participant(&g_fed, "dev-b");
    eai_fw_fed_remove_participant(&g_fed, "dev-c");
    CHECK(eai_fw_fed_start_round(&g_fed) == EAI_ERR_INVALID,
          "removed participants do not count toward min_participants");

    eai_fw_fed_add_participant(&g_fed, "dev-d");
    CHECK(eai_fw_fed_start_round(&g_fed) == EAI_OK, "two active participants start");
    CHECK(g_fed.current_round == 1, "round advanced to 1");
    CHECK(g_fed.state == EAI_FED_TRAINING, "state TRAINING");
    CHECK(g_fed.participants[0].round_number == 1 && g_fed.participants[3].round_number == 1,
          "active participants stamped with round");
    CHECK(g_fed.participants[1].round_number == 0, "removed participant not stamped");
    CHECK(!eai_fw_fed_round_complete(&g_fed), "round not complete before submissions");

    CHECK(eai_fw_fed_submit_update(NULL, "dev-a", 0.5f, 10) == EAI_ERR_INVALID,
          "submit NULL fed");
    CHECK(eai_fw_fed_submit_update(&g_fed, NULL, 0.5f, 10) == EAI_ERR_INVALID,
          "submit NULL id");
    CHECK(eai_fw_fed_submit_update(&g_fed, "dev-x", 0.5f, 10) == EAI_ERR_NOT_FOUND,
          "submit unknown id");
    CHECK(eai_fw_fed_submit_update(&g_fed, "dev-b", 0.5f, 10) == EAI_ERR_NOT_FOUND,
          "submit from removed participant refused");

    CHECK(eai_fw_fed_submit_update(&g_fed, "dev-a", 0.5f, 100) == EAI_OK, "dev-a submits");
    CHECK(!eai_fw_fed_round_complete(&g_fed), "round incomplete with one of two");
    CHECK(eai_fw_fed_submit_update(&g_fed, "dev-d", 2.0f, 300) == EAI_OK, "dev-d submits");
    CHECK(eai_fw_fed_round_complete(&g_fed), "round complete when all active submitted");
    CHECK(!eai_fw_fed_round_complete(NULL), "NULL round not complete");

    /* Sample-weighted mean: (0.5*100 + 2.0*300) / 400 = 1.625. */
    CHECK(eai_fw_fed_aggregate(&g_fed) == EAI_OK, "aggregate");
    CHECK(NEAR(g_fed.global_loss, 1.625f), "global loss is the sample-weighted mean");
    CHECK(g_fed.state == EAI_FED_COMPLETE, "state COMPLETE");
    CHECK(NEAR(g_fed.cumulative_epsilon, 0.0f), "no epsilon spent with privacy off");

    /* Next round clears submissions. */
    CHECK(eai_fw_fed_start_round(&g_fed) == EAI_OK, "round 2 starts");
    CHECK(g_fed.current_round == 2, "round advanced to 2");
    CHECK(!g_fed.participants[0].submitted && !g_fed.participants[3].submitted,
          "submissions cleared for the new round");
    CHECK(!eai_fw_fed_round_complete(&g_fed), "round 2 not complete yet");

    /* A later submission from the same device replaces the earlier one. */
    eai_fw_fed_submit_update(&g_fed, "dev-a", 9.0f, 100);
    eai_fw_fed_submit_update(&g_fed, "dev-a", 1.0f, 100);
    eai_fw_fed_submit_update(&g_fed, "dev-d", 3.0f, 100);
    CHECK(eai_fw_fed_aggregate(&g_fed) == EAI_OK, "round 2 aggregate");
    CHECK(NEAR(g_fed.global_loss, 2.0f), "resubmission replaced, not added");

    printf("  [PASS] round lifecycle\n");
    return 0;
}

static int test_aggregate_errors(void)
{
    printf("-- aggregate errors --\n");

    CHECK(eai_fw_fed_aggregate(NULL) == EAI_ERR_INVALID, "aggregate NULL fed");

    eai_fw_fed_init(&g_fed, EAI_FED_COORDINATOR, NULL);
    CHECK(eai_fw_fed_aggregate(&g_fed) == EAI_ERR_INVALID, "no participants");
    CHECK(g_fed.state == EAI_FED_ERROR, "state ERROR after failed aggregate");
    CHECK(NEAR(g_fed.global_loss, 1.0f), "global loss unchanged on failure");

    eai_fw_fed_add_participant(&g_fed, "dev-a");
    eai_fw_fed_add_participant(&g_fed, "dev-b");
    eai_fw_fed_start_round(&g_fed);
    CHECK(eai_fw_fed_aggregate(&g_fed) == EAI_ERR_INVALID, "no submissions");
    CHECK(g_fed.state == EAI_FED_ERROR, "state ERROR with no submissions");

    /* A partial round aggregates only what was submitted. */
    eai_fw_fed_submit_update(&g_fed, "dev-b", 0.25f, 40);
    CHECK(eai_fw_fed_aggregate(&g_fed) == EAI_OK, "partial round aggregates");
    CHECK(NEAR(g_fed.global_loss, 0.25f), "only submitted update averaged");

    printf("  [PASS] aggregate errors\n");
    return 0;
}

static int test_privacy(void)
{
    printf("-- differential privacy --\n");
    float w[16];
    float orig[16];

    eai_fw_fed_init(&g_fed, EAI_FED_COORDINATOR, NULL);
    for (int i = 0; i < 16; i++) w[i] = orig[i] = 0.5f + (float)i;

    CHECK(eai_fw_fed_apply_privacy(NULL, w, 16) == EAI_ERR_INVALID, "NULL fed");
    CHECK(eai_fw_fed_apply_privacy(&g_fed, NULL, 16) == EAI_ERR_INVALID, "NULL weights");
    CHECK(eai_fw_fed_apply_privacy(&g_fed, w, 0) == EAI_ERR_INVALID, "zero count");
    CHECK(eai_fw_fed_apply_privacy(&g_fed, w, -1) == EAI_ERR_INVALID, "negative count");
    CHECK(eai_fw_fed_apply_privacy(&g_fed, w, 16) == EAI_OK, "privacy off is a no-op");
    CHECK(memcmp(w, orig, sizeof(w)) == 0, "weights untouched with privacy off");

    eai_fed_config_t cfg = {
        .learning_rate = 0.001f, .local_epochs = 1, .min_participants = 1,
        .max_rounds = 100, .target_loss = 0.0f,
        .privacy = { .epsilon = 2.0f, .delta = 1e-5f, .enabled = true },
    };
    eai_fw_fed_init(&g_fed, EAI_FED_COORDINATOR, &cfg);
    CHECK(NEAR(g_fed.privacy_budget, 20.0f), "budget 10 * epsilon");

    /* rand() is seeded so the run is reproducible on one platform. The checks
     * hold for any rand() sequence: the Box-Muller sample is bounded by
     * sqrt(-2 ln(1/10001)) < 4.3 and is never exactly zero. */
    srand(12345u);
    CHECK(eai_fw_fed_apply_privacy(&g_fed, w, 16) == EAI_OK, "noise applied");
    for (int i = 0; i < 16; i++) {
        float d = fabsf(w[i] - orig[i]);
        CHECK(d > 0.0f, "every weight perturbed");
        CHECK(d <= 4.3f / cfg.privacy.epsilon, "noise bounded by 4.3 / epsilon");
    }

    /* Each aggregated round spends epsilon until the budget (10 rounds) is gone. */
    eai_fw_fed_add_participant(&g_fed, "dev-a");
    for (int r = 0; r < 10; r++) {
        CHECK(!eai_fw_fed_training_complete(&g_fed), "budget not yet exhausted");
        CHECK(eai_fw_fed_apply_privacy(&g_fed, w, 16) == EAI_OK, "noise within budget");
        CHECK(eai_fw_fed_start_round(&g_fed) == EAI_OK, "round starts");
        CHECK(eai_fw_fed_submit_update(&g_fed, "dev-a", 0.5f, 10) == EAI_OK, "submit");
        CHECK(eai_fw_fed_aggregate(&g_fed) == EAI_OK, "aggregate");
        CHECK(NEAR(g_fed.cumulative_epsilon, 2.0f * (float)(r + 1)), "epsilon accumulates");
    }
    memcpy(orig, w, sizeof(w));
    CHECK(eai_fw_fed_apply_privacy(&g_fed, w, 16) == EAI_ERR_RESOURCE_BUDGET,
          "budget exhausted refuses noise");
    CHECK(memcmp(w, orig, sizeof(w)) == 0, "weights untouched when refused");
    CHECK(eai_fw_fed_training_complete(&g_fed), "exhausted budget completes training");

    printf("  [PASS] differential privacy\n");
    return 0;
}

static int test_training_complete(void)
{
    printf("-- training complete --\n");

    CHECK(!eai_fw_fed_training_complete(NULL), "NULL not complete");

    eai_fed_config_t cfg = {
        .learning_rate = 0.001f, .local_epochs = 1, .min_participants = 1,
        .max_rounds = 2, .target_loss = 0.1f,
        .privacy = { .epsilon = 1.0f, .delta = 1e-5f, .enabled = false },
    };

    /* max_rounds reached. */
    eai_fw_fed_init(&g_fed, EAI_FED_COORDINATOR, &cfg);
    eai_fw_fed_add_participant(&g_fed, "dev-a");
    CHECK(!eai_fw_fed_training_complete(&g_fed), "fresh run not complete");
    eai_fw_fed_start_round(&g_fed);
    eai_fw_fed_submit_update(&g_fed, "dev-a", 0.5f, 10);
    eai_fw_fed_aggregate(&g_fed);
    CHECK(!eai_fw_fed_training_complete(&g_fed), "round 1 of 2 not complete");
    eai_fw_fed_start_round(&g_fed);
    CHECK(eai_fw_fed_training_complete(&g_fed), "round 2 of 2 complete");

    /* target_loss reached (inclusive). */
    cfg.max_rounds = 100;
    eai_fw_fed_init(&g_fed, EAI_FED_COORDINATOR, &cfg);
    eai_fw_fed_add_participant(&g_fed, "dev-a");
    eai_fw_fed_start_round(&g_fed);
    eai_fw_fed_submit_update(&g_fed, "dev-a", 0.1f, 10);
    eai_fw_fed_aggregate(&g_fed);
    CHECK(eai_fw_fed_training_complete(&g_fed), "loss equal to target completes");

    eai_fw_fed_start_round(&g_fed);
    eai_fw_fed_submit_update(&g_fed, "dev-a", 0.2f, 10);
    eai_fw_fed_aggregate(&g_fed);
    CHECK(!eai_fw_fed_training_complete(&g_fed), "loss above target not complete");

    eai_fw_fed_report(NULL);
    eai_fw_fed_report(&g_fed);

    printf("  [PASS] training complete\n");
    return 0;
}

int main(void)
{
    printf("=== eAI Framework Federated Learning Tests ===\n\n");

    if (test_init()) return 1;
    if (test_participants()) return 1;
    if (test_round_lifecycle()) return 1;
    if (test_aggregate_errors()) return 1;
    if (test_privacy()) return 1;
    if (test_training_complete()) return 1;

    printf("\n=== %d/%d checks passed ===\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
