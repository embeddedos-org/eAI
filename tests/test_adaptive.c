// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai/adaptive.h"
#include "eai/config.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#if defined(__unix__) || defined(__linux__) || defined(__APPLE__) || defined(__ANDROID__)
#  include <sys/stat.h>
#  include <sys/resource.h>
#  include <signal.h>
#  include <unistd.h>
#  define EAI_TEST_POSIX 1
#endif

#define TEST(name) static int name(void)
#define RUN(fn) do { printf("  %-50s", #fn); if (fn() == 0) { printf("PASS\n"); pass++; } else { printf("FAIL\n"); fail++; } } while(0)

/* ========== Preference Store Tests ========== */

TEST(test_pref_init)
{
    eai_preference_store_t store;
    assert(eai_pref_init(&store, "/tmp/test_prefs.dat") == EAI_OK);
    assert(store.count == 0);
    assert(strcmp(store.storage_path, "/tmp/test_prefs.dat") == 0);
    return 0;
}

TEST(test_pref_set_get)
{
    eai_preference_store_t store;
    eai_pref_init(&store, NULL);

    assert(eai_pref_set(&store, "language", "English", EAI_PREF_STRING, 0.9f) == EAI_OK);
    assert(store.count == 1);

    const char *val = eai_pref_get(&store, "language");
    assert(val != NULL);
    assert(strcmp(val, "English") == 0);

    float w = eai_pref_get_weight(&store, "language");
    assert(w > 0.89f && w < 0.91f);
    return 0;
}

TEST(test_pref_update_existing)
{
    eai_preference_store_t store;
    eai_pref_init(&store, NULL);

    eai_pref_set(&store, "theme", "dark", EAI_PREF_STRING, 0.5f);
    eai_pref_set(&store, "theme", "light", EAI_PREF_STRING, 0.8f);
    assert(store.count == 1);
    assert(strcmp(eai_pref_get(&store, "theme"), "light") == 0);
    assert(eai_pref_get_weight(&store, "theme") > 0.79f);
    return 0;
}

TEST(test_pref_delete)
{
    eai_preference_store_t store;
    eai_pref_init(&store, NULL);

    eai_pref_set(&store, "key1", "val1", EAI_PREF_STRING, 0.5f);
    eai_pref_set(&store, "key2", "val2", EAI_PREF_STRING, 0.5f);
    assert(store.count == 2);

    assert(eai_pref_delete(&store, "key1") == EAI_OK);
    assert(store.count == 1);
    assert(eai_pref_get(&store, "key1") == NULL);
    assert(eai_pref_get(&store, "key2") != NULL);
    return 0;
}

TEST(test_pref_not_found)
{
    eai_preference_store_t store;
    eai_pref_init(&store, NULL);
    assert(eai_pref_get(&store, "nonexistent") == NULL);
    assert(eai_pref_get_weight(&store, "nonexistent") == 0.0f);
    assert(eai_pref_delete(&store, "nonexistent") == EAI_ERR_NOT_FOUND);
    return 0;
}

TEST(test_pref_decay)
{
    eai_preference_store_t store;
    eai_pref_init(&store, NULL);

    eai_pref_set(&store, "strong", "val", EAI_PREF_STRING, 1.0f);
    eai_pref_set(&store, "weak", "val", EAI_PREF_STRING, 0.01f);

    assert(eai_pref_decay(&store, 30.0f) == EAI_OK);

    /* strong pref should survive decay */
    assert(eai_pref_get(&store, "strong") != NULL);
    float w = eai_pref_get_weight(&store, "strong");
    assert(w < 1.0f);
    assert(w > 0.0f);

    /* weak pref should be evicted (below 0.01 threshold) */
    assert(eai_pref_get(&store, "weak") == NULL);
    return 0;
}

