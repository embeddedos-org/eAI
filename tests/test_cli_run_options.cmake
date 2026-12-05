# `eai run --profile NAME` and `eai run --config FILE` must stop with a
# non-zero exit when the profile or file does not load, the way
# `eai profile` and `eai config` already do, instead of running the agent
# on the default configuration.
#
# Run by CTest: cmake -DEAI_CLI=<path to eai> -DPROFILE_DIR=<profiles> -P <this file>

if(NOT EAI_CLI OR NOT PROFILE_DIR)
    message(FATAL_ERROR "EAI_CLI and PROFILE_DIR must be set")
endif()

set(failures 0)

# expect_run(<name> <want: ok|fail> <stderr regex or ""> <args...>)
function(expect_run name want regex)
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
    elseif(NOT regex STREQUAL "" AND NOT err MATCHES "${regex}")
        set(bad "stderr does not match '${regex}'")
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

expect_run("unknown --profile" fail "unknown profile 'no-such-profile'"
           --profile no-such-profile)
expect_run("missing --config file" fail "Error loading config"
           --config "${PROFILE_DIR}/no-such-dir/profile.yaml")
expect_run("--profile without a value" fail "--profile needs a value"
           --profile)
expect_run("--config without a value" fail "--config needs a value"
           --config)
expect_run("bad --profile after a good one" fail "unknown profile 'typo'"
           --profile smart-camera --profile typo)
expect_run("known --profile" ok "" --profile smart-camera)
expect_run("existing --config file" ok ""
           --config "${PROFILE_DIR}/smart-camera/profile.yaml")
expect_run("no options" ok "")

if(failures GREATER 0)
    message(FATAL_ERROR "${failures} eai run option check(s) failed")
endif()
