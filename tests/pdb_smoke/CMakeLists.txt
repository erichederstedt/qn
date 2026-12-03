cmake_minimum_required(VERSION 3.24)
project(qn_pdb_smoke LANGUAGES C)

include(CTest)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/tinycc.cmake")

if(NOT MSVC OR NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "tests/pdb_smoke requires clang-cl on Windows x64")
endif()

find_program(LLVM_PDBUTIL_EXECUTABLE NAMES llvm-pdbutil REQUIRED)

# TinyCC's -g.pdb option runs cv2pdb.exe after writing DWARF.  Keep the
# converter as a pinned, hash-verified build artifact rather than a host tool
# prerequisite or another vendored source tree.
set(QN_CV2PDB_DIR "" CACHE PATH "Optional directory containing cv2pdb.exe")
if(QN_CV2PDB_DIR)
    set(QN_CV2PDB_EXECUTABLE "${QN_CV2PDB_DIR}/cv2pdb.exe")
    if(NOT EXISTS "${QN_CV2PDB_EXECUTABLE}")
        message(FATAL_ERROR "QN_CV2PDB_DIR does not contain cv2pdb.exe")
    endif()
else()
    set(QN_CV2PDB_VERSION "0.54")
    set(QN_CV2PDB_SHA256
        "b2fc075b0b57fbf6d989bf380d91ba443bec0110b6a3e5a8d4b95a078903e02c")
    set(QN_CV2PDB_DIR "${CMAKE_CURRENT_BINARY_DIR}/cv2pdb-${QN_CV2PDB_VERSION}")
    set(QN_CV2PDB_EXECUTABLE "${QN_CV2PDB_DIR}/cv2pdb.exe")
    if(NOT EXISTS "${QN_CV2PDB_EXECUTABLE}")
        set(_cv2pdb_zip
            "${CMAKE_CURRENT_BINARY_DIR}/downloads/cv2pdb-${QN_CV2PDB_VERSION}.zip")
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/downloads")
        message(STATUS "Downloading pinned cv2pdb ${QN_CV2PDB_VERSION}")
        file(DOWNLOAD
            "https://github.com/rainers/cv2pdb/releases/download/v${QN_CV2PDB_VERSION}/cv2pdb-${QN_CV2PDB_VERSION}.zip"
            "${_cv2pdb_zip}"
            EXPECTED_HASH "SHA256=${QN_CV2PDB_SHA256}"
            TLS_VERIFY ON
            SHOW_PROGRESS
        )
        file(ARCHIVE_EXTRACT INPUT "${_cv2pdb_zip}" DESTINATION "${QN_CV2PDB_DIR}")
    endif()
endif()

add_executable(pdb_smoke_host pdb_smoke_host.c)
target_link_libraries(pdb_smoke_host PRIVATE qn::tcc dbghelp)
target_compile_options(pdb_smoke_host PRIVATE /Zi /Od /W4)
target_link_options(pdb_smoke_host PRIVATE /DEBUG)
add_dependencies(pdb_smoke_host qn_tcc_runtime)

set(QN_PDB_SMOKE_DIR "${CMAKE_CURRENT_BINARY_DIR}/artifacts")
set(QN_PDB_SMOKE_DLL "${QN_PDB_SMOKE_DIR}/pdb_smoke.dll")
set(QN_PDB_SMOKE_PDB "${QN_PDB_SMOKE_DIR}/pdb_smoke.pdb")
set(QN_PDB_SMOKE_DUMP "${QN_PDB_SMOKE_DIR}/pdbutil-dump.txt")

