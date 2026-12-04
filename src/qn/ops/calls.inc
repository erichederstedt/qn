/* OP_call[0..3]: call with no receiver/new.target and without COPY_ARGV.
 * The callee borrows fn and may replace the mutable argv slots. Consume fn
 * and the current argv on success; on error leave both to the caller, as
 * has_call_argc does before entering the engine's exception path. */
static JSValue qn_op_call(JSContext *ctx, JSValue fn, int argc, JSValue *argv)
{
    JSValue result = JS_CallInternal(ctx, fn, JS_UNDEFINED, JS_UNDEFINED,
                                     argc, vc(argv), 0);
    int i;
    if (unlikely(JS_IsException(result)))
        return result;
    JS_FreeValue(ctx, fn);
    for (i = 0; i < argc; i++)
        JS_FreeValue(ctx, argv[i]);
    return result;
}