TEST(test_pref_save_load)
{
    const char *path = "test_prefs_persist.dat";

    /* save */
    eai_preference_store_t store1;
    eai_pref_init(&store1, path);
    eai_pref_set(&store1, "color", "blue", EAI_PREF_STRING, 0.7f);
    eai_pref_set(&store1, "size", "42", EAI_PREF_INT, 0.9f);
    assert(eai_pref_save(&store1) == EAI_OK);

    /* load into new store */
    eai_preference_store_t store2;
    eai_pref_init(&store2, path);
    assert(eai_pref_load(&store2) == EAI_OK);
    assert(store2.count == 2);
    assert(strcmp(eai_pref_get(&store2, "color"), "blue") == 0);
    assert(strcmp(eai_pref_get(&store2, "size"), "42") == 0);

    /* cleanup */
    remove(path);
    return 0;
}

TEST(test_pref_save_load_any_value)
{
    /* Every value eai_pref_set() accepts must come back from a save + load:
     * an empty value and a value containing '|' included. */
    static const char *keys[]   = { "signature", "filter", "theme" };
    static const char *values[] = { "", "error|warn", "dark" };
    const char *path = "test_prefs_any_value.dat";
    int bad = 0;

    eai_preference_store_t store1;
    eai_pref_init(&store1, path);
    for (int i = 0; i < 3; i++)
        eai_pref_set(&store1, keys[i], values[i], EAI_PREF_STRING, 0.5f);
    if (eai_pref_save(&store1) != EAI_OK) { remove(path); return 1; }

    eai_preference_store_t store2;
    eai_pref_init(&store2, path);
    if (eai_pref_load(&store2) != EAI_OK) { remove(path); return 1; }
    remove(path);

    printf("\n    loaded %d of 3 entries\n", store2.count);
    for (int i = 0; i < 3; i++) {
        const char *got = eai_pref_get(&store2, keys[i]);
        printf("    %-10s saved \"%s\", loaded %s%s%s\n", keys[i], values[i],
               got ? "\"" : "", got ? got : "(missing)", got ? "\"" : "");
        if (!got || strcmp(got, values[i]) != 0) bad++;
        else if (fabsf(eai_pref_get_weight(&store2, keys[i]) - 0.5f) > 1e-6f) bad++;
    }
    printf("  %-50s", "");
    return (bad == 0 && store2.count == 3) ? 0 : 1;
}

TEST(test_pref_clear)
{
    eai_preference_store_t store;
    eai_pref_init(&store, NULL);
    eai_pref_set(&store, "k1", "v1", EAI_PREF_STRING, 0.5f);
    eai_pref_set(&store, "k2", "v2", EAI_PREF_STRING, 0.5f);
    assert(store.count == 2);

    eai_pref_clear(&store);
    assert(store.count == 0);
    assert(eai_pref_get(&store, "k1") == NULL);
    return 0;
}

TEST(test_pref_eviction)
{
    eai_preference_store_t store;
    eai_pref_init(&store, NULL);

    /* fill store to max */
    char key[64];
    for (int i = 0; i < EAI_PREF_MAX_ENTRIES; i++) {
        snprintf(key, sizeof(key), "key_%d", i);
        eai_pref_set(&store, key, "value", EAI_PREF_STRING, 0.5f);
    }
    assert(store.count == EAI_PREF_MAX_ENTRIES);

    /* set one with very low weight */
    eai_pref_set(&store, "key_0", "value", EAI_PREF_STRING, 0.001f);

    /* adding new entry should evict lowest weight */
    assert(eai_pref_set(&store, "new_key", "new_val", EAI_PREF_STRING, 1.0f) == EAI_OK);
    assert(store.count == EAI_PREF_MAX_ENTRIES);
    assert(eai_pref_get(&store, "new_key") != NULL);
    return 0;
}

