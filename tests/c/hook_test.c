#ifdef NDEBUG
#undef NDEBUG
#endif

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "qn.h"

#ifndef ENABLE_DUMPS
#error "hook_test requires ENABLE_DUMPS for genuine leak reporting"
#endif

/* Internal frame/closure interoperability test: include the real engine rather
 * than duplicating private layouts or exporting js_closure solely for a test. */
#include "../../third_party/quickjs-ng/quickjs.c"

static int normal_calls;
static int exceptional_calls;
static int stack_calls;
static JSObject *expected_receiver;

static int find_local(JSContext *ctx, JSFunctionBytecode *b, const char *wanted)
{
    char name[ATOM_GET_STR_BUF_SIZE];
    int i;
    for (i = 0; i < b->var_count; i++) {
        JS_AtomGetStr(ctx, name, sizeof(name), b->vardefs[b->arg_count + i].var_name);
        if (!strcmp(name, wanted))
            return i;
    }
    return -1;
}

static JSValue make_observing_closure(JSContext *ctx, JSStackFrame *sf,
                                      const char *child_name,
                                      const char *final_value)
{
    JSObject *p = JS_VALUE_GET_OBJ(sf->cur_func);
    JSFunctionBytecode *b = p->u.func.function_bytecode;
    char name[ATOM_GET_STR_BUF_SIZE];
    const char *text;
    JSValue closure = JS_EXCEPTION;
    int local = find_local(ctx, b, "captured");
    int i;

    if (local < 0)
        return JS_ThrowInternalError(ctx, "hook_test: captured local not found");
    set_value(ctx, &sf->var_buf[local], JS_NewString(ctx, "before"));
    text = JS_ToCString(ctx, sf->var_buf[local]);
    if (!text)
        return JS_EXCEPTION;
    if (strcmp(text, "before")) {
        JS_FreeCString(ctx, text);
        return JS_ThrowInternalError(ctx, "hook_test: var_buf read mismatch");
    }
    JS_FreeCString(ctx, text);

    for (i = 0; i < b->cpool_count; i++) {
        if (JS_VALUE_GET_TAG(b->cpool[i]) != JS_TAG_FUNCTION_BYTECODE)
            continue;
        JSFunctionBytecode *child = JS_VALUE_GET_PTR(b->cpool[i]);
        JS_AtomGetStr(ctx, name, sizeof(name), child->func_name);
        if (strcmp(name, child_name))
            continue;
        closure = js_closure(ctx, js_dup(b->cpool[i]), p->u.func.var_refs, sf);
        break;
    }
    if (JS_IsException(closure))
        return JS_ThrowInternalError(ctx, "hook_test: child closure not created");

    /* The closure already holds an open JSVarRef to this exact var_buf slot. */
    set_value(ctx, &sf->var_buf[local], JS_NewString(ctx, final_value));
    return closure;
}

static JSValue normal_entry(JSContext *ctx, JSStackFrame *sf,
                            JSValueConst this_obj, JSValueConst new_target,
                            int argc, JSValueConst *argv, int flags)
{
    normal_calls++;
    if (argc != 2 || sf->arg_count != 2 ||
        JS_VALUE_GET_TAG(argv[0]) != JS_TAG_INT || JS_VALUE_GET_INT(argv[0]) != 19 ||
        JS_VALUE_GET_TAG(argv[1]) != JS_TAG_INT || JS_VALUE_GET_INT(argv[1]) != 23 ||
        JS_VALUE_GET_INT(sf->arg_buf[0]) != 19 || JS_VALUE_GET_INT(sf->arg_buf[1]) != 23)
        return JS_ThrowInternalError(ctx, "hook_test: native argument mismatch");
    if (JS_VALUE_GET_TAG(this_obj) != JS_TAG_OBJECT ||
        JS_VALUE_GET_OBJ(this_obj) != expected_receiver ||
        !JS_IsUndefined(new_target) || (flags & JS_CALL_FLAG_CONSTRUCTOR))
        return JS_ThrowInternalError(ctx, "hook_test: native this/new_target/flags mismatch");
    return make_observing_closure(ctx, sf, "readCaptured", "after");
}

