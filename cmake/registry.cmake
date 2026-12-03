# Family registries are generated entirely from globbed files. No source-list
# or opcode-dispatch registry is maintained by hand.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(QN_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(GLOB QN_EMIT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/emit/*.c")
file(GLOB QN_HELPER_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/helpers/*.def")
file(GLOB QN_OPS_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/ops/*.inc")

# A removed input drops out of DEPENDS on reconfigure, which alone need not
# dirty the Ninja edge. Track glob membership in a write-if-changed input too.
set(_qn_registry_inputs "${QN_GENERATED_DIR}/qn_registry_inputs.txt")
file(GENERATE OUTPUT "${_qn_registry_inputs}"
    CONTENT "${QN_EMIT_SOURCES}\n${QN_HELPER_SOURCES}\n${QN_OPS_SOURCES}\n")

# Family files are relative to the consuming source directory. The generator,
# prelude template and canonical ABI headers belong to the production rule
# itself, including when it is included by the isolated registry fixture.
set(_qn_registry_root "${CMAKE_CURRENT_LIST_DIR}/..")
set(_qn_registry_generator "${_qn_registry_root}/tools/gen/gen_registry.py")
set(_qn_registry_prelude "${_qn_registry_root}/tools/gen/prelude.c.in")
set(_qn_registry_qn_header "${_qn_registry_root}/include/qn.h")
set(_qn_registry_engine_header "${_qn_registry_root}/third_party/quickjs-ng/quickjs.h")
set(QN_REGISTRY_OUTPUTS
    "${QN_GENERATED_DIR}/qn_helpers_all.def"
    "${QN_GENERATED_DIR}/qn_ops_all.inc"
    "${QN_GENERATED_DIR}/qn_emit_dispatch.inc"
    "${QN_GENERATED_DIR}/qn_prelude.h"
)
add_custom_command(
    OUTPUT ${QN_REGISTRY_OUTPUTS}
    COMMAND "${Python3_EXECUTABLE}" "${_qn_registry_generator}"
        --emit-dir "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/emit"
        --helpers-dir "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/helpers"
        --ops-dir "${CMAKE_CURRENT_SOURCE_DIR}/src/qn/ops"
        --out-dir "${QN_GENERATED_DIR}"
        --qn-header "${_qn_registry_qn_header}"
        --engine-header "${_qn_registry_engine_header}"
    DEPENDS
        "${_qn_registry_generator}" "${_qn_registry_inputs}"
        "${_qn_registry_prelude}" "${_qn_registry_qn_header}" "${_qn_registry_engine_header}"
        ${QN_EMIT_SOURCES} ${QN_HELPER_SOURCES} ${QN_OPS_SOURCES}
    COMMENT "Generating qn opcode/helper/emitter registries"
    VERBATIM
)
add_custom_target(qn_registry_generate ALL DEPENDS ${QN_REGISTRY_OUTPUTS})