TEST(test_pref_long_key)
{
    eai_preference_store_t store;
    eai_pref_init(&store, NULL);

    char key_max[EAI_PREF_KEY_MAX];
    char key_over[EAI_PREF_KEY_MAX + 8];
    memset(key_max, 'k', sizeof(key_max) - 1);
    key_max[sizeof(key_max) - 1] = '\0';
    memset(key_over, 'k', sizeof(key_over) - 1);
    key_over[sizeof(key_over) - 1] = '\0';

    /* Longest key that fits (63 chars) must round-trip, update in place, and delete. */
    if (eai_pref_set(&store, key_max, "v1", EAI_PREF_STRING, 0.5f) != EAI_OK ||
        eai_pref_set(&store, key_max, "v2", EAI_PREF_STRING, 0.8f) != EAI_OK ||
        store.count != 1) {
        return 1;
    }
    const char *got = eai_pref_get(&store, key_max);
    if (!got || strcmp(got, "v2") != 0) return 1;

    /* Key >= EAI_PREF_KEY_MAX must be rejected rather than stored truncated & unreachable. */
    for (int i = 0; i < 3; i++) {
        if (eai_pref_set(&store, key_over, "bad", EAI_PREF_STRING, 0.9f) != EAI_ERR_INVALID) {
            return 1;
        }
    }
    if (store.count != 1 || eai_pref_get(&store, key_over) != NULL) return 1;

    got = eai_pref_get(&store, key_max);
    if (!got || strcmp(got, "v2") != 0) return 1;

    /* Keys containing record/field delimiters ('|' or '\n') must be rejected. */
    if (eai_pref_set(&store, "bad|key", "val", EAI_PREF_STRING, 0.5f) != EAI_ERR_INVALID ||
        eai_pref_set(&store, "bad\nkey", "val", EAI_PREF_STRING, 0.5f) != EAI_ERR_INVALID ||
        store.count != 1) {
        return 1;
    }

    if (eai_pref_delete(&store, key_max) != EAI_OK || store.count != 0) return 1;

    /* Load path must skip over-long keys instead of truncating and storing them. */
    const char *load_path = "test_prefs_long_key.dat";
    FILE *fp = fopen(load_path, "w");
    if (!fp) return 1;
    fprintf(fp, "%s|bad|0|0.900000|0.980000\n", key_over);
    fclose(fp);

    eai_preference_store_t loaded;
    eai_pref_init(&loaded, load_path);
    if (eai_pref_load(&loaded) != EAI_OK) {
        remove(load_path);
        return 1;
    }
    remove(load_path);
    if (loaded.count != 0) return 1;

    return 0;
}

TEST(test_pref_validation_and_nan_guards)
{
    eai_preference_store_t store;
    eai_pref_init(&store, NULL);
    assert(eai_pref_set(&store, "seed", "ok", EAI_PREF_STRING, 0.9f) == EAI_OK);

    /* Newlines/CRs in key or value would break pipe-delimited record lines. */
    assert(eai_pref_set(&store, "bad\rkey", "val", EAI_PREF_STRING, 0.5f) == EAI_ERR_INVALID);
    assert(eai_pref_set(&store, "k", "line1\nforged|x|0|1.0|0.98", EAI_PREF_STRING, 0.5f) == EAI_ERR_INVALID);
    assert(eai_pref_set(&store, "k", "line1\rline2", EAI_PREF_STRING, 0.5f) == EAI_ERR_INVALID);

    /* Oversized value, invalid enum type, and NaN/out-of-range weights fail closed. */
    char long_val[EAI_PREF_VALUE_MAX + 8];
    memset(long_val, 'v', sizeof(long_val) - 1);
    long_val[sizeof(long_val) - 1] = '\0';
    assert(eai_pref_set(&store, "k", long_val, EAI_PREF_STRING, 0.5f) == EAI_ERR_INVALID);
    assert(eai_pref_set(&store, "k", "v", (eai_preference_type_t)99, 0.5f) == EAI_ERR_INVALID);
    assert(eai_pref_set(&store, "k", "v", (eai_preference_type_t)-1, 0.5f) == EAI_ERR_INVALID);
    assert(eai_pref_set(&store, "k", "v", EAI_PREF_STRING, NAN) == EAI_ERR_INVALID);
    assert(eai_pref_set(&store, "k", "v", EAI_PREF_STRING, -0.1f) == EAI_ERR_INVALID);
    assert(eai_pref_set(&store, "k", "v", EAI_PREF_STRING, 1.1f) == EAI_ERR_INVALID);

    /* Non-finite decay must fail without wiping existing preferences. */
    assert(eai_pref_decay(&store, NAN) == EAI_ERR_INVALID);
    assert(eai_pref_decay(&store, INFINITY) == EAI_ERR_INVALID);
    assert(store.count == 1);
    assert(strcmp(eai_pref_get(&store, "seed"), "ok") == 0);

    /* Load must skip corrupted type/NaN weight/decay rows and drain over-long lines. */
    const char *path = "test_prefs_corrupt.dat";
    FILE *fp = fopen(path, "w");
    assert(fp != NULL);
    fprintf(fp, "bad_type|v|99|0.500000|0.980000\n");
    fprintf(fp, "bad_weight|v|0|nan|0.980000\n");
    fprintf(fp, "bad_decay|v|0|0.500000|1.500000\n");
    fprintf(fp, "valid_key|a|b|0|0.750000|0.900000\r\n");
    fclose(fp);

    eai_preference_store_t loaded;
    eai_pref_init(&loaded, path);
    assert(eai_pref_load(&loaded) == EAI_OK);
    remove(path);
    assert(loaded.count == 1);
    assert(strcmp(eai_pref_get(&loaded, "valid_key"), "a|b") == 0);
    return 0;
}

