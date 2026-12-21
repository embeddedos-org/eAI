// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "eai/common.h"
#include "eai/log.h"
#include "eai_bci/eai_bci.h"
#include "eai_bci/config.h"

static int tests_run = 0, tests_passed = 0, tests_failed = 0;
#define TEST(name) do { tests_run++; printf("  TEST %-40s ", #name); } while(0)
#define PASS() do { tests_passed++; printf("[PASS]\n"); } while(0)
#define FAIL(msg) do { tests_failed++; printf("[FAIL] %s\n", msg); } while(0)

/* Config files are written to a uniquely named file in the working directory
 * (exclusive create, so an existing file is never overwritten) and removed
 * by the test that made them. */
static char cfg_path[80];

static int write_config(const char *text)
{
    FILE *fp = NULL;
    for (unsigned attempt = 0; attempt < 1000u && !fp; attempt++) {
        snprintf(cfg_path, sizeof cfg_path, "test_bci_config_%lu_%u.ini",
                 (unsigned long)time(NULL), attempt);
        fp = fopen(cfg_path, "wbx");
    }
    if (!fp) return -1;
    int ok = fputs(text, fp) >= 0;
    return (fclose(fp) == 0 && ok) ? 0 : -1;
}

/* Run fn with the eai log captured into buf (INFO level and above). */
static int capture_log(void (*fn)(void *), void *arg, char *buf, size_t len)
{
    char path[80];
    FILE *fp = NULL;
    for (unsigned attempt = 0; attempt < 1000u && !fp; attempt++) {
        snprintf(path, sizeof path, "test_bci_config_log_%lu_%u.txt",
                 (unsigned long)time(NULL), attempt);
        fp = fopen(path, "w+x");
    }
    if (!fp) return -1;
    FILE *prev = eai_log_get_output();
    eai_log_level_t prev_level = eai_log_get_level();
    eai_log_set_level(EAI_LVL_INFO);
    eai_log_set_output(fp);
    fn(arg);
    eai_log_set_output(prev);
    eai_log_set_level(prev_level);
    fflush(fp);
    rewind(fp);
    size_t n = fread(buf, 1, len - 1, fp);
    buf[n] = '\0';
    fclose(fp);
    remove(path);
    return 0;
}

static int is_default(const eai_bci_config_t *c)
{
    return strcmp(c->device_name, "simulator") == 0 &&
           strcmp(c->decoder_name, "threshold") == 0 &&
           strcmp(c->output_name, "log") == 0 &&
           c->num_channels == 4 && c->sample_rate_hz == 250 &&
           c->filter_low_hz == 1.0f && c->filter_high_hz == 50.0f &&
           c->notch_hz == 50.0f && c->decoder_window_size == 64 &&
           c->simulator_mode && c->paradigm == 0;
}

/* ---- Functionality ---- */

static void test_defaults(void)
{
    TEST(defaults);
    eai_bci_config_t c;
    memset(&c, 0x5A, sizeof(c)); /* defaults must overwrite every field */
    if (eai_bci_config_defaults(&c) != EAI_OK) { FAIL("defaults"); return; }
    if (!is_default(&c)) { FAIL("unexpected default values"); return; }
    if (c.device_name[sizeof(c.device_name) - 1] != '\0') { FAIL("name tail not cleared"); return; }
    if (eai_bci_config_validate(&c) != EAI_OK) { FAIL("defaults do not validate"); return; }
    PASS();
}

static void test_load_all_keys(void)
{
    TEST(load_all_keys);
    const char *text =
        "device = openbci\n"
        "decoder = snn\n"
        "output = gpio\n"
        "channels = 8\n"
        "sample_rate = 500\n"
        "filter_low = 0.5\n"
        "filter_high = 40\n"
        "notch = 60\n"
        "window_size = 128\n"
        "simulator = false\n"
        "paradigm = 2\n";
    if (write_config(text) != 0) { FAIL("cannot write config"); return; }
    eai_bci_config_t c;
    eai_status_t st = eai_bci_config_load(&c, cfg_path);
    remove(cfg_path);
    if (st != EAI_OK) { FAIL("load"); return; }
    if (strcmp(c.device_name, "openbci") != 0 || strcmp(c.decoder_name, "snn") != 0 ||
        strcmp(c.output_name, "gpio") != 0) { FAIL("names"); return; }
    if (c.num_channels != 8 || c.sample_rate_hz != 500) { FAIL("channels/rate"); return; }
    if (c.filter_low_hz != 0.5f || c.filter_high_hz != 40.0f || c.notch_hz != 60.0f) {
        FAIL("filter values"); return;
    }
    if (c.decoder_window_size != 128 || c.simulator_mode || c.paradigm != 2) {
        FAIL("window/simulator/paradigm"); return;
    }
    if (eai_bci_config_validate(&c) != EAI_OK) { FAIL("loaded config does not validate"); return; }
    PASS();
}

