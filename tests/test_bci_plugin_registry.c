// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "eai/common.h"
#include "eai/log.h"
#include "eai_bci/eai_bci.h"
#include "eai_bci/plugin.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

static eai_bci_plugin_t make_plugin(const char *name, const char *version)
{
    eai_bci_plugin_t p;
    memset(&p, 0, sizeof(p));
    snprintf(p.name, sizeof(p.name), "%s", name);
    p.version = version;
    return p;
}

/* ---- Functionality ---- */

static void test_init_register_find(void)
{
    TEST(init_register_find);
    eai_bci_plugin_registry_t reg;
    memset(&reg, 0xA5, sizeof(reg)); /* init must clear garbage */
    if (eai_bci_plugin_registry_init(&reg) != EAI_OK) { FAIL("init"); return; }
    if (eai_bci_plugin_count(&reg) != 0) { FAIL("count not 0 after init"); return; }

    eai_bci_plugin_t a = make_plugin("openbci-pack", "1.2");
    a.device_ops = &eai_bci_device_simulator_ops;
    eai_bci_plugin_t b = make_plugin("decoders", "0.1");
    b.decoder_ops = &eai_bci_decoder_threshold_ops;
    if (eai_bci_plugin_register(&reg, &a) != EAI_OK) { FAIL("register a"); return; }
    if (eai_bci_plugin_register(&reg, &b) != EAI_OK) { FAIL("register b"); return; }
    if (eai_bci_plugin_count(&reg) != 2) { FAIL("count != 2"); return; }

    eai_bci_plugin_t *fa = eai_bci_plugin_find(&reg, "openbci-pack");
    eai_bci_plugin_t *fb = eai_bci_plugin_find(&reg, "decoders");
    if (!fa || !fb || fa == fb) { FAIL("find did not return distinct plugins"); return; }
    if (fa->device_ops != &eai_bci_device_simulator_ops || fa->decoder_ops != NULL ||
        strcmp(fa->version, "1.2") != 0) {
        FAIL("plugin a fields not kept"); return;
    }
    if (fb->decoder_ops != &eai_bci_decoder_threshold_ops || fb->device_ops != NULL) {
        FAIL("plugin b fields not kept"); return;
    }
    if (eai_bci_plugin_find(&reg, "openbci") != NULL) { FAIL("prefix matched"); return; }
    if (eai_bci_plugin_find(&reg, "Decoders") != NULL) { FAIL("match not case-sensitive"); return; }
    if (eai_bci_plugin_find(&reg, "missing") != NULL) { FAIL("unknown name found"); return; }
    PASS();
}

static void test_register_copies_plugin(void)
{
    TEST(register_copies_plugin);
    eai_bci_plugin_registry_t reg;
    eai_bci_plugin_registry_init(&reg);
    eai_bci_plugin_t p = make_plugin("copied", "1.0");
    eai_bci_plugin_register(&reg, &p);

    /* The registry holds its own copy: the caller's struct can be reused. */
    snprintf(p.name, sizeof(p.name), "%s", "changed");
    p.version = "9.9";
    eai_bci_plugin_t *found = eai_bci_plugin_find(&reg, "copied");
    if (!found) { FAIL("original name no longer found"); return; }
    if (found == &p) { FAIL("registry stored the caller's pointer"); return; }
    if (strcmp(found->version, "1.0") != 0) { FAIL("registry entry changed with caller struct"); return; }
    if (eai_bci_plugin_find(&reg, "changed") != NULL) { FAIL("caller's later change registered"); return; }
    PASS();
}

static void test_find_returns_mutable_entry(void)
{
    TEST(find_returns_mutable_entry);
    eai_bci_plugin_registry_t reg;
    eai_bci_plugin_registry_init(&reg);
    eai_bci_plugin_t p = make_plugin("late-bind", NULL);
    eai_bci_plugin_register(&reg, &p);
    /* find returns the stored entry, so a caller can attach ops later. */
    eai_bci_plugin_find(&reg, "late-bind")->output_ops = &eai_bci_output_log_ops;
    if (eai_bci_plugin_find(&reg, "late-bind")->output_ops != &eai_bci_output_log_ops) {
        FAIL("find did not return the stored entry"); return;
    }
    PASS();
}

