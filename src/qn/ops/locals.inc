static JSValue qn_op_dup_value(JSValueConst value)
{
    return js_dup(value);
}

static void qn_op_set_value(JSContext *ctx, JSValue *dst, JSValue value)
{
    set_value(ctx, dst, value);
}
