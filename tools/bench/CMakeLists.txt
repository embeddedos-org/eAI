# eai_microbench: reproducible micro-benchmarks (see README "Micro-benchmarks").
# Deliberately not registered with CTest: its timings depend on the host and
# its load, so a timing threshold would make the suite flaky.

if(NOT (EAI_BUILD_ACCEL AND EAI_BUILD_FRAMEWORK AND EAI_BUILD_MIN))
    message(FATAL_ERROR "EAI_BUILD_PERF_BENCH needs EAI_BUILD_ACCEL, EAI_BUILD_FRAMEWORK and EAI_BUILD_MIN")
endif()

add_executable(eai_microbench eai_microbench.c)
target_link_libraries(eai_microbench PRIVATE
    eai_common
    eai_platform
    eai_accel
    eai_framework
    eai_min
)
# Loopback socket and thread helpers shared with the C unit tests.
target_include_directories(eai_microbench PRIVATE ${CMAKE_SOURCE_DIR}/tests)
if(UNIX)
    target_link_libraries(eai_microbench PRIVATE m)
    if(NOT ANDROID)
        target_link_libraries(eai_microbench PRIVATE pthread)
    endif()
endif()