/* ========== Feedback Buffer Tests ========== */

TEST(test_feedback_init)
{
    eai_feedback_buffer_t buf;
    assert(eai_feedback_init(&buf) == EAI_OK);
    assert(buf.count == 0);
    assert(buf.head == 0);
    return 0;
}

TEST(test_feedback_record)
{
    eai_feedback_buffer_t buf;
    eai_feedback_init(&buf);

    assert(eai_feedback_record(&buf, 0.8f, "good response", 123, 456) == EAI_OK);
    assert(buf.count == 1);

    eai_feedback_t out[1];
    int n = eai_feedback_get_recent(&buf, out, 1);
    assert(n == 1);
    assert(out[0].score > 0.79f && out[0].score < 0.81f);
    assert(out[0].input_hash == 123);
    assert(out[0].output_hash == 456);
    assert(strcmp(out[0].context, "good response") == 0);
    return 0;
}

TEST(test_feedback_invalid_score)
{
    eai_feedback_buffer_t buf;
    eai_feedback_init(&buf);

    assert(eai_feedback_record(&buf, 1.5f, "too high", 0, 0) == EAI_ERR_INVALID);
    assert(eai_feedback_record(&buf, -1.5f, "too low", 0, 0) == EAI_ERR_INVALID);
    assert(eai_feedback_record(&buf, NAN, "nan", 0, 0) == EAI_ERR_INVALID);
    assert(eai_feedback_record(&buf, INFINITY, "inf", 0, 0) == EAI_ERR_INVALID);
    assert(buf.count == 0);
    return 0;
}

TEST(test_feedback_ring_buffer)
{
    eai_feedback_buffer_t buf;
    eai_feedback_init(&buf);

    /* fill past capacity to test wraparound */
    for (int i = 0; i < EAI_FEEDBACK_MAX + 10; i++) {
        eai_feedback_record(&buf, (float)i / (float)(EAI_FEEDBACK_MAX + 10), NULL, 0, 0);
    }
    assert(buf.count == EAI_FEEDBACK_MAX);
    return 0;
}

TEST(test_feedback_avg_score)
{
    eai_feedback_buffer_t buf;
    eai_feedback_init(&buf);

    eai_feedback_record(&buf, 0.5f, NULL, 0, 0);
    eai_feedback_record(&buf, 1.0f, NULL, 0, 0);
    eai_feedback_record(&buf, 0.0f, NULL, 0, 0);

    float avg = eai_feedback_avg_score(&buf, 3);
    assert(avg > 0.49f && avg < 0.51f);
    assert(eai_feedback_avg_score(&buf, 0) == 0.0f);
    assert(!isnan(eai_feedback_avg_score(&buf, 0)));
    assert(eai_feedback_avg_score(&buf, -5) == 0.0f);
    return 0;
}

/* ========== Training Buffer Tests ========== */

