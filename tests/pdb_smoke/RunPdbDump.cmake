if(NOT DEFINED LLVM_PDBUTIL OR NOT DEFINED PDB OR NOT DEFINED OUTPUT)
    message(FATAL_ERROR "RunPdbDump.cmake requires LLVM_PDBUTIL, PDB, and OUTPUT")
endif()

set(_pdbutil_stderr "${OUTPUT}.stderr.txt")
set(_pdbutil_exitcode "${OUTPUT}.exitcode.txt")
execute_process(
    COMMAND "${LLVM_PDBUTIL}" dump -all "${PDB}"
    OUTPUT_FILE "${OUTPUT}"
    ERROR_FILE "${_pdbutil_stderr}"
    RESULT_VARIABLE _pdbutil_result
)
file(WRITE "${_pdbutil_exitcode}" "${_pdbutil_result}\n")
file(SIZE "${OUTPUT}" _pdbutil_size)
if(_pdbutil_size EQUAL 0)
    message(FATAL_ERROR "llvm-pdbutil produced no stdout: ${OUTPUT}")
endif()
if(NOT _pdbutil_result EQUAL 0)
    # cv2pdb 0.54 PDBs have no image-section-header DBI stream.  LLVM 22
    # reports that while iterating module symbols after producing the other
    # requested dumps.  Keep this diagnostic visible and reproducible, but do
    # not confuse pdbutil's reader limitation with any of the eight OS checks.
    message(WARNING
        "llvm-pdbutil dump -all exited ${_pdbutil_result}; partial stdout and full "
        "stderr/exit status were preserved beside ${OUTPUT}")
else()
    message(STATUS
        "Saved llvm-pdbutil dump -all (${_pdbutil_size} bytes): ${OUTPUT}")
endif()