static JSValue exceptional_entry(JSContext *ctx, JSStackFrame *sf,
                                 JSValueConst this_obj, JSValueConst new_target,
                                 int argc, JSValueConst *argv, int flags)
{
    JSValue closure, global;
    (void)this_obj;
    (void)new_target;
    (void)argc;
    (void)argv;
    (void)flags;
    exceptional_calls++;
    closure = make_observing_closure(ctx, sf, "readExceptional", "exception-after");
    if (JS_IsException(closure))
        return JS_EXCEPTION;
    global = JS_GetGlobalObject(ctx);
    if (JS_SetPropertyStr(ctx, global, "savedClosure", closure) < 0) {
        JS_FreeValue(ctx, global);
        return JS_EXCEPTION;
    }
    JS_FreeValue(ctx, global);
    return JS_ThrowTypeError(ctx, "hook_test expected native exception");
}

static JSValue stack_entry(JSContext *ctx, JSStackFrame *sf,
                           JSValueConst this_obj, JSValueConst new_target,
                           int argc, JSValueConst *argv, int flags)
{
    JSObject *p = JS_VALUE_GET_OBJ(sf->cur_func);
    JSFunctionBytecode *b = p->u.func.function_bytecode;
    JSValue global, child, result;
    (void)this_obj;
    (void)new_target;
    (void)argc;
    (void)argv;
    (void)flags;
    stack_calls++;

    /* Entry PC denotes byte offset zero after the backtrace's conventional
     * `cur_pc - byte_code_buf - 1` adjustment. */
    if (!sf->cur_pc || sf->cur_pc != b->byte_code_buf + 1)
        return JS_ThrowInternalError(ctx, "hook_test: invalid native entry PC");

    global = JS_GetGlobalObject(ctx);
    child = JS_GetPropertyStr(ctx, global, "interpretedStackChild");
    if (JS_IsException(child)) {
        JS_FreeValue(ctx, global);
        return JS_EXCEPTION;
    }
    result = JS_Call(ctx, child, JS_UNDEFINED, 0, NULL);
    JS_FreeValue(ctx, child);
    JS_FreeValue(ctx, global);
    return result;
}

static JSValue eval_value(JSContext *ctx, const char *source)
{
    return JS_Eval(ctx, source, strlen(source), "<hook_test>", JS_EVAL_TYPE_GLOBAL);
}

static void check_string(JSContext *ctx, JSValue value, const char *expected)
{
    const char *text = JS_ToCString(ctx, value);
    assert(text != NULL);
    assert(!strcmp(text, expected));
    JS_FreeCString(ctx, text);
}

