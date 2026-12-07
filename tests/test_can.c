// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023
/**
 * @file test_can.c
 * @brief Unit tests for the CAN bus connector and connector manager
 */

#include "eai_fw/connector.h"
#include <stdio.h>
#include <string.h>

static int tests_run = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) do { tests_run++; printf("  TEST %-48s ", #name); } while (0)
#define PASS()     do { tests_passed++; printf("[PASS]\n"); } while (0)
#define FAIL(msg)  do { tests_failed++; printf("[FAIL] %s\n", msg); } while (0)

static int check_canary(const uint8_t *buf, size_t len, uint8_t val)
{
    for (size_t i = 0; i < len; i++) {
        if (buf[i] != val) return 0;
    }
    return 1;
}

static void test_can_connect_validation(void)
{
    TEST(can_connect_validation);

    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    eai_kv_t bad_iface_empty = { "interface", "" };
    eai_kv_t bad_iface_long  = { "interface", "can_iface_too_long_name" };
    eai_kv_t bad_null_val    = { "interface", NULL };
    eai_kv_t bad_null_key    = { NULL, "can0" };
    eai_kv_t bad_br_zero     = { "bitrate", "0" };
    eai_kv_t bad_br_huge     = { "bitrate", "99999999" };
    eai_kv_t bad_br_alpha    = { "bitrate", "500kbps" };
    eai_kv_t bad_to_zero     = { "timeout_ms", "0" };

    if (eai_connector_can_ops.connect(NULL, NULL, 0) != EAI_ERR_INVALID ||
        eai_connector_can_ops.connect(&conn, NULL, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_can_ops.connect(&conn, &bad_iface_empty, -1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_can_ops.connect(&conn, &bad_iface_empty, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_can_ops.connect(&conn, &bad_iface_long, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_can_ops.connect(&conn, &bad_null_val, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_can_ops.connect(&conn, &bad_null_key, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_can_ops.connect(&conn, &bad_br_zero, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_can_ops.connect(&conn, &bad_br_huge, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_can_ops.connect(&conn, &bad_br_alpha, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR ||
        eai_connector_can_ops.connect(&conn, &bad_to_zero, 1) != EAI_ERR_INVALID ||
        conn.state != EAI_CONN_ERROR) {
        FAIL("malformed connect params should fail with EAI_ERR_INVALID and EAI_CONN_ERROR");
        return;
    }

    if (eai_connector_can_ops.disconnect(NULL) != EAI_ERR_INVALID ||
        eai_connector_can_ops.disconnect(&conn) != EAI_OK ||
        conn.state != EAI_CONN_DISCONNECTED || conn.ctx != NULL) {
        FAIL("disconnect validation or state reset failed");
        return;
    }

    PASS();
}

static void test_can_read_write_arg_validation(void)
{
    TEST(can_read_write_arg_validation);

    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    uint8_t buf[16];
    memset(buf, 0xA5, sizeof(buf));
    size_t nread = 99;

    if (eai_connector_can_ops.read(NULL, "0x100", buf, sizeof(buf), &nread) != EAI_ERR_INVALID ||
        nread != 0 ||
        (nread = 99, eai_connector_can_ops.read(&conn, "0x100", NULL, sizeof(buf), &nread) != EAI_ERR_INVALID) ||
        nread != 0 ||
        (nread = 99, eai_connector_can_ops.read(&conn, "0x100", buf, 0, &nread) != EAI_ERR_INVALID) ||
        nread != 0 ||
        (nread = 99, eai_connector_can_ops.read(&conn, "bad-id", buf, sizeof(buf), &nread) != EAI_ERR_INVALID) ||
        nread != 0 ||
        (nread = 99, eai_connector_can_ops.read(&conn, "0x20000000", buf, sizeof(buf), &nread) != EAI_ERR_INVALID) ||
        nread != 0 ||
        !check_canary(buf, sizeof(buf), 0xA5)) {
        FAIL("invalid CAN read args were not cleanly rejected");
        return;
    }

    if (eai_connector_can_ops.write(NULL, "0x100", "a", 1) != EAI_ERR_INVALID ||
        eai_connector_can_ops.write(&conn, NULL, "a", 1) != EAI_ERR_INVALID ||
        eai_connector_can_ops.write(&conn, "", "a", 1) != EAI_ERR_INVALID ||
        eai_connector_can_ops.write(&conn, "bad-id", "a", 1) != EAI_ERR_INVALID ||
        eai_connector_can_ops.write(&conn, "0x20000000", "a", 1) != EAI_ERR_INVALID ||
        eai_connector_can_ops.write(&conn, "0x100", NULL, 2) != EAI_ERR_INVALID ||
        eai_connector_can_ops.write(&conn, "0x100", "123456789", 9) != EAI_ERR_INVALID) {
        FAIL("invalid CAN write args were not cleanly rejected");
        return;
    }

    PASS();
}

static void test_can_platform_behavior(void)
{
    TEST(can_platform_behavior);

    eai_fw_connector_t conn;
    memset(&conn, 0, sizeof(conn));

    uint8_t buf[16];
    memset(buf, 0xA5, sizeof(buf));
    size_t nread = 99;

#ifndef __linux__
    eai_kv_t params[2] = { { "interface", "can0" }, { "bitrate", "500000" } };
    if (eai_connector_can_ops.connect(&conn, params, 2) != EAI_ERR_UNSUPPORTED ||
        conn.state != EAI_CONN_ERROR || conn.ctx != NULL) {
        FAIL("non-Linux connect should fail with EAI_ERR_UNSUPPORTED and EAI_CONN_ERROR");
        return;
    }
    if (eai_connector_can_ops.read(&conn, "0x123", buf, sizeof(buf), &nread) != EAI_ERR_UNSUPPORTED ||
        nread != 0 || !check_canary(buf, sizeof(buf), 0xA5)) {
        FAIL("non-Linux read fabricated bytes or returned wrong status");
        return;
    }
    if (eai_connector_can_ops.write(&conn, "0x123", "abc", 3) != EAI_ERR_UNSUPPORTED) {
        FAIL("non-Linux write did not return EAI_ERR_UNSUPPORTED");
        return;
    }
    if (eai_connector_can_ops.disconnect(&conn) != EAI_OK ||
        conn.state != EAI_CONN_DISCONNECTED) {
        FAIL("disconnect did not reset state");
        return;
    }
#else
    if (eai_connector_can_ops.read(&conn, "0x123", buf, sizeof(buf), &nread) != EAI_ERR_CONNECT ||
        nread != 0 || !check_canary(buf, sizeof(buf), 0xA5)) {
        FAIL("disconnected read should fail with EAI_ERR_CONNECT");
        return;
    }
    if (eai_connector_can_ops.write(&conn, "0x123", "abc", 3) != EAI_ERR_CONNECT) {
        FAIL("disconnected write should fail with EAI_ERR_CONNECT");
        return;
    }
    eai_kv_t missing[2] = { { "interface", "no_can_if99" }, { "timeout_ms", "150" } };
    if (eai_connector_can_ops.connect(&conn, missing, 2) != EAI_ERR_CONNECT ||
        conn.state != EAI_CONN_ERROR || conn.ctx != NULL) {
        FAIL("missing CAN interface should fail with EAI_ERR_CONNECT and EAI_CONN_ERROR");
        return;
    }
    if (eai_connector_can_ops.disconnect(&conn) != EAI_OK ||
        conn.state != EAI_CONN_DISCONNECTED) {
        FAIL("disconnect did not reset state");
        return;
    }
#endif

    PASS();
}

static void test_can_conn_manager(void)
{
    TEST(can_conn_manager);

    eai_fw_connector_mgr_t mgr;
    if (eai_fw_conn_mgr_init(NULL) != EAI_ERR_INVALID ||
        eai_fw_conn_mgr_init(&mgr) != EAI_OK) {
        FAIL("conn_mgr_init failed");
        return;
    }

    if (eai_fw_conn_add(NULL, "can", &eai_connector_can_ops) != EAI_ERR_INVALID ||
        eai_fw_conn_add(&mgr, NULL, &eai_connector_can_ops) != EAI_ERR_INVALID ||
        eai_fw_conn_add(&mgr, "can", NULL) != EAI_ERR_INVALID ||
        eai_fw_conn_add(&mgr, "can", &eai_connector_can_ops) != EAI_OK) {
        FAIL("conn_add validation or registration failed");
        return;
    }

    eai_fw_connector_t *found = eai_fw_conn_find(&mgr, "can");
    if (!found || found->ops != &eai_connector_can_ops ||
        eai_fw_conn_find(&mgr, "missing") != NULL) {
        FAIL("conn_find mismatch");
        return;
    }

    eai_kv_t bad = { "bitrate", "0" };
    if (eai_fw_conn_connect_all(&mgr, &bad, 1) != EAI_OK ||
        found->state != EAI_CONN_ERROR) {
        FAIL("conn_connect_all did not propagate error state");
        return;
    }

    eai_fw_conn_disconnect_all(&mgr);
    if (found->state != EAI_CONN_DISCONNECTED) {
        FAIL("conn_disconnect_all did not reset state");
        return;
    }

    PASS();
}

int main(void)
{
    printf("=== EAI CAN Connector Tests ===\n\n");

    test_can_connect_validation();
    test_can_read_write_arg_validation();
    test_can_platform_behavior();
    test_can_conn_manager();

    printf("\nResults: %d/%d passed, %d failed\n", tests_passed, tests_run, tests_failed);
    return tests_failed > 0 ? 1 : 0;
}
