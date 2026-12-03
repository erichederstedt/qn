cmake_minimum_required(VERSION 3.24)

project(qn LANGUAGES C CXX)

# qn requires CodeView debug information and PDBs on Windows.  Set these here
# so quickjs-ng and the targets added by later phases use the same settings.
if(MSVC)
    add_compile_options(/Zi)
    add_link_options(/DEBUG)
endif()

include(CTest)

set(QJS_ENABLE_INSTALL OFF CACHE BOOL "Disable quickjs-ng installation from the qn build" FORCE)
add_subdirectory(third_party/quickjs-ng)

# quickjs-ng gates object, atom, string, and allocation leak reporting on this
# definition.  Its API tests additionally use JS_ABORT_ON_LEAKS.
target_compile_definitions(qjs PRIVATE ENABLE_DUMPS)

# Family registries are generated entirely from globbed files.  No source-list
# or opcode-dispatch registry is maintained by hand.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(QN_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(GLOB QN_EMIT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/emit/*.c")
file(GLOB QN_HELPER_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/helpers/*.def")
file(GLOB QN_OPS_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/ops/*.inc")
set(QN_REGISTRY_OUTPUTS
    "${QN_GENERATED_DIR}/qn_helpers_all.def"
    "${QN_GENERATED_DIR}/qn_ops_all.inc"
    "${QN_GENERATED_DIR}/qn_emit_dispatch.inc"
)
add_custom_command(
    OUTPUT ${QN_REGISTRY_OUTPUTS}
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen/gen_registry.py"
        --emit-dir "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/emit"
        --helpers-dir "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/helpers"
        --ops-dir "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/ops"
        --out-dir "${QN_GENERATED_DIR}"
    DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen/gen_registry.py"
        ${QN_EMIT_SOURCES} ${QN_HELPER_SOURCES} ${QN_OPS_SOURCES}
    COMMENT "Generating qn opcode/helper/emitter registries"
    VERBATIM
)
add_custom_target(qn_registry_generate ALL DEPENDS ${QN_REGISTRY_OUTPUTS})
add_dependencies(qjs qn_registry_generate)
target_sources(qjs PRIVATE src/qn/qn_policy.c ${QN_EMIT_SOURCES})
target_sources(qjs PRIVATE src/qn/qn_decode.c)
target_include_directories(qjs PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/qn"
    "${QN_GENERATED_DIR}"
)
add_subdirectory(tools/qn-run)

include(cmake/tinycc.cmake)

if(BUILD_TESTING)
    add_subdirectory(tests/pdb_smoke)

    add_executable(qn_hook_test
        tests/c/hook_test.c
        src/qn/qn_policy.c
        src/qn/qn_decode.c
        third_party/quickjs-ng/dtoa.c
        third_party/quickjs-ng/libregexp.c
        third_party/quickjs-ng/libunicode.c
        ${QN_EMIT_SOURCES}
    )
    add_dependencies(qn_hook_test qn_registry_generate)
    target_include_directories(qn_hook_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/qn"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/quickjs-ng"
        "${QN_GENERATED_DIR}"
    )
    target_compile_definitions(qn_hook_test PRIVATE
        ENABLE_DUMPS _GNU_SOURCE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601
    )
    set_target_properties(qn_hook_test PROPERTIES
        OUTPUT_NAME "hook_test" PDB_NAME "hook_test" COMPILE_PDB_NAME "hook_test"
    )
    add_test(NAME hook_test COMMAND $<TARGET_FILE:qn_hook_test>)
    add_test(NAME hook_test.threshold COMMAND $<TARGET_FILE:qn_hook_test> threshold)
    add_test(NAME hook_test.max-threshold COMMAND $<TARGET_FILE:qn_hook_test> max-threshold)
    add_test(NAME hook_test.anonymous COMMAND $<TARGET_FILE:qn_hook_test> anonymous)
    add_test(
        NAME qn_policy
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/c/policy_test.py"
            $<TARGET_FILE:qn-run>
    )

    add_executable(qn_decode_test tests/c/decode_test.c)
    target_include_directories(qn_decode_test PRIVATE include src/qn)
    target_link_libraries(qn_decode_test PRIVATE qjs)
    add_test(NAME qn_decode COMMAND $<TARGET_FILE:qn_decode_test>)
    add_test(
        NAME qn_decode.cli
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/c/decode_cli_test.py"
            $<TARGET_FILE:qn-run> "${CMAKE_CURRENT_BINARY_DIR}"
    )
    add_test(
        NAME qn_decode.counts
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/c/decode_sweep_test.py"
    )
    add_test(
        NAME qn_decode.sweep
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/decode_sweep.py"
            --qn-run $<TARGET_FILE:qn-run> --report "${CMAKE_CURRENT_BINARY_DIR}/decode-sweep.json"
    )
    set_tests_properties(qn_decode.sweep PROPERTIES TIMEOUT 240)

    add_test(NAME quickjs-ng.api COMMAND $<TARGET_FILE:api-test>)
    add_test(NAME quickjs-ng.lre COMMAND $<TARGET_FILE:lre-test>)
    add_test(
        NAME quickjs-ng.suite
        COMMAND $<TARGET_FILE:run-test262> -c tests.conf
    )
    set_tests_properties(quickjs-ng.suite PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/third_party/quickjs-ng"
    )

    add_test(
        NAME quickjs-ng.cli-leak-check
        COMMAND $<TARGET_FILE:qjs_exe> -e "const a = []; for (let i = 0; i < 100; i++) a.push({i});"
    )
    set_tests_properties(quickjs-ng.cli-leak-check PROPERTIES
        ENVIRONMENT "QJS_DUMP_FLAGS=10C000"
    )
endif()