/* ---- Edge cases ---- */

static void test_duplicate_and_empty_name_rejected(void)
{
    TEST(duplicate_and_empty_name_rejected);
    eai_bci_plugin_registry_t reg;
    eai_bci_plugin_registry_init(&reg);
    eai_bci_plugin_t p = make_plugin("dup", "1");
    eai_bci_plugin_t q = make_plugin("dup", "2");
    eai_bci_plugin_t empty = make_plugin("", "1");
    eai_bci_plugin_register(&reg, &p);
    if (eai_bci_plugin_register(&reg, &q) != EAI_ERR_INVALID) { FAIL("duplicate accepted"); return; }
    if (eai_bci_plugin_register(&reg, &empty) != EAI_ERR_INVALID) { FAIL("empty name accepted"); return; }
    if (eai_bci_plugin_count(&reg) != 1) { FAIL("count changed"); return; }
    if (strcmp(eai_bci_plugin_find(&reg, "dup")->version, "1") != 0) { FAIL("original replaced"); return; }
    PASS();
}

static void test_capacity_limit(void)
{
    TEST(capacity_limit);
    eai_bci_plugin_registry_t reg;
    eai_bci_plugin_registry_init(&reg);
    char name[16];
    for (int i = 0; i < EAI_BCI_PLUGIN_MAX; i++) {
        snprintf(name, sizeof(name), "plugin%d", i);
        eai_bci_plugin_t p = make_plugin(name, "1");
        if (eai_bci_plugin_register(&reg, &p) != EAI_OK) { FAIL("register within capacity"); return; }
    }
    if (eai_bci_plugin_count(&reg) != EAI_BCI_PLUGIN_MAX) { FAIL("count != max"); return; }
    eai_bci_plugin_t extra = make_plugin("extra", "1");
    if (eai_bci_plugin_register(&reg, &extra) != EAI_ERR_NOMEM) { FAIL("past capacity not NOMEM"); return; }
    if (eai_bci_plugin_count(&reg) != EAI_BCI_PLUGIN_MAX) { FAIL("count changed"); return; }
    if (eai_bci_plugin_find(&reg, "extra") != NULL) { FAIL("overflow plugin findable"); return; }
    snprintf(name, sizeof(name), "plugin%d", EAI_BCI_PLUGIN_MAX - 1);
    if (!eai_bci_plugin_find(&reg, name)) { FAIL("last slot not findable"); return; }
    PASS();
}

static void test_longest_name(void)
{
    TEST(longest_name);
    eai_bci_plugin_registry_t reg;
    eai_bci_plugin_registry_init(&reg);
    /* A name using every byte but the terminator is valid and findable. */
    char longest[EAI_BCI_PLUGIN_NAME_MAX];
    memset(longest, 'n', sizeof(longest) - 1);
    longest[sizeof(longest) - 1] = '\0';
    eai_bci_plugin_t p = make_plugin(longest, "1");
    if (eai_bci_plugin_register(&reg, &p) != EAI_OK) { FAIL("register longest name"); return; }
    if (!eai_bci_plugin_find(&reg, longest)) { FAIL("longest name not findable"); return; }
    PASS();
}

/* ---- Error paths ---- */

static void test_null_args(void)
{
    TEST(null_args);
    eai_bci_plugin_registry_t reg;
    eai_bci_plugin_registry_init(&reg);
    eai_bci_plugin_t p = make_plugin("x", "1");
    if (eai_bci_plugin_registry_init(NULL) != EAI_ERR_INVALID) { FAIL("init NULL"); return; }
    if (eai_bci_plugin_register(NULL, &p) != EAI_ERR_INVALID) { FAIL("register NULL reg"); return; }
    if (eai_bci_plugin_register(&reg, NULL) != EAI_ERR_INVALID) { FAIL("register NULL plugin"); return; }
    if (eai_bci_plugin_count(&reg) != 0) { FAIL("invalid register changed count"); return; }
    if (eai_bci_plugin_find(NULL, "x") != NULL) { FAIL("find NULL reg"); return; }
    if (eai_bci_plugin_find(&reg, NULL) != NULL) { FAIL("find NULL name"); return; }
    if (eai_bci_plugin_count(NULL) != 0) { FAIL("count NULL"); return; }
    eai_bci_plugin_list(NULL); /* must not crash */
    PASS();
}