static int anonymous_strict_test(void)
{
    JSRuntime *rt;
    JSContext *ctx;
    JSObject *p;
    JSFunctionBytecode *b;
    JSValue anonymous, ret_val = JS_UNDEFINED;
    JSValue thrown;
    const char *text;

    /* interp mode lets eval create a real anonymous function under strict
     * policy.  Plain anonymous functions use JS_ATOM_NULL (already handled);
     * replace that atom with the distinct empty-string atom from the finding. */
    assert(qn_policy_init() == 0);
    rt = JS_NewRuntime();
    assert(rt != NULL);
    JS_SetDumpFlags(rt, JS_ABORT_ON_LEAKS);
    assert(JS_GetDumpFlags(rt) & JS_ABORT_ON_LEAKS);
    ctx = JS_NewContext(rt);
    assert(ctx != NULL);
    anonymous = JS_Eval(ctx, "(function () {})", strlen("(function () {})"),
                        "<anonymous_test>", JS_EVAL_TYPE_GLOBAL);
    assert(!JS_IsException(anonymous));
    p = JS_VALUE_GET_OBJ(anonymous);
    b = p->u.func.function_bytecode;
    if (b->func_name != JS_ATOM_NULL)
        JS_FreeAtom(ctx, b->func_name);
    b->func_name = JS_DupAtom(ctx, JS_ATOM_empty_string);
    text = JS_AtomToCString(ctx, b->func_name);
    assert(text != NULL && *text == '\0');
    JS_FreeCString(ctx, text);

    assert(qn_strict_fallback(ctx, b, "no_native", &ret_val) == 1);
    assert(JS_IsException(ret_val));
    thrown = JS_GetException(ctx);
    assert(JS_IsError(thrown));
    text = JS_ToCString(ctx, thrown);
    assert(text != NULL);
    assert(strstr(text, "qn strict fallback: <anonymous> (no_native)") != NULL);
    assert(strstr(text, "qn strict fallback:  (no_native)") == NULL);
    JS_FreeCString(ctx, text);
    JS_FreeValue(ctx, thrown);
    JS_FreeValue(ctx, anonymous);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    puts("hook_test: anonymous strict fallback and leaks: PASS");
    return 0;
}

static void seed_near_saturation(JSValueConst func)
{
    JSObject *p = JS_VALUE_GET_OBJ(func);
    JSFunctionBytecode *b = p->u.func.function_bytecode;

    /* Next call reaches 0x7ffffffe (still below the native threshold); the
     * following call reaches 0x7fffffff and must enter native code. */
    b->qn_state = (b->qn_state & QN_STATE_COMPILED) | (QN_STATE_COUNT_MASK - 2);
}

