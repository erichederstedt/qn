add_executable(qn-run
    qn-run.c
    "${PROJECT_SOURCE_DIR}/third_party/quickjs-ng/gen/repl.c"
    "${PROJECT_SOURCE_DIR}/third_party/quickjs-ng/gen/standalone.c"
)
target_include_directories(qn-run PRIVATE
    "${PROJECT_SOURCE_DIR}/include"
    "${PROJECT_SOURCE_DIR}/src/qn"
    "${PROJECT_SOURCE_DIR}/third_party/quickjs-ng"
)
target_compile_definitions(qn-run PRIVATE
    _GNU_SOURCE
    WIN32_LEAN_AND_MEAN
    _WIN32_WINNT=0x0601
)
target_link_libraries(qn-run PRIVATE qjs qjs-libc)
set_target_properties(qn-run PROPERTIES PDB_NAME "qn_run" COMPILE_PDB_NAME "qn_run")