static void test_load_long_key_aliases(void)
{
    TEST(load_long_key_aliases);
    const char *text =
        "device_name = muse\n"
        "decoder_name = tinyml\n"
        "output_name = gpio\n"
        "num_channels = 2\n"
        "sample_rate_hz = 256\n"
        "filter_low_hz = 2\n"
        "filter_high_hz = 30\n"
        "notch_hz = 60\n"
        "decoder_window_size = 32\n"
        "simulator_mode = no\n";
    if (write_config(text) != 0) { FAIL("cannot write config"); return; }
    eai_bci_config_t c;
    eai_status_t st = eai_bci_config_load(&c, cfg_path);
    remove(cfg_path);
    if (st != EAI_OK) { FAIL("load"); return; }
    if (strcmp(c.device_name, "muse") != 0 || strcmp(c.decoder_name, "tinyml") != 0 ||
        strcmp(c.output_name, "gpio") != 0 || c.num_channels != 2 ||
        c.sample_rate_hz != 256 || c.filter_low_hz != 2.0f || c.filter_high_hz != 30.0f ||
        c.notch_hz != 60.0f || c.decoder_window_size != 32 || c.simulator_mode) {
        FAIL("long alias not applied"); return;
    }
    PASS();
}

static void test_load_starts_from_defaults(void)
{
    TEST(load_starts_from_defaults);
    if (write_config("channels = 6\n") != 0) { FAIL("cannot write config"); return; }
    eai_bci_config_t c;
    memset(&c, 0x5A, sizeof(c));
    eai_status_t st = eai_bci_config_load(&c, cfg_path);
    remove(cfg_path);
    if (st != EAI_OK) { FAIL("load"); return; }
    if (c.num_channels != 6) { FAIL("key not applied"); return; }
    c.num_channels = 4;
    if (!is_default(&c)) { FAIL("unset fields not defaulted"); return; }
    PASS();
}

/* ---- Edge cases: parser ---- */

static void test_load_syntax(void)
{
    TEST(load_syntax);
    const char *text =
        "# comment line = ignored\r\n"
        "; semicolon comment\r\n"
        "\r\n"
        "   \t\r\n"
        "no separator on this line\r\n"
        "  \tdevice\t =   emotiv  \t\r\r\n" /* a stray CR survives Windows text mode */
        "channels=3\r\n"
        "channels = 5\r\n"           /* later value wins */
        "output = a=b\r\n"            /* only the first '=' separates */
        "paradigm = 1";               /* last line without newline */
    if (write_config(text) != 0) { FAIL("cannot write config"); return; }
    eai_bci_config_t c;
    eai_status_t st = eai_bci_config_load(&c, cfg_path);
    remove(cfg_path);
    if (st != EAI_OK) { FAIL("load"); return; }
    if (strcmp(c.device_name, "emotiv") != 0) { FAIL("whitespace/CR not trimmed"); return; }
    if (c.num_channels != 5) { FAIL("later value did not win"); return; }
    if (strcmp(c.output_name, "a=b") != 0) { FAIL("value split at second '='"); return; }
    if (c.paradigm != 1) { FAIL("last line without newline ignored"); return; }
    if (strcmp(c.decoder_name, "threshold") != 0) { FAIL("comment line parsed"); return; }
    PASS();
}

static void test_load_simulator_flag(void)
{
    TEST(load_simulator_flag);
    const struct { const char *val; bool expect; } cases[] = {
        { "true", true }, { "1", true }, { "yes", true },
        { "false", false }, { "0", false }, { "no", false },
    };
    char text[64];
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        snprintf(text, sizeof text, "simulator = %s\n", cases[i].val);
        if (write_config(text) != 0) { FAIL("cannot write config"); return; }
        eai_bci_config_t c;
        eai_status_t st = eai_bci_config_load(&c, cfg_path);
        remove(cfg_path);
        if (st != EAI_OK || c.simulator_mode != cases[i].expect) {
            printf("(%s) ", cases[i].val);
            FAIL("simulator flag parsed wrongly"); return;
        }
    }
    PASS();
}

