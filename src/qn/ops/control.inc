static uint8_t *qn_op_bytecode(JSStackFrame *sf)
{
    return JS_VALUE_GET_OBJ(sf->cur_func)->u.func.function_bytecode->byte_code_buf;
}

static void qn_op_free_value(JSContext *ctx, JSValue value)
{
    JS_FreeValue(ctx, value);
}

/* OP_if_true/false (including short forms) consume the condition. */
static int qn_op_to_bool_free(JSContext *ctx, JSValue value)
{
    if ((uint32_t)JS_VALUE_GET_TAG(value) <= JS_TAG_UNDEFINED)
        return JS_VALUE_GET_INT(value);
    return JS_ToBoolFree(ctx, value);
}

/* Like OP_goto and OP_if*, poll for either direction, on every execution. */
static int qn_op_poll(JSContext *ctx)
{
    return js_poll_interrupts(ctx);
}