TEST(test_training_buf_init)
{
    eai_training_buffer_t buf;
    assert(eai_training_buf_init(&buf) == EAI_OK);
    assert(buf.count == 0);
    return 0;
}

TEST(test_training_buf_add)
{
    eai_training_buffer_t buf;
    eai_training_buf_init(&buf);

    assert(eai_training_buf_add(&buf, "input text", "target text", 0.9f) == EAI_OK);
    assert(eai_training_buf_add(&buf, "input text", "target text", NAN) == EAI_ERR_INVALID);
    assert(eai_training_buf_add(&buf, "input text", "target text", INFINITY) == EAI_ERR_INVALID);
    assert(buf.count == 1);

    eai_training_sample_t out[1];
    int n = eai_training_buf_get_batch(&buf, out, 1);
    assert(n == 1);
    assert(strcmp(out[0].input_text, "input text") == 0);
    assert(strcmp(out[0].target_text, "target text") == 0);
    return 0;
}

TEST(test_training_buf_ring)
{
    eai_training_buffer_t buf;
    eai_training_buf_init(&buf);

    for (int i = 0; i < EAI_TRAINING_BUF_MAX + 5; i++) {
        eai_training_buf_add(&buf, "in", "out", 0.5f);
    }
    assert(buf.count == EAI_TRAINING_BUF_MAX);
    assert(eai_training_buf_count(&buf) == EAI_TRAINING_BUF_MAX);
    return 0;
}

TEST(test_training_buf_clear)
{
    eai_training_buffer_t buf;
    eai_training_buf_init(&buf);

    eai_training_buf_add(&buf, "in", "out", 0.5f);
    assert(buf.count == 1);

    eai_training_buf_clear(&buf);
    assert(buf.count == 0);
    assert(eai_training_buf_count(&buf) == 0);
    return 0;
}

/* ========== Adaptive Config Tests ========== */

TEST(test_adaptive_config_defaults)
{
    eai_adaptive_config_t cfg;
    assert(eai_adaptive_config_defaults(&cfg) == EAI_OK);
    assert(cfg.enable_learning == true);
    assert(cfg.enable_preferences == true);
    assert(cfg.learning_rate > 0.00009f && cfg.learning_rate < 0.00011f);
    assert(cfg.lora_rank == 8);
    assert(cfg.preference_decay_days > 29.0f && cfg.preference_decay_days < 31.0f);
    assert(cfg.max_training_memory_mb == 512);
    assert(cfg.train_during_idle == true);
    assert(cfg.max_training_steps_per_cycle == 100);
    return 0;
}

TEST(test_adaptive_profile_loading)
{
    eai_config_t cfg;
    eai_config_init(&cfg);
    assert(eai_config_load_profile(&cfg, "adaptive-edge") == EAI_OK);
    assert(cfg.adaptive.enable_learning == true);
    assert(cfg.adaptive.lora_rank == 8);
    assert(cfg.adaptive.max_training_memory_mb == 512);
    assert(cfg.tool_count == 7);
    /* The profile strdup()s each tool name; without this the test leaks them. */
    eai_config_free(&cfg);
    return 0;
}


/* The over-long-record drain branch in eai_pref_load() is only reachable with a
 * line longer than its 1024-byte buffer. Sizes below are chosen so that without
 * the drain, fgets() splits this record and its 40-byte tail parses as a
 * complete, valid-looking preference -- the exact regression being guarded. */
TEST(test_pref_load_drains_overlong_record)
{
    const char *path = "test_prefs_overlong.dat";
    FILE *fp = fopen(path, "w");
    assert(fp != NULL);

    char pad[1027];
    memset(pad, 'v', sizeof(pad) - 1);
    pad[sizeof(pad) - 1] = '\0';
    /* 4 + 1026 + 33 = 1063 bytes: 1023 consumed by the first fgets(), 40 left. */
    assert(fprintf(fp, "pad|%sforged_key|x|0|0.750000|0.980000\n", pad) == 1063);
    assert(fprintf(fp, "good|ok|0|0.500000|0.900000\n") > 0);
    assert(fclose(fp) == 0);

    eai_preference_store_t loaded;
    eai_pref_init(&loaded, path);
    assert(eai_pref_load(&loaded) == EAI_OK);
    remove(path);

    /* The over-long record is skipped whole; the following record loads intact
     * and no fragment of the over-long one becomes a record of its own. */
    assert(loaded.count == 1);
    assert(eai_pref_get(&loaded, "good") != NULL);
    assert(strcmp(eai_pref_get(&loaded, "good"), "ok") == 0);
    assert(eai_pref_get(&loaded, "vvvvvvvforged_key") == NULL);
    return 0;
}

