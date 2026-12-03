/* Read-only adapter, included by qn_glue.inc in the actual engine TU. */
#include "qn_decode.h"
#include <stdatomic.h>

/* Both enums expand the same DEF entries. Check the boundary where QuickJS
 * overlays temporary opcodes as well as the final count. */
_Static_assert((int)QN_OP_nop == (int)OP_nop &&
               (int)QN_OP_push_minus1 == (int)OP_TEMP_START, "final opcode numbering");
_Static_assert((int)QN_OP_COUNT == (int)OP_COUNT, "final opcode count");
_Static_assert(QN_MAX_STACK == JS_STACK_SIZE_MAX, "stack limit");

int qn_decode_bytecode(const JSFunctionBytecode *b, QnDecoded *out, QnDecodeError *error)
{
    QnBytecodeView view;
    if (!b)
        return qn_decode(NULL, out, error);
    view = (QnBytecodeView){
        .bytes = b->byte_code_buf,
        .byte_count = b->byte_code_len,
        .stack_size = b->stack_size,
        .local_count = b->var_count,
        .arg_count = b->arg_count,
        .closure_count = b->closure_var_count,
        .constant_count = b->cpool_count,
        .resumable = b->func_kind != JS_FUNC_NORMAL,
    };
    return qn_decode(&view, out, error);
}

static const char *qn_bytecode_name(JSContext *ctx, const JSFunctionBytecode *b,
                                   char name[ATOM_GET_STR_BUF_SIZE])
{
    if (b->func_name != JS_ATOM_NULL) {
        JS_AtomGetStr(ctx, name, ATOM_GET_STR_BUF_SIZE, b->func_name);
        if (*name)
            return name;
    }
    return "<anonymous>";
}

static int qn_walk_bytecode(JSContext *ctx, const JSFunctionBytecode *b, int nesting,
                            QnDecodeVisitor *visitor, void *opaque)
{
    char name[ATOM_GET_STR_BUF_SIZE];
    QnDecoded analysis;
    QnDecodeError error;
    int i, result;

    if (nesting >= 512 || js_check_stack_overflow(ctx->rt, 0)) {
        error = (QnDecodeError){
            QN_DECODE_TREE_LIMIT, -1, -1, "cannot visit the remaining constant-pool subtree",
        };
        visitor(opaque, qn_bytecode_name(ctx, b, name), nesting, NULL, &error);
        return -1;
    }
    result = qn_decode_bytecode(b, &analysis, &error);
    visitor(opaque, qn_bytecode_name(ctx, b, name), nesting,
            result ? NULL : &analysis, result ? &error : NULL);
    qn_decode_free(&analysis);
    for (i = 0; i < b->cpool_count; i++) {
        JSValueConst val = b->cpool[i];
        if (JS_VALUE_GET_TAG(val) == JS_TAG_FUNCTION_BYTECODE &&
            qn_walk_bytecode(ctx, (const JSFunctionBytecode *)JS_VALUE_GET_PTR(val),
                             nesting + 1, visitor, opaque))
            result = -1;
    }
    return result;
}

int qn_decode_compiled(JSContext *ctx, JSValueConst compiled,
                       QnDecodeVisitor *visitor, void *opaque)
{
    if (!ctx || !visitor)
        return -1;
    if (JS_VALUE_GET_TAG(compiled) == JS_TAG_MODULE) {
        const JSModuleDef *m = (const JSModuleDef *)JS_VALUE_GET_PTR(compiled);
        compiled = m->func_obj;
    }
    if (JS_VALUE_GET_TAG(compiled) != JS_TAG_FUNCTION_BYTECODE)
        return -1;
    return qn_walk_bytecode(ctx, (const JSFunctionBytecode *)JS_VALUE_GET_PTR(compiled),
                            0, visitor, opaque);
}

/* Deliberately independent of native policy. In the opt-in path only, print
 * diagnostics for each call without throwing or touching the engine stack,
 * bytecode state, pending exception, or refcounts. */
static void qn_decode_dump_on_call(JSContext *ctx, const JSFunctionBytecode *b)
{
    static atomic_int enabled; /* 0 uninitialized; 1 disabled; 2 enabled */
    int state = atomic_load_explicit(&enabled, memory_order_relaxed);
    if (!state) {
        const char *value = getenv("QN_DUMP");
        state = value && !strcmp(value, "1") ? 2 : 1;
        atomic_store_explicit(&enabled, state, memory_order_relaxed);
    }
    if (state == 2) {
        char name[ATOM_GET_STR_BUF_SIZE];
        QnDecoded analysis;
        QnDecodeError error;
        fprintf(stderr, "qn dump (call): %s\n", qn_bytecode_name(ctx, b, name));
        if (qn_decode_bytecode(b, &analysis, &error)) {
            fprintf(stderr, "  rejected: %s pc=%d opcode=%d: %s\n",
                    qn_decode_reason_name(error.reason), error.pc, error.opcode, error.detail);
        } else {
            qn_decode_dump(stderr, &analysis);
        }
        qn_decode_free(&analysis);
    }
}
