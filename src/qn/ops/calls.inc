/* OP_call[0..3]: call with no receiver/new.target and without COPY_ARGV.
 * The callee borrows fn and may replace the mutable argv slots. We own fn
 * and the current argv values on both exits, not the pre-call copies. */
static JSValue qn_op_call(JSContext *ctx, JSValue fn, int argc, JSValue *argv)
{
    JSValue result = JS_CallInternal(ctx, fn, JS_UNDEFINED, JS_UNDEFINED,
                                     argc, vc(argv), 0);
    int i;
    if (unlikely(JS_IsException(result))) {
        /* Interpreter exception cleanup walks the operands top-down. */
        for (i = argc - 1; i >= 0; i--)
            JS_FreeValue(ctx, argv[i]);
        JS_FreeValue(ctx, fn);
    } else {
        JS_FreeValue(ctx, fn);
        for (i = 0; i < argc; i++)
            JS_FreeValue(ctx, argv[i]);
    }
    return result;
}
