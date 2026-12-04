#include "qn_emit_core.h"

static int qn_lower_binary_consume(void *opaque)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    int left = i->depth - 2;
    const char *helper;
    switch (i->opcode) {
    case QN_OP_add: helper = "add"; break;
    case QN_OP_sub: helper = "sub"; break;
    case QN_OP_lt:  helper = "lt"; break;
    default: return -1;
    }
    qn_emit_pc(e);
    /* Both input slots are dead on failure; stk[left] becomes the owned
     * result only on success. Never release the stale right input. */
    qn_emitf(e, "    stk%d = H->%s(ctx, stk%d, stk%d);\n"
             "    if (stk%d.tag == QN_TAG_EXCEPTION) goto qn_exception_%d;\n",
             left, helper, left, left + 1, left, qn_emit_exception(e, left));
    return 0;
}

QN_REGISTER_OP(OP_add, qn_emit_add) { return qn_lower_binary_consume(opaque); }
QN_REGISTER_OP(OP_sub, qn_emit_sub) { return qn_lower_binary_consume(opaque); }
QN_REGISTER_OP(OP_lt, qn_emit_lt) { return qn_lower_binary_consume(opaque); }

QN_REGISTER_OP(OP_add_loc, qn_emit_add_local)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    qn_emit_pc(e);
    qn_emitf(e, "    if (H->add_local(ctx, &sf->var_buf[%u], stk%d)) goto qn_exception_%d;\n",
             i->operands[0], i->depth - 1, qn_emit_exception(e, i->depth - 1));
    return 0;
}