static void test_load_long_name_bounded(void)
{
    TEST(load_long_name_bounded);
    char text[256];
    char longv[120];
    memset(longv, 'd', sizeof(longv) - 1);
    longv[sizeof(longv) - 1] = '\0';
    snprintf(text, sizeof text, "device = %s\n", longv);
    if (write_config(text) != 0) { FAIL("cannot write config"); return; }
    eai_bci_config_t c;
    eai_status_t st = eai_bci_config_load(&c, cfg_path);
    remove(cfg_path);
    if (st != EAI_OK) { FAIL("load"); return; }
    /* The name is cut to the field and stays NUL-terminated; the fields
     * after it are untouched. */
    if (strlen(c.device_name) != sizeof(c.device_name) - 1) { FAIL("name not bounded"); return; }
    if (strncmp(c.device_name, longv, sizeof(c.device_name) - 1) != 0) { FAIL("name prefix"); return; }
    if (strcmp(c.decoder_name, "threshold") != 0) { FAIL("overflow into next field"); return; }
    PASS();
}

typedef struct { eai_bci_config_t cfg; eai_status_t st; } load_ctx_t;
static void do_load(void *arg)
{
    load_ctx_t *l = (load_ctx_t *)arg;
    l->st = eai_bci_config_load(&l->cfg, cfg_path);
}

static void test_load_unknown_key_warns_and_continues(void)
{
    TEST(load_unknown_key_warns_and_continues);
    if (write_config("# header\nbogus_key = 1\nchannels = 7\n") != 0) {
        FAIL("cannot write config"); return;
    }
    load_ctx_t l;
    static char log[4096];
    int cap = capture_log(do_load, &l, log, sizeof log);
    remove(cfg_path);
    if (cap != 0) { FAIL("log capture failed"); return; }
    if (l.st != EAI_OK) { FAIL("unknown key failed the load"); return; }
    if (l.cfg.num_channels != 7) { FAIL("keys after unknown key not applied"); return; }
    if (!strstr(log, "unknown key 'bogus_key' at line 2")) { FAIL("no warning naming key and line"); return; }
    PASS();
}

/* ---- Error paths ---- */

static void test_load_missing_file_uses_defaults(void)
{
    TEST(load_missing_file_uses_defaults);
    eai_bci_config_t c;
    memset(&c, 0x5A, sizeof(c));
    if (eai_bci_config_load(&c, "test_bci_config_no_such_file.ini") != EAI_OK) {
        FAIL("missing file not treated as defaults"); return;
    }
    if (!is_default(&c)) { FAIL("missing file did not leave defaults"); return; }
    PASS();
}

static void test_null_args(void)
{
    TEST(null_args);
    eai_bci_config_t c;
    if (eai_bci_config_defaults(NULL) != EAI_ERR_INVALID) { FAIL("defaults NULL"); return; }
    if (eai_bci_config_load(NULL, "x.ini") != EAI_ERR_INVALID) { FAIL("load NULL cfg"); return; }
    if (eai_bci_config_load(&c, NULL) != EAI_ERR_INVALID) { FAIL("load NULL path"); return; }
    if (eai_bci_config_validate(NULL) != EAI_ERR_INVALID) { FAIL("validate NULL"); return; }
    eai_bci_config_dump(NULL); /* must not crash */
    PASS();
}

static void test_validate_channels_and_rate(void)
{
    TEST(validate_channels_and_rate);
    eai_bci_config_t base, c;
    eai_bci_config_defaults(&base);

    c = base; c.num_channels = 0;
    if (eai_bci_config_validate(&c) != EAI_ERR_CONFIG) { FAIL("0 channels accepted"); return; }
    c = base; c.num_channels = EAI_BCI_MAX_CHANNELS + 1;
    if (eai_bci_config_validate(&c) != EAI_ERR_CONFIG) { FAIL("too many channels accepted"); return; }
    c = base; c.num_channels = 1;
    if (eai_bci_config_validate(&c) != EAI_OK) { FAIL("1 channel rejected"); return; }
    c = base; c.num_channels = EAI_BCI_MAX_CHANNELS;
    if (eai_bci_config_validate(&c) != EAI_OK) { FAIL("max channels rejected"); return; }

    c = base; c.sample_rate_hz = 0;
    if (eai_bci_config_validate(&c) != EAI_ERR_CONFIG) { FAIL("0 Hz accepted"); return; }
    c = base; c.sample_rate_hz = 10001;
    if (eai_bci_config_validate(&c) != EAI_ERR_CONFIG) { FAIL("10001 Hz accepted"); return; }
    c = base; c.sample_rate_hz = 10000;
    if (eai_bci_config_validate(&c) != EAI_OK) { FAIL("10000 Hz rejected"); return; }
    PASS();
}