add_custom_command(
    OUTPUT "${QN_PDB_SMOKE_DLL}" "${QN_PDB_SMOKE_PDB}" "${QN_PDB_SMOKE_DUMP}"
           "${QN_PDB_SMOKE_DUMP}.stderr.txt" "${QN_PDB_SMOKE_DUMP}.exitcode.txt"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${QN_PDB_SMOKE_DIR}"
    COMMAND $<TARGET_FILE:pdb_smoke_host> compile
            "${QN_TINYCC_RUNTIME_DIR}"
            "${CMAKE_CURRENT_LIST_DIR}/smoke.c"
            "${QN_PDB_SMOKE_DLL}"
            "${QN_CV2PDB_DIR}"
    COMMAND "${CMAKE_COMMAND}"
            "-DLLVM_PDBUTIL=${LLVM_PDBUTIL_EXECUTABLE}"
            "-DPDB=${QN_PDB_SMOKE_PDB}"
            "-DOUTPUT=${QN_PDB_SMOKE_DUMP}"
            -P "${CMAKE_CURRENT_LIST_DIR}/RunPdbDump.cmake"
    DEPENDS pdb_smoke_host qn_tcc_runtime
            "${CMAKE_CURRENT_LIST_DIR}/smoke.c"
            "${CMAKE_CURRENT_LIST_DIR}/RunPdbDump.cmake"
    COMMENT "Compiling the smoke DLL with libtcc -g.pdb and dumping its PDB"
    VERBATIM
)
add_custom_target(pdb_smoke_artifacts ALL
    DEPENDS "${QN_PDB_SMOKE_DLL}" "${QN_PDB_SMOKE_PDB}" "${QN_PDB_SMOKE_DUMP}"
            "${QN_PDB_SMOKE_DUMP}.stderr.txt" "${QN_PDB_SMOKE_DUMP}.exitcode.txt")

if(DEFINED ENV{QN_DIR} AND NOT "$ENV{QN_DIR}" STREQUAL "")
    set(_pdb_smoke_qn_dir "$ENV{QN_DIR}")
else()
    set(_pdb_smoke_qn_dir "${CMAKE_CURRENT_BINARY_DIR}/qn")
endif()
if(DEFINED ENV{TEMP} AND NOT "$ENV{TEMP}" STREQUAL "")
    set(_pdb_smoke_tmp_dir "$ENV{TEMP}")
else()
    set(_pdb_smoke_tmp_dir "${CMAKE_CURRENT_BINARY_DIR}/tmp")
endif()
file(MAKE_DIRECTORY "${_pdb_smoke_tmp_dir}" "${_pdb_smoke_qn_dir}")

# Keep each check independent: an ABI/SEH failure must not be hidden by a PDB
# failure, and vice versa.  Every test exits zero only when its own check passes.
add_test(NAME pdb_smoke.01-pdb COMMAND pdb_smoke_host check1 "${QN_PDB_SMOKE_DLL}")
add_test(NAME pdb_smoke.02-lines COMMAND pdb_smoke_host check2 "${QN_PDB_SMOKE_DLL}")
add_test(NAME pdb_smoke.03-locals COMMAND pdb_smoke_host check3 "${QN_PDB_SMOKE_DLL}")
add_test(NAME pdb_smoke.04-types COMMAND pdb_smoke_host check4 "${QN_PDB_SMOKE_DLL}")
add_test(NAME pdb_smoke.05-unwind COMMAND pdb_smoke_host check5 "${QN_PDB_SMOKE_DLL}")
add_test(NAME pdb_smoke.06-stack COMMAND pdb_smoke_host check6 "${QN_PDB_SMOKE_DLL}")
add_test(NAME pdb_smoke.07-seh COMMAND pdb_smoke_host check7 "${QN_PDB_SMOKE_DLL}")
add_test(NAME pdb_smoke.08-abi16 COMMAND pdb_smoke_host check8 "${QN_PDB_SMOKE_DLL}")
set_tests_properties(
    pdb_smoke.01-pdb pdb_smoke.02-lines pdb_smoke.03-locals pdb_smoke.04-types
    pdb_smoke.05-unwind pdb_smoke.06-stack pdb_smoke.07-seh pdb_smoke.08-abi16
    PROPERTIES
        ENVIRONMENT "QN_DIR=${_pdb_smoke_qn_dir};TEMP=${_pdb_smoke_tmp_dir};TMP=${_pdb_smoke_tmp_dir}"
)