int main(int argc, char **argv)
{
    int max_threshold_mode = argc == 2 && !strcmp(argv[1], "max-threshold");
    int threshold_mode = max_threshold_mode ||
                         (argc == 2 && !strcmp(argv[1], "threshold"));
    int anonymous_mode = argc == 2 && !strcmp(argv[1], "anonymous");
    const char *threshold = max_threshold_mode ? "2147483646" :
                            threshold_mode ? "1" : "0";
    JSRuntime *rt;
    JSContext *ctx;
    JSValue subject, receiver, args[2], closure, observed;
    JSValue exceptional, thrown, global, saved;
    JSValue generator, generator_obj, next, iteration, value;
    JSObject *p;
    JSFunctionBytecode *b;

    assert(argc == 1 || threshold_mode || anonymous_mode);
    (void)threshold;
#ifdef _WIN32
    _putenv(anonymous_mode ? "QN_MODE=interp" : "QN_MODE=mem");
    _putenv(max_threshold_mode ? "QN_THRESHOLD=2147483646" :
            threshold_mode ? "QN_THRESHOLD=1" : "QN_THRESHOLD=0");
    _putenv("QN_STATS=0");
    _putenv(anonymous_mode ? "QN_STRICT=1" : "QN_STRICT=0");
#else
    setenv("QN_MODE", anonymous_mode ? "interp" : "mem", 1);
    setenv("QN_THRESHOLD", threshold, 1);
    setenv("QN_STATS", "0", 1);
    setenv("QN_STRICT", anonymous_mode ? "1" : "0", 1);
#endif

    if (anonymous_mode)
        return anonymous_strict_test();

    {
        size_t nop_count = 0;
        QnEmitOpcode *nop_emit = NULL;

        assert(QN_DUMMY_OPS_FAMILY_REGISTERED == 1);
        for (size_t i = 0; i < qn_opcode_dispatch_count; i++) {
            if (!strcmp(qn_opcode_dispatch[i].opcode, "OP_nop")) {
                nop_count++;
                nop_emit = qn_opcode_dispatch[i].emit;
            }
        }
        assert(nop_count == 1);
        assert(nop_emit == qn_emit_dummy_nop);
        assert(nop_emit(NULL) == 0);
    }

    rt = JS_NewRuntime();
    assert(rt != NULL);
    JS_SetDumpFlags(rt, JS_ABORT_ON_LEAKS);
    assert(JS_GetDumpFlags(rt) & JS_ABORT_ON_LEAKS);
    ctx = JS_NewContext(rt);
    assert(ctx != NULL);

    subject = eval_value(ctx,
        "(function subject(a, b) {"
        "  var captured;"
        "  return function readCaptured() { return captured; };"
        "})");
    assert(!JS_IsException(subject));
    assert(qn_set_native(ctx, subject, normal_entry) == 0);
    if (max_threshold_mode)
        seed_near_saturation(subject);
    receiver = JS_NewObject(ctx);
    expected_receiver = JS_VALUE_GET_OBJ(receiver);
    args[0] = JS_NewInt32(ctx, 19);
    args[1] = JS_NewInt32(ctx, 23);
    closure = JS_Call(ctx, subject, receiver, 2, vc(args));
    assert(!JS_IsException(closure));
    if (threshold_mode) {
        assert(normal_calls == 0);
        observed = JS_Call(ctx, closure, JS_UNDEFINED, 0, NULL);
        assert(JS_IsUndefined(observed));
        JS_FreeValue(ctx, closure);
        closure = JS_Call(ctx, subject, receiver, 2, vc(args));
        assert(!JS_IsException(closure));
    }
    assert(normal_calls == 1);
    observed = JS_Call(ctx, closure, JS_UNDEFINED, 0, NULL);
    assert(!JS_IsException(observed));
    check_string(ctx, observed, "after");
    JS_FreeValue(ctx, observed);
    JS_FreeValue(ctx, closure);
    JS_FreeValue(ctx, receiver);
    JS_FreeValue(ctx, subject);

    exceptional = eval_value(ctx,
        "(function exceptional() {"
        "  var captured;"
        "  return function readExceptional() { return captured; };"
        "})");
    assert(!JS_IsException(exceptional));
    assert(qn_set_native(ctx, exceptional, exceptional_entry) == 0);
    if (max_threshold_mode)
        seed_near_saturation(exceptional);
    thrown = JS_Call(ctx, exceptional, JS_UNDEFINED, 0, NULL);
    if (threshold_mode) {
        assert(!JS_IsException(thrown));
        assert(exceptional_calls == 0);
        JS_FreeValue(ctx, thrown);
        thrown = JS_Call(ctx, exceptional, JS_UNDEFINED, 0, NULL);
    }
    assert(JS_IsException(thrown));
    assert(exceptional_calls == 1);
    thrown = JS_GetException(ctx);
    assert(JS_IsError(thrown));
    JS_FreeValue(ctx, thrown);

    global = JS_GetGlobalObject(ctx);
    saved = JS_GetPropertyStr(ctx, global, "savedClosure");
    assert(!JS_IsException(saved));
    observed = JS_Call(ctx, saved, JS_UNDEFINED, 0, NULL);
    assert(!JS_IsException(observed));
    check_string(ctx, observed, "exception-after");
    JS_FreeValue(ctx, observed);
    JS_FreeValue(ctx, saved);
    {
        JSAtom saved_atom = JS_NewAtom(ctx, "savedClosure");
        assert(saved_atom != JS_ATOM_NULL);
        assert(JS_DeleteProperty(ctx, global, saved_atom, 0) >= 0);
        JS_FreeAtom(ctx, saved_atom);
    }
    JS_FreeValue(ctx, global);
    JS_FreeValue(ctx, exceptional);

    /* A nested interpreted Error must see a real source-backed native parent,
     * both while prepareStackTrace runs and in its returned CallSite data. */
    observed = eval_value(ctx,
        "Error.prepareStackTrace = function(error, frames) {"
        "  return frames.map(function(frame) {"
        "    return { name: frame.getFunctionName(), file: frame.getFileName(),"
        "             line: frame.getLineNumber(), column: frame.getColumnNumber(),"
        "             native: frame.isNative() };"
        "  });"
        "};"
        "globalThis.interpretedStackChild = function interpretedStackChild() {"
        "  return new Error('nested').stack;"
        "};"
        "globalThis.nativeStackParent = function nativeStackParent() { return null; };");
    assert(!JS_IsException(observed));
    JS_FreeValue(ctx, observed);
    global = JS_GetGlobalObject(ctx);
    subject = JS_GetPropertyStr(ctx, global, "nativeStackParent");
    JS_FreeValue(ctx, global);
    assert(!JS_IsException(subject));
    assert(qn_set_native(ctx, subject, stack_entry) == 0);
    if (max_threshold_mode)
        seed_near_saturation(subject);
    closure = JS_Call(ctx, subject, JS_UNDEFINED, 0, NULL);
    if (threshold_mode) {
        assert(!JS_IsException(closure));
        assert(JS_IsNull(closure));
        assert(stack_calls == 0);
        JS_FreeValue(ctx, closure);
        closure = JS_Call(ctx, subject, JS_UNDEFINED, 0, NULL);
    }
    assert(!JS_IsException(closure));
    assert(stack_calls == 1);
    global = JS_GetGlobalObject(ctx);
    assert(JS_SetPropertyStr(ctx, global, "stackFrames", closure) >= 0);
    JS_FreeValue(ctx, global);
    JS_FreeValue(ctx, subject);

    observed = eval_value(ctx,
        "(function() {"
        "  const parent = stackFrames.find(f => f.name === 'nativeStackParent');"
        "  const child = stackFrames.find(f => f.name === 'interpretedStackChild');"
        "  if (!parent || !child) return 'missing native or interpreted frame';"
        "  if (parent.native || parent.file !== '<hook_test>' ||"
        "      parent.line !== 1 || parent.column < 1) return 'invalid native source';"
        "  if (child.native || child.file !== '<hook_test>' ||"
        "      child.line !== 1 || child.column < 1) return 'invalid child source';"
        "  return 'ok';"
        "})()");
    assert(!JS_IsException(observed));
    check_string(ctx, observed, "ok");
    JS_FreeValue(ctx, observed);

    /* Even a deliberately attached pointer must not run on generator resume. */
    generator = eval_value(ctx, "(function* generatorProbe() { yield 42; })");
    assert(!JS_IsException(generator));
    p = JS_VALUE_GET_OBJ(generator);
    assert(p->class_id == JS_CLASS_GENERATOR_FUNCTION);
    b = p->u.func.function_bytecode;
    b->qn_native = (void *)normal_entry;
    b->qn_state = (b->qn_state & QN_STATE_COMPILED) | QN_STATE_COUNT_MASK;
    generator_obj = JS_Call(ctx, generator, JS_UNDEFINED, 0, NULL);
    assert(!JS_IsException(generator_obj));
    next = JS_GetPropertyStr(ctx, generator_obj, "next");
    assert(!JS_IsException(next));
    iteration = JS_Call(ctx, next, generator_obj, 0, NULL);
    assert(!JS_IsException(iteration));
    value = JS_GetPropertyStr(ctx, iteration, "value");
    assert(JS_VALUE_GET_TAG(value) == JS_TAG_INT && JS_VALUE_GET_INT(value) == 42);
    assert(normal_calls == 1);
    JS_FreeValue(ctx, value);
    JS_FreeValue(ctx, iteration);
    JS_FreeValue(ctx, next);
    JS_FreeValue(ctx, generator_obj);
    JS_FreeValue(ctx, generator);

    JS_FreeContext(ctx);
    JS_FreeRuntime(rt); /* JS_ABORT_ON_LEAKS proves object/atom/string/allocation cleanup. */
    puts("hook_test: native ABI/PC, nested stacks, var_buf closures, teardown, generator fallback, registry and leaks: PASS");
    return 0;
}
