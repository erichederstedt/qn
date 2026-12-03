#include "qn_emit_core.h"

static int qn_lower_call(void *opaque)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    int argc = (int)i->operands[0];
    int base = i->depth - argc - 1;
    int n;

    qn_emit_need_argv(e, argc ? argc : 1);
    /* Move ownership to the contiguous scratch buffer. The stale stack
     * inputs are not inspected again (including on the exception edge). */
    for (n = 0; n < argc; n++)
        qn_emitf(e, "    qn_argv[%d] = stk%d;\n", n, base + 1 + n);
    qn_emit_pc(e);
    qn_emitf(e, "    stk%d = H->call(ctx, stk%d, %d, qn_argv);\n"
             "    if (stk%d.tag == QN_TAG_EXCEPTION) goto qn_exception_%d;\n",
             base, base, argc, base, qn_emit_exception(e, base));
    return 0;
}

QN_REGISTER_OP(OP_call, qn_emit_call) { return qn_lower_call(opaque); }
QN_REGISTER_OP(OP_call0, qn_emit_call0) { return qn_lower_call(opaque); }
QN_REGISTER_OP(OP_call1, qn_emit_call1) { return qn_lower_call(opaque); }
QN_REGISTER_OP(OP_call2, qn_emit_call2) { return qn_lower_call(opaque); }
QN_REGISTER_OP(OP_call3, qn_emit_call3) { return qn_lower_call(opaque); }
