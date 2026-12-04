#include "qn_emit_core.h"

static int qn_lower_goto(void *opaque)
{
    QnEmitter *e = opaque;
    int target_pc = qn_emit_target_pc(e);
    const QnInstruction *i = qn_emit_insn(e);
    qn_emitf(e, "    sf->cur_pc = qn_bytecode + %d;\n"
             "    if (H->poll(ctx)) goto qn_exception_%d;\n"
             "    goto qn_b%d;\n",
             target_pc ? target_pc : 1, qn_emit_exception(e, i->depth),
             qn_emit_target_block(e));
    return 0;
}

QN_REGISTER_OP(OP_goto, qn_emit_goto) { return qn_lower_goto(opaque); }
QN_REGISTER_OP(OP_goto16, qn_emit_goto16) { return qn_lower_goto(opaque); }
QN_REGISTER_OP(OP_goto8, qn_emit_goto8) { return qn_lower_goto(opaque); }

static int qn_lower_conditional(void *opaque)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    int target_pc = qn_emit_target_pc(e);
    int cond = i->depth - 1;
    bool on_false = i->opcode == QN_OP_if_false || i->opcode == QN_OP_if_false8;

    qn_emit_pc(e);
    qn_emitf(e, "    {\n"
             "        int taken = %sH->to_bool_free(ctx, stk%d);\n"
             "        sf->cur_pc = qn_bytecode + (taken ? %d : %d);\n"
             "        if (H->poll(ctx)) goto qn_exception_%d;\n"
             "        if (taken) goto qn_b%d;\n"
             "    }\n",
             on_false ? "!" : "", cond, target_pc ? target_pc : 1, qn_emit_next_pc(e),
             qn_emit_exception(e, cond), qn_emit_target_block(e));
    return 0;
}

QN_REGISTER_OP(OP_if_true, qn_emit_if_true) { return qn_lower_conditional(opaque); }
QN_REGISTER_OP(OP_if_true8, qn_emit_if_true8) { return qn_lower_conditional(opaque); }
QN_REGISTER_OP(OP_if_false, qn_emit_if_false) { return qn_lower_conditional(opaque); }
QN_REGISTER_OP(OP_if_false8, qn_emit_if_false8) { return qn_lower_conditional(opaque); }

QN_REGISTER_OP(OP_drop, qn_emit_drop)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    qn_emit_pc(e);
    qn_emitf(e, "    H->free_value(ctx, stk%d);\n", i->depth - 1);
    return 0;
}

static int qn_lower_return(void *opaque)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    if (i->depth_out != 0)
        return -1; /* No residual operand cleanup on a normal return in C1. */
    if (i->opcode == QN_OP_return)
        qn_emitf(e, "    return stk%d;\n", i->depth - 1);
    else
        qn_emitf(e, "    return QN_UNDEFINED;\n");
    return 0;
}

QN_REGISTER_OP(OP_return, qn_emit_return) { return qn_lower_return(opaque); }
QN_REGISTER_OP(OP_return_undef, qn_emit_return_undef) { return qn_lower_return(opaque); }
