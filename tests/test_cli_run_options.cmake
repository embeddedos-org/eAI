# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EmbeddedOS Foundation
#
# `eai run --profile NAME` and `eai run --config FILE` must stop with a
# non-zero exit when the profile or file does not load, the way
# `eai profile` and `eai config` already do, instead of running the agent
# on the default configuration.
#
# The success cases also assert an observable setting that differs from the
# default, so a build that accepted a valid --profile/--config and then
# silently ignored it would not pass. `eai_config_init()` defaults variant to
# EAI_VARIANT_MIN, and profiles/smart-camera/profile.yaml sets
# `variant: framework`, so cmd_run() prints "EAI-Framework" only when the
# option was actually applied and "EAI-Min" when it was not.
#
# Run by CTest: cmake -DEAI_CLI=<path to eai> -DPROFILE_DIR=<profiles> -P <this file>

if(NOT EAI_CLI OR NOT PROFILE_DIR)
    message(FATAL_ERROR "EAI_CLI and PROFILE_DIR must be set")
endif()

set(failures 0)

# expect_run(<name> <want: ok|fail> <stderr regex or ""> <stdout regex or ""> <args...>)
function(expect_run name want err_regex out_regex)
    execute_process(
        COMMAND "${EAI_CLI}" run ${ARGN}
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err)
    set(bad "")
    if(want STREQUAL "ok" AND NOT rc EQUAL 0)
        set(bad "exit ${rc}, want 0")
    elseif(want STREQUAL "fail" AND NOT rc EQUAL 1)
        set(bad "exit ${rc}, want 1")
    elseif(NOT err_regex STREQUAL "" AND NOT err MATCHES "${err_regex}")
        set(bad "stderr does not match '${err_regex}'")
    elseif(NOT out_regex STREQUAL "" AND NOT out MATCHES "${out_regex}")
        set(bad "stdout does not match '${out_regex}'")
    elseif(want STREQUAL "fail" AND out MATCHES "Starting EAI agent")
        set(bad "the agent started")
    endif()
    if(bad STREQUAL "")
        message(STATUS "PASS: ${name}")
    else()
        message(STATUS "FAIL: ${name}: ${bad}")
        math(EXPR n "${failures} + 1")
        set(failures ${n} PARENT_SCOPE)
    endif()
endfunction()

expect_run("unknown --profile" fail "unknown profile 'no-such-profile'" ""
           --profile no-such-profile)
expect_run("missing --config file" fail "Error loading config" ""
           --config "${PROFILE_DIR}/no-such-dir/profile.yaml")
expect_run("--profile without a value" fail "--profile needs a value" ""
           --profile)
expect_run("--config without a value" fail "--config needs a value" ""
           --config)
expect_run("bad --profile after a good one" fail "unknown profile 'typo'" ""
           --profile smart-camera --profile typo)
expect_run("bad --profile before a good one" fail "unknown profile 'typo'" ""
           --profile typo --profile smart-camera)
expect_run("bad --config before a good one" fail "Error loading config" ""
           --config "${PROFILE_DIR}/no-such-dir/profile.yaml"
           --config "${PROFILE_DIR}/smart-camera/profile.yaml")

# The success cases below assert the profile was applied, not merely accepted.
expect_run("known --profile" ok "" "Mode: EAI-Framework"
           --profile smart-camera)
expect_run("existing --config file" ok "" "Mode: EAI-Framework"
           --config "${PROFILE_DIR}/smart-camera/profile.yaml")
expect_run("--profile before --config overrides profile" ok "" "Mode: EAI-Framework"
           --profile mobile-edge --config "${PROFILE_DIR}/smart-camera/profile.yaml")
expect_run("--config before --profile preserves file" ok "" "Mode: EAI-Framework"
           --config "${PROFILE_DIR}/smart-camera/profile.yaml" --profile mobile-edge)
expect_run("no options" ok "" "Mode: EAI-Min")

if(failures GREATER 0)
    message(FATAL_ERROR "${failures} eai run option check(s) failed")
endif()
