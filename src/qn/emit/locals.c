#include "qn_emit_core.h"

static const char *qn_frame_buffer(const QnInstruction *i)
{
    QnOperandFormat fmt = qn_opcode_info(i->opcode)->format;
    return fmt == QN_FMT_arg || fmt == QN_FMT_none_arg ? "arg_buf" : "var_buf";
}

static int qn_lower_get_slot(void *opaque)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    qn_emitf(e, "    stk%d = H->dup_value(sf->%s[%u]);\n",
             i->depth, qn_frame_buffer(i), i->operands[0]);
    if (i->opcode == QN_OP_get_loc0_loc1)
        qn_emitf(e, "    stk%d = H->dup_value(sf->var_buf[%u]);\n", i->depth + 1, i->operands[1]);
    return 0;
}

QN_REGISTER_OP(OP_get_loc, qn_emit_get_loc) { return qn_lower_get_slot(opaque); }
QN_REGISTER_OP(OP_get_loc8, qn_emit_get_loc8) { return qn_lower_get_slot(opaque); }
QN_REGISTER_OP(OP_get_loc0, qn_emit_get_loc0) { return qn_lower_get_slot(opaque); }
QN_REGISTER_OP(OP_get_loc1, qn_emit_get_loc1) { return qn_lower_get_slot(opaque); }
QN_REGISTER_OP(OP_get_loc2, qn_emit_get_loc2) { return qn_lower_get_slot(opaque); }
QN_REGISTER_OP(OP_get_loc3, qn_emit_get_loc3) { return qn_lower_get_slot(opaque); }
QN_REGISTER_OP(OP_get_loc0_loc1, qn_emit_get_loc0_loc1) { return qn_lower_get_slot(opaque); }
QN_REGISTER_OP(OP_get_arg, qn_emit_get_arg) { return qn_lower_get_slot(opaque); }
QN_REGISTER_OP(OP_get_arg0, qn_emit_get_arg0) { return qn_lower_get_slot(opaque); }
QN_REGISTER_OP(OP_get_arg1, qn_emit_get_arg1) { return qn_lower_get_slot(opaque); }
QN_REGISTER_OP(OP_get_arg2, qn_emit_get_arg2) { return qn_lower_get_slot(opaque); }
QN_REGISTER_OP(OP_get_arg3, qn_emit_get_arg3) { return qn_lower_get_slot(opaque); }

static int qn_lower_put_slot(void *opaque)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    qn_emit_pc(e);
    qn_emitf(e, "    H->set_value(ctx, &sf->%s[%u], stk%d);\n",
             qn_frame_buffer(i), i->operands[0], i->depth - 1);
    return 0;
}

QN_REGISTER_OP(OP_put_loc, qn_emit_put_loc) { return qn_lower_put_slot(opaque); }
QN_REGISTER_OP(OP_put_loc8, qn_emit_put_loc8) { return qn_lower_put_slot(opaque); }
QN_REGISTER_OP(OP_put_loc0, qn_emit_put_loc0) { return qn_lower_put_slot(opaque); }
QN_REGISTER_OP(OP_put_loc1, qn_emit_put_loc1) { return qn_lower_put_slot(opaque); }
QN_REGISTER_OP(OP_put_loc2, qn_emit_put_loc2) { return qn_lower_put_slot(opaque); }
QN_REGISTER_OP(OP_put_loc3, qn_emit_put_loc3) { return qn_lower_put_slot(opaque); }
QN_REGISTER_OP(OP_put_arg, qn_emit_put_arg) { return qn_lower_put_slot(opaque); }
QN_REGISTER_OP(OP_put_arg0, qn_emit_put_arg0) { return qn_lower_put_slot(opaque); }
QN_REGISTER_OP(OP_put_arg1, qn_emit_put_arg1) { return qn_lower_put_slot(opaque); }
QN_REGISTER_OP(OP_put_arg2, qn_emit_put_arg2) { return qn_lower_put_slot(opaque); }
QN_REGISTER_OP(OP_put_arg3, qn_emit_put_arg3) { return qn_lower_put_slot(opaque); }

static int qn_lower_set_slot(void *opaque)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    qn_emit_pc(e);
    qn_emitf(e, "    H->set_value(ctx, &sf->%s[%u], H->dup_value(stk%d));\n",
             qn_frame_buffer(i), i->operands[0], i->depth - 1);
    return 0;
}

QN_REGISTER_OP(OP_set_loc, qn_emit_set_loc) { return qn_lower_set_slot(opaque); }
QN_REGISTER_OP(OP_set_loc8, qn_emit_set_loc8) { return qn_lower_set_slot(opaque); }
QN_REGISTER_OP(OP_set_loc0, qn_emit_set_loc0) { return qn_lower_set_slot(opaque); }
QN_REGISTER_OP(OP_set_loc1, qn_emit_set_loc1) { return qn_lower_set_slot(opaque); }
QN_REGISTER_OP(OP_set_loc2, qn_emit_set_loc2) { return qn_lower_set_slot(opaque); }
QN_REGISTER_OP(OP_set_loc3, qn_emit_set_loc3) { return qn_lower_set_slot(opaque); }
QN_REGISTER_OP(OP_set_arg, qn_emit_set_arg) { return qn_lower_set_slot(opaque); }
QN_REGISTER_OP(OP_set_arg0, qn_emit_set_arg0) { return qn_lower_set_slot(opaque); }
QN_REGISTER_OP(OP_set_arg1, qn_emit_set_arg1) { return qn_lower_set_slot(opaque); }
QN_REGISTER_OP(OP_set_arg2, qn_emit_set_arg2) { return qn_lower_set_slot(opaque); }
QN_REGISTER_OP(OP_set_arg3, qn_emit_set_arg3) { return qn_lower_set_slot(opaque); }
