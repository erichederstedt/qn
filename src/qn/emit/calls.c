#include "qn_emit_core.h"

static int qn_lower_call(void *opaque)
{
    QnEmitter *e = opaque;
    const QnInstruction *i = qn_emit_insn(e);
    int argc = (int)i->operands[0];
    int base = i->depth - argc - 1;
    int n;

    qn_emit_need_argv(e, argc ? argc : 1);
    /* Move arguments to mutable scratch. Keep the callee until we know
     * whether this call consumed it. On error restack the *current* argv. */
    for (n = 0; n < argc; n++)
        qn_emitf(e, "    qn_argv[%d] = stk%d;\n", n, base + 1 + n);
    qn_emit_pc(e);
    qn_emitf(e, "    {\n"
             "        JSValue result = H->call(ctx, stk%d, %d, qn_argv);\n"
             "        if (result.tag == QN_TAG_EXCEPTION) {\n", base, argc);
    for (n = 0; n < argc; n++)
        qn_emitf(e, "            stk%d = qn_argv[%d];\n", base + 1 + n, n);
    qn_emitf(e, "            goto qn_exception_%d;\n"
             "        }\n"
             "        stk%d = result;\n"
             "    }\n", qn_emit_exception(e, i->depth), base);
    return 0;
}

QN_REGISTER_OP(OP_call, qn_emit_call) { return qn_lower_call(opaque); }
QN_REGISTER_OP(OP_call0, qn_emit_call0) { return qn_lower_call(opaque); }
QN_REGISTER_OP(OP_call1, qn_emit_call1) { return qn_lower_call(opaque); }
QN_REGISTER_OP(OP_call2, qn_emit_call2) { return qn_lower_call(opaque); }
QN_REGISTER_OP(OP_call3, qn_emit_call3) { return qn_lower_call(opaque); }