static void test_validate_filter_band(void)
{
    TEST(validate_filter_band);
    eai_bci_config_t base, c;
    eai_bci_config_defaults(&base); /* 250 Hz: Nyquist 125 */

    c = base; c.filter_low_hz = 50.0f; c.filter_high_hz = 50.0f;
    if (eai_bci_config_validate(&c) != EAI_ERR_CONFIG) { FAIL("low == high accepted"); return; }
    c = base; c.filter_low_hz = 40.0f; c.filter_high_hz = 30.0f;
    if (eai_bci_config_validate(&c) != EAI_ERR_CONFIG) { FAIL("low > high accepted"); return; }
    c = base; c.filter_high_hz = 126.0f;
    if (eai_bci_config_validate(&c) != EAI_ERR_CONFIG) { FAIL("high above Nyquist accepted"); return; }
    c = base; c.filter_high_hz = 124.0f;
    if (eai_bci_config_validate(&c) != EAI_OK) { FAIL("high below Nyquist rejected"); return; }
    /* Nyquist follows the sample rate. */
    c = base; c.sample_rate_hz = 100; c.filter_high_hz = 60.0f;
    if (eai_bci_config_validate(&c) != EAI_ERR_CONFIG) { FAIL("high above 100 Hz Nyquist accepted"); return; }
    PASS();
}

/* ---- Integration: file -> validate, and dump through the eai log ---- */

static void test_loaded_config_rejected_by_validate(void)
{
    TEST(loaded_config_rejected_by_validate);
    if (write_config("channels = 9\nsample_rate = 100\nfilter_high = 40\nnotch = 30\n") != 0) {
        FAIL("cannot write config"); return;
    }
    eai_bci_config_t c;
    eai_status_t st = eai_bci_config_load(&c, cfg_path);
    remove(cfg_path);
    if (st != EAI_OK) { FAIL("load"); return; }
    if (eai_bci_config_validate(&c) != EAI_ERR_CONFIG) { FAIL("9 channels validated"); return; }
    c.num_channels = 8;
    if (eai_bci_config_validate(&c) != EAI_OK) { FAIL("fixed config rejected"); return; }
    PASS();
}

static void do_dump(void *arg)
{
    eai_bci_config_dump((const eai_bci_config_t *)arg);
}

static void test_dump(void)
{
    TEST(dump);
    eai_bci_config_t c;
    eai_bci_config_defaults(&c);
    snprintf(c.device_name, sizeof c.device_name, "%s", "openbci");
    c.num_channels = 8;
    c.sample_rate_hz = 500;
    c.simulator_mode = false;
    static char log[4096];
    if (capture_log(do_dump, &c, log, sizeof log) != 0) { FAIL("log capture failed"); return; }
    if (!strstr(log, "device:     openbci") || !strstr(log, "decoder:    threshold") ||
        !strstr(log, "output:     log") || !strstr(log, "channels:   8") ||
        !strstr(log, "rate:       500 Hz") ||
        !strstr(log, "filter:     1.0-50.0 Hz, notch 50.0 Hz") ||
        !strstr(log, "simulator:  no")) {
        FAIL("dump output missing a field"); return;
    }
    PASS();
}

int main(void)
{
    printf("=== EAI BCI Config Tests ===\n");

    test_defaults();
    test_load_all_keys();
    test_load_long_key_aliases();
    test_load_starts_from_defaults();
    test_load_syntax();
    test_load_simulator_flag();
    test_load_long_name_bounded();
    test_load_unknown_key_warns_and_continues();
    test_load_missing_file_uses_defaults();
    test_null_args();
    test_validate_channels_and_rate();
    test_validate_filter_band();
    test_loaded_config_rejected_by_validate();
    test_dump();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