/* eai_pref_set() rejects '\r' in a key or value, so load must not hand back
 * records containing one. A CRLF line ending is still accepted. */
TEST(test_pref_load_rejects_embedded_cr)
{
    const char *path = "test_prefs_cr.dat";
    FILE *fp = fopen(path, "w");
    assert(fp != NULL);
    fprintf(fp, "cr\rkey|v|0|0.500000|0.980000\n");
    fprintf(fp, "k2|va\rlue|0|0.500000|0.980000\n");
    fprintf(fp, "crlf_ok|v|0|0.500000|0.980000\r\n");
    assert(fclose(fp) == 0);

    eai_preference_store_t loaded;
    eai_pref_init(&loaded, path);
    assert(eai_pref_load(&loaded) == EAI_OK);
    remove(path);

    assert(loaded.count == 1);
    assert(eai_pref_get(&loaded, "crlf_ok") != NULL);
    assert(eai_pref_get(&loaded, "k2") == NULL);
    return 0;
}

/* sscanf() accepted a valid numeric prefix followed by junk and converted
 * out-of-range integers before range-checking them (undefined behaviour). */
TEST(test_pref_load_rejects_malformed_numbers)
{
    const char *path = "test_prefs_numbers.dat";
    FILE *fp = fopen(path, "w");
    assert(fp != NULL);
    fprintf(fp, "trailing|v|0|0.500000|0.980000xyz\n");
    fprintf(fp, "midjunk|v|0abc|0.500000|0.980000\n");
    fprintf(fp, "huge|v|99999999999999999999|0.500000|0.980000\n");
    fprintf(fp, "empty_type|v||0.500000|0.980000\n");
    fprintf(fp, "clean|ok|0|0.500000|0.900000\n");
    assert(fclose(fp) == 0);

    eai_preference_store_t loaded;
    eai_pref_init(&loaded, path);
    assert(eai_pref_load(&loaded) == EAI_OK);
    remove(path);

    assert(loaded.count == 1);
    assert(eai_pref_get(&loaded, "clean") != NULL);
    assert(strcmp(eai_pref_get(&loaded, "clean"), "ok") == 0);
    return 0;
}

/* eai_pref_save() must not truncate the destination before it knows the whole
 * record set was written. RLIMIT_FSIZE makes the write fail part-way through
 * for real, which is the only way the destructive version is observable: an
 * open-time failure (unwritable path, directory, missing parent) is rejected
 * identically by both shapes and proves nothing. POSIX-only injection. */
