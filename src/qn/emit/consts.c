#include "qn_emit_core.h"

static int qn_lower_push_int(void *opaque)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    /* Hex spelling also represents INT32_MIN without signed token overflow. */
    qn_emitf(e, "    stk%d = QN_INT(0x%08xu);\n", i->depth, i->operands[0]);
    return 0;
}

QN_REGISTER_OP(OP_push_minus1, qn_emit_push_minus1) { return qn_lower_push_int(opaque); }
QN_REGISTER_OP(OP_push_0, qn_emit_push_0) { return qn_lower_push_int(opaque); }
QN_REGISTER_OP(OP_push_1, qn_emit_push_1) { return qn_lower_push_int(opaque); }
QN_REGISTER_OP(OP_push_2, qn_emit_push_2) { return qn_lower_push_int(opaque); }
QN_REGISTER_OP(OP_push_3, qn_emit_push_3) { return qn_lower_push_int(opaque); }
QN_REGISTER_OP(OP_push_4, qn_emit_push_4) { return qn_lower_push_int(opaque); }
QN_REGISTER_OP(OP_push_5, qn_emit_push_5) { return qn_lower_push_int(opaque); }
QN_REGISTER_OP(OP_push_6, qn_emit_push_6) { return qn_lower_push_int(opaque); }
QN_REGISTER_OP(OP_push_7, qn_emit_push_7) { return qn_lower_push_int(opaque); }
QN_REGISTER_OP(OP_push_i8, qn_emit_push_i8) { return qn_lower_push_int(opaque); }
QN_REGISTER_OP(OP_push_i16, qn_emit_push_i16) { return qn_lower_push_int(opaque); }
QN_REGISTER_OP(OP_push_i32, qn_emit_push_i32) { return qn_lower_push_int(opaque); }

static int qn_lower_push_const(void *opaque)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    qn_emitf(e, "    stk%d = H->constant(sf, %uu);\n", i->depth, i->operands[0]);
    return 0;
}

QN_REGISTER_OP(OP_push_const, qn_emit_push_const) { return qn_lower_push_const(opaque); }
QN_REGISTER_OP(OP_push_const8, qn_emit_push_const8) { return qn_lower_push_const(opaque); }

static int qn_lower_push_primitive(void *opaque)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    const char *expr;
    switch (i->opcode) {
    case QN_OP_undefined:  expr = "QN_UNDEFINED"; break;
    case QN_OP_null:       expr = "QN_NULL"; break;
    case QN_OP_push_false: expr = "QN_BOOL(0)"; break;
    case QN_OP_push_true:  expr = "QN_BOOL(1)"; break;
    default: return -1;
    }
    qn_emitf(e, "    stk%d = %s;\n", i->depth, expr);
    return 0;
}

QN_REGISTER_OP(OP_undefined, qn_emit_undefined) { return qn_lower_push_primitive(opaque); }
QN_REGISTER_OP(OP_null, qn_emit_null) { return qn_lower_push_primitive(opaque); }
QN_REGISTER_OP(OP_push_false, qn_emit_push_false) { return qn_lower_push_primitive(opaque); }
QN_REGISTER_OP(OP_push_true, qn_emit_push_true) { return qn_lower_push_primitive(opaque); }
