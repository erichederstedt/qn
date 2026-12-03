/* Included at the end of quickjs.c so this bridge can use engine internals. */

#include "qn_decode_engine.inc"

#define QN_STATE_COUNT_MASK UINT32_C(0x7fffffff)
#define QN_STATE_COMPILED   UINT32_C(0x80000000)

int qn_set_native(JSContext *ctx, JSValueConst func_obj, QnEntry *entry)
{
    JSObject *p;
    JSFunctionBytecode *b;

    if (JS_VALUE_GET_TAG(func_obj) != JS_TAG_OBJECT) {
        JS_ThrowTypeError(ctx, "qn native target is not a bytecode function");
        return -1;
    }
    p = JS_VALUE_GET_OBJ(func_obj);
    if (p->class_id != JS_CLASS_BYTECODE_FUNCTION) {
        JS_ThrowTypeError(ctx, "qn native target is not a bytecode function");
        return -1;
    }
    b = p->u.func.function_bytecode;
    if (entry && !(b->qn_state & QN_STATE_COMPILED)) {
        b->qn_state |= QN_STATE_COMPILED;
        qn_policy_note_compiled();
    }
    /* QN_STATE_COMPILED is sticky: compiled_functions counts each bytecode
     * object at most once, including across entry replacement/removal. */
    b->qn_native = (void *)entry;
    return 0;
}

static int qn_strict_fallback(JSContext *ctx, JSFunctionBytecode *b,
                              const char *reason, JSValue *ret_val)
{
    const char *name;
    if (!qn_policy_strict_enabled())
        return 0;
    name = JS_AtomToCString(ctx, b->func_name);
    *ret_val = JS_ThrowInternalError(ctx, "qn strict fallback: %s (%s)",
                                     name && *name ? name : "<anonymous>", reason);
    JS_FreeCString(ctx, name);
    return 1;
}

int qn_try_native(JSContext *ctx, JSFunctionBytecode *b,
                  JSStackFrame *sf, JSValueConst this_obj,
                  JSValueConst new_target, int argc, JSValueConst *argv,
                  int flags, JSValue *ret_val)
{
    QnEntry *entry;
    uint32_t calls;

    if (qn_policy_init()) {
        qn_policy_note_fallback("invalid_mode");
        *ret_val = JS_ThrowInternalError(ctx, "qn: invalid native policy configuration");
        return 1;
    }
    qn_decode_dump_on_call(ctx, b);
    if (qn_policy_mode() == QN_MODE_INTERP)
        return 0;

    /* The non-object JS_CALL_FLAG_GENERATOR resume branch jumps directly to
     * restart before reaching this bridge.  Keep this check as an invariant
     * for initial calls and future engine refactors through Phase G. */
    if (b->func_kind != JS_FUNC_NORMAL || (flags & JS_CALL_FLAG_GENERATOR)) {
        qn_policy_note_fallback("generator");
        return qn_strict_fallback(ctx, b, "generator", ret_val);
    }

    calls = b->qn_state & QN_STATE_COUNT_MASK;
    if (calls != QN_STATE_COUNT_MASK)
        calls++;
    b->qn_state = (b->qn_state & ~QN_STATE_COUNT_MASK) | calls;

    entry = (QnEntry *)b->qn_native;
    if (!entry) {
        qn_policy_note_fallback("no_native");
        return qn_strict_fallback(ctx, b, "no_native", ret_val);
    }
    if (calls <= qn_policy_threshold()) {
        qn_policy_note_fallback("threshold");
        return qn_strict_fallback(ctx, b, "threshold", ret_val);
    }

    /* A bytecode function always has at least its return opcode.  Point just
     * past byte offset 0 so both backtrace implementations' `cur_pc - buf - 1`
     * arithmetic yields the valid entry position 0.  Generated entries may
     * replace this with a more precise PC before any throwing/helper call. */
    sf->cur_pc = b->byte_code_buf + 1;
    *ret_val = entry(ctx, sf, this_obj, new_target, argc, argv, flags);
    qn_policy_note_native_call(JS_IsException(*ret_val));
    return 1;
}
