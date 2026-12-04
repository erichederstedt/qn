/* Both numeric fast paths own only immediates. The slow helpers consume
 * both operands on success/error and clear their inputs on error. */
static JSValue qn_op_add(JSContext *ctx, JSValue lhs, JSValue rhs)
{
    if (likely(JS_VALUE_IS_BOTH_INT(lhs, rhs))) {
        int64_t n = (int64_t)JS_VALUE_GET_INT(lhs) + JS_VALUE_GET_INT(rhs);
        return n < INT32_MIN || n > INT32_MAX ? js_float64(n) : js_int32(n);
    }
    if (JS_VALUE_IS_BOTH_FLOAT(lhs, rhs)) {
        JSValue result;
        JS_X87_FPCW_SAVE_AND_ADJUST(fpcw);
        result = js_float64(JS_VALUE_GET_FLOAT64(lhs) + JS_VALUE_GET_FLOAT64(rhs));
        JS_X87_FPCW_RESTORE(fpcw);
        return result;
    }
    if (JS_TAG_IS_FLOAT64(JS_VALUE_GET_TAG(lhs)) || JS_TAG_IS_FLOAT64(JS_VALUE_GET_TAG(rhs))) {
        double d1, d2;
        if (js_arith_to_float64(lhs, &d1) && js_arith_to_float64(rhs, &d2)) {
            JSValue result;
            JS_X87_FPCW_SAVE_AND_ADJUST(fpcw);
            result = js_float64(d1 + d2);
            JS_X87_FPCW_RESTORE(fpcw);
            return result;
        }
    }
    JSValue ops[2] = { lhs, rhs };
    return js_add_slow(ctx, ops + 2) ? JS_EXCEPTION : ops[0];
}

static JSValue qn_op_sub(JSContext *ctx, JSValue lhs, JSValue rhs)
{
    if (likely(JS_VALUE_IS_BOTH_INT(lhs, rhs))) {
        int64_t n = (int64_t)JS_VALUE_GET_INT(lhs) - JS_VALUE_GET_INT(rhs);
        return (int)n != n ? __JS_NewFloat64((double)n) : js_int32(n);
    }
    if (JS_VALUE_IS_BOTH_FLOAT(lhs, rhs)) {
        JSValue result;
        JS_X87_FPCW_SAVE_AND_ADJUST(fpcw);
        result = js_float64(JS_VALUE_GET_FLOAT64(lhs) - JS_VALUE_GET_FLOAT64(rhs));
        JS_X87_FPCW_RESTORE(fpcw);
        return result;
    }
    if (JS_TAG_IS_FLOAT64(JS_VALUE_GET_TAG(lhs)) || JS_TAG_IS_FLOAT64(JS_VALUE_GET_TAG(rhs))) {
        double d1, d2;
        if (js_arith_to_float64(lhs, &d1) && js_arith_to_float64(rhs, &d2)) {
            JSValue result;
            JS_X87_FPCW_SAVE_AND_ADJUST(fpcw);
            result = js_float64(d1 - d2);
            JS_X87_FPCW_RESTORE(fpcw);
            return result;
        }
    }
    JSValue ops[2] = { lhs, rhs };
    return js_binary_arith_slow(ctx, ops + 2, OP_sub) ? JS_EXCEPTION : ops[0];
}

static JSValue qn_op_lt(JSContext *ctx, JSValue lhs, JSValue rhs)
{
    if (likely(JS_VALUE_IS_BOTH_INT(lhs, rhs)))
        return js_bool(JS_VALUE_GET_INT(lhs) < JS_VALUE_GET_INT(rhs));
    JSValue ops[2] = { lhs, rhs };
    return js_relational_slow(ctx, ops + 2, OP_lt) ? JS_EXCEPTION : ops[0];
}

/* OP_add_loc consumes rhs even on error. Borrow the real local slot.
 * The string branch reads *pv again AFTER conversion, just like the VM. */
static int qn_op_add_local(JSContext *ctx, JSValue *pv, JSValue rhs)
{
    if (likely(JS_VALUE_IS_BOTH_INT(*pv, rhs))) {
        int64_t n = (int64_t)JS_VALUE_GET_INT(*pv) + JS_VALUE_GET_INT(rhs);
        *pv = (int)n != n ? __JS_NewFloat64((double)n) : js_int32(n);
    } else if (JS_VALUE_GET_TAG(*pv) == JS_TAG_STRING) {
        rhs = JS_ToPrimitiveFree(ctx, rhs, HINT_NONE);
        if (JS_IsException(rhs))
            return -1;
        rhs = JS_ConcatString(ctx, js_dup(*pv), rhs);
        if (JS_IsException(rhs))
            return -1;
        set_value(ctx, pv, rhs);
    } else {
        JSValue ops[2] = { js_dup(*pv), rhs };
        if (js_add_slow(ctx, ops + 2))
            return -1;
        set_value(ctx, pv, ops[0]);
    }
    return 0;
}