TEST(test_pref_save_does_not_destroy_on_failure)
{
#ifdef EAI_TEST_POSIX
    const char *path = "test_prefs_atomic.dat";
    char tmp_path[256];
    snprintf(tmp_path, sizeof(tmp_path), "%s.%ld.tmp", path, (long)getpid());

    /* A small, complete, previously saved file. */
    eai_preference_store_t store;
    eai_pref_init(&store, path);
    assert(eai_pref_set(&store, "keep", "original", EAI_PREF_STRING, 0.5f) == EAI_OK);
    assert(eai_pref_save(&store) == EAI_OK);

    /* A successful save leaves no temporary file behind. */
    FILE *leftover = fopen(tmp_path, "r");
    if (leftover) { fclose(leftover); remove(tmp_path); remove(path); return 1; }

    /* A much larger store, saved under a file-size limit it cannot fit in. */
    eai_preference_store_t big;
    eai_pref_init(&big, path);
    for (int i = 0; i < 40; i++) {
        char key[32];
        snprintf(key, sizeof(key), "filler_key_%02d", i);
        if (eai_pref_set(&big, key, "0123456789abcdef0123456789abcdef",
                         EAI_PREF_STRING, 0.5f) != EAI_OK) { remove(path); return 1; }
    }

    struct rlimit saved_limit;
    if (getrlimit(RLIMIT_FSIZE, &saved_limit) != 0) { remove(path); return 1; }
    struct rlimit small_limit = saved_limit;
    small_limit.rlim_cur = 512;
    void (*prev_xfsz)(int) = signal(SIGXFSZ, SIG_IGN);
    if (setrlimit(RLIMIT_FSIZE, &small_limit) != 0) {
        signal(SIGXFSZ, prev_xfsz);
        remove(path);
        return 1;
    }

    eai_status_t rc = eai_pref_save(&big);

    setrlimit(RLIMIT_FSIZE, &saved_limit);
    signal(SIGXFSZ, prev_xfsz);

    FILE *blocked_leftover = fopen(tmp_path, "r");
    if (blocked_leftover) { fclose(blocked_leftover); remove(tmp_path); }

    /* The previous file is still complete and readable. */
    eai_preference_store_t reloaded;
    eai_pref_init(&reloaded, path);
    eai_status_t reload_rc = eai_pref_load(&reloaded);
    remove(path);

    if (rc != EAI_ERR_IO) return 1;              /* the save must report failure */
    if (blocked_leftover != NULL) return 1;      /* and clean its temporary file up */
    if (reload_rc != EAI_OK) return 1;
    if (reloaded.count != 1) return 1;
    if (eai_pref_get(&reloaded, "keep") == NULL) return 1;
    if (strcmp(eai_pref_get(&reloaded, "keep"), "original") != 0) return 1;
#endif
    return 0;
}

/* A read error must not replace the caller's preferences with a partial load.
 * fopen() on a directory succeeds on POSIX and every read from it fails, which
 * is a real ferror() without needing a faulty disk. */
TEST(test_pref_load_read_error_keeps_existing)
{
#ifdef EAI_TEST_POSIX
    const char *dir_path = "test_prefs_unreadable_dir";
    rmdir(dir_path);
    if (mkdir(dir_path, 0755) != 0) return 1;

    eai_preference_store_t store;
    eai_pref_init(&store, dir_path);
    if (eai_pref_set(&store, "alpha", "one", EAI_PREF_STRING, 0.5f) != EAI_OK) { rmdir(dir_path); return 1; }
    if (eai_pref_set(&store, "beta", "two", EAI_PREF_STRING, 0.6f) != EAI_OK) { rmdir(dir_path); return 1; }

    eai_status_t rc = eai_pref_load(&store);
    rmdir(dir_path);

    if (rc == EAI_OK) return 0;            /* platform allowed the read; nothing proven */
    if (rc != EAI_ERR_IO) return 1;
    /* The failed load left the existing preferences untouched. */
    if (store.count != 2) return 1;
    if (eai_pref_get(&store, "alpha") == NULL) return 1;
    if (strcmp(eai_pref_get(&store, "alpha"), "one") != 0) return 1;
    if (eai_pref_get(&store, "beta") == NULL) return 1;
#endif
    return 0;
}

/* Reference: eai_pref_decay as it was before the powf result cache. */
static void pref_decay_reference(eai_preference_store_t *store, float elapsed_days)
{
    for (int i = 0; i < store->count; i++) {
        float factor = powf(store->entries[i].decay_rate, elapsed_days);
        store->entries[i].weight *= factor;
    }
    int write = 0;
    for (int read = 0; read < store->count; read++) {
        if (store->entries[read].weight >= 0.01f) {
            if (write != read) {
                memcpy(&store->entries[write], &store->entries[read], sizeof(eai_preference_t));
            }
            write++;
        }
    }
    store->count = write;
}

static float pref_bits_to_float(uint32_t b)
{
    float f;
    memcpy(&f, &b, sizeof(f));
    return f;
}

