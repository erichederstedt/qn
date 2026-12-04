/* OP_push_const[8]: borrow the constant pool and duplicate its value. */
static JSValue qn_op_constant(JSStackFrame *sf, uint32_t index)
{
    JSFunctionBytecode *b = JS_VALUE_GET_OBJ(sf->cur_func)->u.func.function_bytecode;
    return js_dup(b->cpool[index]);
}
