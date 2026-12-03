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

include(cmake/registry.cmake)
add_dependencies(qjs qn_registry_generate)
set(QN_ENGINE_SOURCES
    src/qn/qn_policy.c src/qn/qn_decode.c src/qn/qn_emit_core.c src/qn/qn_driver.c
    ${QN_EMIT_SOURCES}
)
target_sources(qjs PRIVATE ${QN_ENGINE_SOURCES})
target_include_directories(qjs PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/qn"
    "${QN_GENERATED_DIR}"
)
add_subdirectory(tools/qn-run)

include(cmake/tinycc.cmake)
target_link_libraries(qjs PRIVATE qn::tcc)
target_compile_definitions(qjs PRIVATE "QN_TCC_RUNTIME_DIR=\"${QN_TINYCC_RUNTIME_DIR}\"")
add_dependencies(qjs qn_tcc_runtime)
# Work around the pin's invalid Windows MEM_RELEASE size without editing
# TinyCC. Required for freeing relocated images, including failed installs.
target_compile_options(qn_tcc PRIVATE "/FI${CMAKE_CURRENT_SOURCE_DIR}/src/qn/qn_driver_win.h")

if(BUILD_TESTING)
    add_subdirectory(tests/pdb_smoke)

    # Internal engine tests include the real quickjs.c to inspect private
    # frames/cache without adding instrumentation to the qjs library API.
    function(qn_add_engine_test target source)
        add_executable(${target}
            ${source}
            third_party/quickjs-ng/dtoa.c
            third_party/quickjs-ng/libregexp.c
            third_party/quickjs-ng/libunicode.c
            ${QN_ENGINE_SOURCES}
        )
        add_dependencies(${target} qn_registry_generate qn_tcc_runtime)
        target_include_directories(${target} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/qn"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/quickjs-ng"
            "${QN_GENERATED_DIR}"
        )
        target_compile_definitions(${target} PRIVATE
            ENABLE_DUMPS _GNU_SOURCE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601
            "QN_TCC_RUNTIME_DIR=\"${QN_TINYCC_RUNTIME_DIR}\""
        )
        target_link_libraries(${target} PRIVATE qn::tcc)
    endfunction()
    qn_add_engine_test(qn_hook_test tests/c/hook_test.c)
    set_target_properties(qn_hook_test PROPERTIES
        OUTPUT_NAME "hook_test" PDB_NAME "hook_test" COMPILE_PDB_NAME "hook_test"
    )
    add_test(NAME hook_test COMMAND $<TARGET_FILE:qn_hook_test>)
    add_test(NAME hook_test.threshold COMMAND $<TARGET_FILE:qn_hook_test> threshold)
    add_test(NAME hook_test.max-threshold COMMAND $<TARGET_FILE:qn_hook_test> max-threshold)
    add_test(NAME hook_test.anonymous COMMAND $<TARGET_FILE:qn_hook_test> anonymous)
    qn_add_engine_test(qn_native_mem_test tests/c/native_mem_test.c)
    target_compile_definitions(qn_native_mem_test PRIVATE QN_MEM_TESTING)
    foreach(scenario focused rejected workers threshold catchable uncatchable source_artifacts)
        add_test(NAME qn_mem.${scenario}
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/c/native_mem_test.py"
                $<TARGET_FILE:qn_native_mem_test> "${CMAKE_CURRENT_BINARY_DIR}" ${scenario}
        )
        set_tests_properties(qn_mem.${scenario} PROPERTIES TIMEOUT 90)
    endforeach()

    # Keep one known opcode absent only in this test executable. The engine
    # and emitter are unchanged; the regular registry keeps OP_add.
    set(qn_rejection_dir "${CMAKE_CURRENT_BINARY_DIR}/native-mem-no-add")
    set(qn_rejection_headers
        "${qn_rejection_dir}/qn_emit_dispatch.inc" "${qn_rejection_dir}/qn_ops_all.inc")
    set(qn_rejection_script "${CMAKE_CURRENT_SOURCE_DIR}/tests/c/native_mem_rejection_registry.py")
    add_custom_command(
        OUTPUT ${qn_rejection_headers}
        COMMAND "${Python3_EXECUTABLE}" "${qn_rejection_script}"
            "${QN_GENERATED_DIR}" "${qn_rejection_dir}"
        DEPENDS "${qn_rejection_script}"
            "${QN_GENERATED_DIR}/qn_emit_dispatch.inc" "${QN_GENERATED_DIR}/qn_ops_all.inc"
        VERBATIM
    )
    add_custom_target(qn_mem_rejection_registry DEPENDS ${qn_rejection_headers})
    qn_add_engine_test(qn_native_mem_no_add_test tests/c/native_mem_test.c)
    add_dependencies(qn_native_mem_no_add_test qn_mem_rejection_registry)
    target_include_directories(qn_native_mem_no_add_test BEFORE PRIVATE "${qn_rejection_dir}")
    target_compile_definitions(qn_native_mem_no_add_test PRIVATE QN_MEM_TESTING)
    add_test(NAME qn_mem.rejected_opcode
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/c/native_mem_test.py"
            $<TARGET_FILE:qn_native_mem_no_add_test> "${CMAKE_CURRENT_BINARY_DIR}" rejected_opcode
    )
    set_tests_properties(qn_mem.rejected_opcode PROPERTIES TIMEOUT 90)

    add_test(
        NAME qn_policy
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/c/policy_test.py"
            $<TARGET_FILE:qn-run>
    )

    add_executable(qn_coroutine_test tests/c/coroutine_test.c)
    add_dependencies(qn_coroutine_test qn_registry_generate)
    target_include_directories(qn_coroutine_test PRIVATE include src/qn "${QN_GENERATED_DIR}")
    target_compile_definitions(qn_coroutine_test PRIVATE
        ENABLE_DUMPS= _GNU_SOURCE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601
    )
    target_link_libraries(qn_coroutine_test PRIVATE qjs)
    foreach(mode IN ITEMS interp mem dll)
        foreach(strict IN ITEMS 0 1)
            add_test(NAME qn_coroutine.${mode}.${strict}
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/c/coroutine_test.py"
                    $<TARGET_FILE:qn_coroutine_test> "${mode}" "${strict}"
            )
        endforeach()
    endforeach()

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
