add_library(eai_common STATIC
    src/config.c
    src/log.c
    src/manifest.c
    src/tool_registry.c
    src/security.c
    src/tools_builtin.c
    src/runtime_contract.c
    src/adaptive.c
    src/eai_api.c
)

target_include_directories(eai_common PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
# Host socket APIs (BSD sockets / Winsock) do not exist on bare-metal
# targets (CMAKE_SYSTEM_NAME=Generic, e.g. arm-none-eabi). Dependents
# gate socket code on this definition; without it they compile stubs.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
    target_compile_definitions(eai_common PUBLIC EAI_HAS_HOST_SOCKETS)
endif()


if(WIN32)
    target_link_libraries(eai_common PRIVATE ws2_32)
elseif(UNIX)
    target_link_libraries(eai_common PUBLIC m)
endif()

if(EAI_EIPC_ENABLED)
    target_sources(eai_common PRIVATE src/eipc_listener.c)
    target_compile_definitions(eai_common PUBLIC EAI_EIPC_ENABLED)
    target_link_libraries(eai_common PUBLIC eipc_c)
endif()