TEST(test_pref_decay_bit_identical_mixed_rates)
{
    static eai_preference_store_t a, b;
    static const uint32_t special[] = {
        0x00000000u, 0x80000000u, 0x00000001u, 0x007FFFFFu, 0x80000001u,
        0x7FC00000u, 0xFFC00000u, 0x7FC00001u, 0x7F800001u, 0x7F800000u,
        0xFF800000u, 0x3F800000u, 0xBF800000u, 0x3F7AE148u, 0x3F7D70A4u,
        0x3F000000u, 0xBF000000u, 0x40000000u
    };
    static const float elapsed[] = { 1.0f, 0.5f, 30.0f, 1e-30f, 1.5e-45f, 365.25f, 1e30f };
    const int nspecial = (int)(sizeof(special) / sizeof(special[0]));
    unsigned int seed = 12345u;

    for (int round = 0; round < 64; round++) {
        float el = elapsed[round % (int)(sizeof(elapsed) / sizeof(elapsed[0]))];
        memset(&a, 0, sizeof(a));
        a.count = EAI_PREF_MAX_ENTRIES;
        for (int i = 0; i < a.count; i++) {
            seed = seed * 1103515245u + 12345u;
            uint32_t r = seed >> 8;
            snprintf(a.entries[i].key, sizeof(a.entries[i].key), "k%d", i);
            a.entries[i].weight = (r & 1) ? 1e30f : 0.5f;
            if (round % 4 == 0) {
                /* runs of a shared rate, broken by occasional specials */
                a.entries[i].decay_rate = (r % 16 == 0)
                    ? pref_bits_to_float(special[r % (uint32_t)nspecial]) : 0.98f;
            } else if (round % 4 == 1) {
                a.entries[i].decay_rate = pref_bits_to_float(special[r % (uint32_t)nspecial]);
            } else if (round % 4 == 2) {
                seed = seed * 1103515245u + 12345u;
                a.entries[i].decay_rate = pref_bits_to_float(seed); /* any bit pattern */
            } else {
                a.entries[i].decay_rate = (i / 8 % 2) ? -0.0f : 0.0f;
            }
        }
        memcpy(&b, &a, sizeof(a));
        if (eai_pref_decay(&a, el) != EAI_OK) return 1;
        pref_decay_reference(&b, el);
        if (a.count != b.count) return 1;
        if (memcmp(a.entries, b.entries, sizeof(a.entries)) != 0) return 1;
    }
    return 0;
}

/* ========== Main ========== */

int main(void)
{
    int pass = 0, fail = 0;
    printf("=== EAI Adaptive Tests ===\n\n");

    printf("[Preference Store]\n");
    RUN(test_pref_init);
    RUN(test_pref_set_get);
    RUN(test_pref_update_existing);
    RUN(test_pref_delete);
    RUN(test_pref_not_found);
    RUN(test_pref_decay);
    RUN(test_pref_decay_bit_identical_mixed_rates);
    RUN(test_pref_save_load);
    RUN(test_pref_save_load_any_value);
    RUN(test_pref_clear);
    RUN(test_pref_eviction);
    RUN(test_pref_long_key);
    RUN(test_pref_validation_and_nan_guards);
    RUN(test_pref_load_drains_overlong_record);
    RUN(test_pref_load_rejects_embedded_cr);
    RUN(test_pref_load_rejects_malformed_numbers);
    RUN(test_pref_save_does_not_destroy_on_failure);
    RUN(test_pref_load_read_error_keeps_existing);

    printf("\n[Feedback Buffer]\n");
    RUN(test_feedback_init);
    RUN(test_feedback_record);
    RUN(test_feedback_invalid_score);
    RUN(test_feedback_ring_buffer);
    RUN(test_feedback_avg_score);

    printf("\n[Training Buffer]\n");
    RUN(test_training_buf_init);
    RUN(test_training_buf_add);
    RUN(test_training_buf_ring);
    RUN(test_training_buf_clear);

    printf("\n[Adaptive Config]\n");
    RUN(test_adaptive_config_defaults);
    RUN(test_adaptive_profile_loading);

    printf("\n=== Results: %d passed, %d failed ===\n", pass, fail);
    return fail > 0 ? 1 : 0;
}