/* ---- Integration: list through the eai log output ---- */

static void test_list_reports_plugins(void)
{
    TEST(list_reports_plugins);
    char path[80];
    FILE *fp = NULL;
    for (unsigned attempt = 0; attempt < 1000u && !fp; attempt++) {
        snprintf(path, sizeof path, "test_bci_plugin_list_%lu_%u.txt",
                 (unsigned long)time(NULL), attempt);
        fp = fopen(path, "w+x");
    }
    if (!fp) { FAIL("cannot create capture file"); return; }

    eai_bci_plugin_registry_t reg;
    eai_bci_plugin_registry_init(&reg);
    eai_bci_plugin_t full = make_plugin("full", "2.0");
    full.device_ops  = &eai_bci_device_simulator_ops;
    full.decoder_ops = &eai_bci_decoder_threshold_ops;
    full.output_ops  = &eai_bci_output_log_ops;
    eai_bci_plugin_t bare = make_plugin("bare", NULL);
    eai_bci_plugin_register(&reg, &full);
    eai_bci_plugin_register(&reg, &bare);

    FILE *prev = eai_log_get_output();
    eai_log_level_t prev_level = eai_log_get_level();
    eai_log_set_level(EAI_LVL_INFO);
    eai_log_set_output(fp);
    eai_bci_plugin_list(&reg);
    eai_log_set_output(prev);
    eai_log_set_level(prev_level);

    static char out[4096];
    fflush(fp);
    rewind(fp);
    size_t n = fread(out, 1, sizeof(out) - 1, fp);
    out[n] = '\0';
    fclose(fp);
    remove(path);

    if (!strstr(out, "(2 registered)")) { FAIL("count line missing"); return; }
    if (!strstr(out, "[0] full v2.0 - device:simulator decoder:threshold output:log")) {
        FAIL("full plugin line wrong"); return;
    }
    if (!strstr(out, "[1] bare v? - device:none decoder:none output:none")) {
        FAIL("bare plugin line wrong"); return;
    }
    PASS();
}

/* ---- Integration: a device driver obtained through the registry ---- */

static void test_device_from_plugin(void)
{
    TEST(device_from_plugin);
    eai_bci_plugin_registry_t reg;
    eai_bci_plugin_registry_init(&reg);
    eai_bci_plugin_t p = make_plugin("sim-pack", "1");
    p.device_ops = &eai_bci_device_simulator_ops;
    eai_bci_plugin_register(&reg, &p);

    const eai_bci_plugin_t *found = eai_bci_plugin_find(&reg, "sim-pack");
    if (!found || !found->device_ops) { FAIL("plugin not found"); return; }
    eai_bci_device_t dev;
    if (eai_bci_device_init(&dev, found->device_ops, NULL, 0) != EAI_OK) { FAIL("device init"); return; }
    if (eai_bci_device_start(&dev) != EAI_OK) { FAIL("device start"); return; }
    eai_bci_sample_t s[2];
    int n = 0;
    if (eai_bci_device_read(&dev, s, 2, &n) != EAI_OK || n != 2) { FAIL("device read"); return; }
    eai_bci_device_stop(&dev);
    eai_bci_device_shutdown(&dev);
    PASS();
}

int main(void)
{
    printf("=== EAI BCI Plugin Registry Tests ===\n");

    test_init_register_find();
    test_register_copies_plugin();
    test_find_returns_mutable_entry();
    test_duplicate_and_empty_name_rejected();
    test_capacity_limit();
    test_longest_name();
    test_null_args();
    test_list_reports_plugins();
    test_device_from_plugin();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
