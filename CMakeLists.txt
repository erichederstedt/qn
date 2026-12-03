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

include(cmake/tinycc.cmake)

if(BUILD_TESTING)
    add_subdirectory(tests/pdb_smoke)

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
