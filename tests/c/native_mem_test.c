#ifdef NDEBUG
#undef NDEBUG
#endif

#include <assert.h>
#include <process.h>

#ifndef ENABLE_DUMPS
#error "native_mem_test needs QuickJS leak detection"
#endif

/* Access private bytecode identity and current frames without adding a public
 * test hook or executing a declaration wrapper under strict native policy. */
#include "../../third_party/quickjs-ng/quickjs.c"

typedef struct Probe {
    JSValue reenter;
    JSValue thrown;
    int calls;
    OPCodeEnum expected_op;
    void *retired_entry;
} Probe;

static JSContext *new_context(JSRuntime **rt)
{
    JSContext *ctx;
    *rt = JS_NewRuntime();
    assert(*rt);
    JS_SetDumpFlags(*rt, JS_ABORT_ON_LEAKS);
    assert(JS_GetDumpFlags(*rt) & JS_ABORT_ON_LEAKS);
    ctx = JS_NewContext(*rt);
    assert(ctx);
    return ctx;
}

static JSFunctionBytecode *bytecode(JSValueConst func)
{
    assert(JS_IsObject(func) && JS_VALUE_GET_OBJ(func)->class_id == JS_CLASS_BYTECODE_FUNCTION);
    return JS_VALUE_GET_OBJ(func)->u.func.function_bytecode;
}

static JSValue make_function(JSContext *ctx, const char *declaration)
{
    JSValue compiled = JS_Eval(ctx, declaration, strlen(declaration), "<native_mem_test>",
                               JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    JSFunctionBytecode *root;
    JSValue fn;
    assert(JS_VALUE_GET_TAG(compiled) == JS_TAG_FUNCTION_BYTECODE);
    root = JS_VALUE_GET_PTR(compiled);
    assert(root->cpool_count == 1 && JS_VALUE_GET_TAG(root->cpool[0]) == JS_TAG_FUNCTION_BYTECODE);
    assert(((JSFunctionBytecode *)JS_VALUE_GET_PTR(root->cpool[0]))->closure_var_count == 0);
    fn = js_closure(ctx, js_dup(root->cpool[0]), NULL, NULL);
    JS_FreeValue(ctx, compiled);
    assert(!JS_IsException(fn));
    return fn;
}

static JSValue call(JSContext *ctx, JSValueConst fn, int argc, JSValue *argv)
{
    return JS_Call(ctx, fn, JS_UNDEFINED, argc, vc(argv));
}

static void check_int(JSContext *ctx, JSValue actual, int expected)
{
    if (JS_IsException(actual)) {
        JSValue exc = JS_GetException(ctx);
        const char *msg = JS_ToCString(ctx, exc);
        fprintf(stderr, "expected %d, got exception: %s\n", expected, msg ? msg : "(unprintable)");
        JS_FreeCString(ctx, msg);
        JS_FreeValue(ctx, exc);
    }
    assert(JS_VALUE_GET_TAG(actual) == JS_TAG_INT && JS_VALUE_GET_INT(actual) == expected);
}

static void check_text(JSContext *ctx, JSValue actual, const char *expected)
{
    const char *text;
    assert(!JS_IsException(actual));
    text = JS_ToCString(ctx, actual);
    assert(text && !strcmp(text, expected));
    JS_FreeCString(ctx, text);
    JS_FreeValue(ctx, actual);
}

static DWORD memory_state(const void *address)
{
    MEMORY_BASIC_INFORMATION memory;
    assert(VirtualQuery(address, &memory, sizeof(memory)) == sizeof(memory));
    return memory.State;
}

static void *check_entry(JSValueConst fn)
{
    JSFunctionBytecode *b = bytecode(fn);
    assert(!b->qn_mem.rejection && !b->qn_mem.blocker_plus_one);
    if (qn_policy_mode() == QN_MODE_MEM) {
        assert(b->qn_mem.image && b->qn_native && (b->qn_state & QN_STATE_COMPILED));
        assert(memory_state(b->qn_native) == MEM_COMMIT);
    } else {
        assert(!b->qn_mem.image && !b->qn_native && !b->qn_state);
    }
    return b->qn_native;
}

static void check_site(JSContext *ctx, OPCodeEnum op)
{
    JSStackFrame *parent = ctx->rt->current_stack_frame->prev_frame;
    JSFunctionBytecode *b = bytecode(parent->cur_func);
    int offset;
    assert(parent->cur_pc);
    offset = (int)(parent->cur_pc - b->byte_code_buf) - qn_opcode_info(op)->size;
    assert(offset >= 0 && offset < b->byte_code_len);
    assert(b->byte_code_buf[offset] == op);
    check_entry(parent->cur_func);
}

static JSValue convert_or_throw(JSContext *ctx, JSValueConst this_val,
                                int argc, JSValueConst *argv)
{
    Probe *p = JS_GetContextOpaque(ctx);
    JSValue arg = js_int32(6);
    (void)this_val;
    (void)argc;
    (void)argv;
    p->calls++;
    check_site(ctx, p->expected_op);
    if (!JS_IsUndefined(p->thrown))
        return JS_Throw(ctx, js_dup(p->thrown));
    /* Cold reentry: the child must be compiled while the parent is on its
     * native stack. It would deadlock if a compiler lock spanned entry. */
    return call(ctx, p->reenter, 1, &arg);
}

static JSValue clear_active_entry(JSContext *ctx, JSValueConst this_val,
                                  int argc, JSValueConst *argv)
{
    Probe *p = JS_GetContextOpaque(ctx);
    JSValueConst fn = ctx->rt->current_stack_frame->prev_frame->cur_func;
    (void)this_val;
    (void)argc;
    (void)argv;
    check_site(ctx, OP_call2);
    p->retired_entry = check_entry(fn);
    assert(!qn_set_native(ctx, fn, NULL));
    assert(!bytecode(fn)->qn_native && !bytecode(fn)->qn_mem.image);
    if (p->retired_entry)
        assert(memory_state(p->retired_entry) == MEM_COMMIT);
    return js_int32(71);
}

static void check_thrown(JSContext *ctx, JSValue result, JSValueConst expected)
{
    JSValue exc;
    assert(JS_IsException(result));
    exc = JS_GetException(ctx);
    assert(JS_IsObject(exc) && JS_VALUE_GET_OBJ(exc) == JS_VALUE_GET_OBJ(expected));
    JS_FreeValue(ctx, exc);
}

static int interrupt_loop(JSContext *ctx, void *opaque)
{
    int *count = opaque;
    (*count)++;
    assert(ctx->rt->current_stack_frame);
    return 1;
}

static void positive(void)
{
    JSRuntime *rt;
    JSContext *ctx = new_context(&rt);
    JSValue f = make_function(ctx, "function f(a,b){return a+b}");
    JSValue loop = make_function(ctx, "function loop(n){var i=0;while(i<n){i=i+1}return i}");
    JSValue invoke = make_function(ctx, "function invoke(fn,x,y){return fn(x,y)+1}");
    JSValue replace = make_function(ctx, "function replace(a,b){a=b;return a}");
    JSValue delta = make_function(ctx, "function delta(a,b){return a-b}");
    JSValue augment = make_function(ctx, "function augment(a,b){var i=a;if(b){i=i+b}return i}");
    JSValue prefix = make_function(ctx, "function prefix(a,b,c){return a+(b+c)}");
    JSValue invoke_error = make_function(ctx, "function invokeError(a,fn,x,y){return a+fn(x,y)}");
    JSValue mutate = make_function(ctx, "function mutate(a,b){a=b;return a()+1}");
    JSValue cold = make_function(ctx, "function cold(a){return a+1}");
    JSValue converter = JS_NewCFunction(ctx, convert_or_throw, "convert", 0);
    JSValue clear_entry = JS_NewCFunction(ctx, clear_active_entry, "clearActive", 0);
    JSValue obj = JS_NewObject(ctx);
    JSValue a = JS_NewString(ctx, "a"), b = JS_NewString(ctx, "b");
    JSValue thrown = JS_NewObject(ctx), ret;
    JSValue args[4] = { js_int32(19), js_int32(23) };
    Probe probe = { .reenter = cold, .thrown = JS_UNDEFINED, .expected_op = OP_add };
    void *f_address;
    QnMemImage *f_image;
    int interrupts = 0;
    int a_refs, b_refs;

    JS_SetContextOpaque(ctx, &probe);
    assert(JS_SetPropertyStr(ctx, obj, "valueOf", js_dup(converter)) == 1);
    check_int(ctx, call(ctx, f, 2, args), 42);
    f_address = check_entry(f);
    f_image = bytecode(f)->qn_mem.image;
    check_int(ctx, call(ctx, f, 2, args), 42);
    assert(check_entry(f) == f_address && bytecode(f)->qn_mem.image == f_image);
    args[0] = js_int32(17);
    check_int(ctx, call(ctx, loop, 1, args), 17);
    check_entry(loop);
    args[0] = f;
    args[1] = js_int32(8);
    args[2] = js_int32(2);
    check_int(ctx, call(ctx, invoke, 3, args), 11);
    check_entry(invoke);
    puts("addition=42 loop=17 call=11");

    args[0] = replace;
    args[1] = a;
    args[2] = b;
    check_text(ctx, call(ctx, invoke, 3, args), "b1");
    check_entry(replace);
    args[0] = js_int32(INT32_MIN);
    args[1] = js_int32(1);
    ret = call(ctx, delta, 2, args);
    assert(JS_VALUE_GET_TAG(ret) == JS_TAG_FLOAT64 && JS_VALUE_GET_FLOAT64(ret) == -2147483649.0);
    check_entry(delta);
    args[0] = a;
    args[1] = b;
    check_text(ctx, call(ctx, augment, 2, args), "ab");
    check_entry(augment);

    assert(!bytecode(cold)->qn_native);
    args[1] = obj;
    check_text(ctx, call(ctx, f, 2, args), "a7");
    assert(probe.calls == 1);
    check_entry(cold);
    puts("mutable argv, subtraction overflow, string add_loc, and cold conversion reentry: OK");

    /* Both operands of the failing arithmetic are consumed by the helpers;
     * prefix still owns stk0. Test left/current value and both cleanup sides. */
    probe.thrown = thrown;
    a_refs = JS_REF_COUNT(JS_VALUE_GET_PTR(a));
    b_refs = JS_REF_COUNT(JS_VALUE_GET_PTR(b));
    args[1] = b;
    args[2] = obj;
    check_thrown(ctx, call(ctx, prefix, 3, args), thrown);
    check_entry(prefix);
    args[1] = obj;
    probe.expected_op = OP_add_loc;
    check_thrown(ctx, call(ctx, augment, 2, args), thrown);
    probe.expected_op = OP_sub;
    check_thrown(ctx, call(ctx, delta, 2, args), thrown);
    args[0] = obj;
    probe.expected_op = OP_lt;
    check_thrown(ctx, call(ctx, loop, 1, args), thrown);

    args[0] = a;
    args[1] = mutate;
    args[2] = b;
    args[3] = converter;
    probe.expected_op = OP_call0;
    check_thrown(ctx, call(ctx, invoke_error, 4, args), thrown);
    check_entry(invoke_error);
    check_entry(mutate);
    assert(probe.calls == 6); /* every callback ran once, no VM replay on error */
    assert(JS_REF_COUNT(JS_VALUE_GET_PTR(a)) == a_refs);
    assert(JS_REF_COUNT(JS_VALUE_GET_PTR(b)) == b_refs);

    JS_SetInterruptHandler(rt, interrupt_loop, &interrupts);
    ctx->interrupt_counter = 2; /* dispatch poll, then the first conditional branch */
    args[0] = js_int32(200);
    assert(JS_IsException(call(ctx, loop, 1, args)));
    assert(interrupts == 1 && JS_IsUncatchableError(rt->current_exception));
    JS_SetInterruptHandler(rt, NULL, NULL);
    check_text(ctx, JS_GetException(ctx), "InternalError: interrupted");

    args[0] = clear_entry;
    args[1] = js_int32(1);
    args[2] = js_int32(2);
    check_int(ctx, call(ctx, invoke, 3, args), 72);
    if (qn_policy_mode() == QN_MODE_MEM) {
        assert(probe.retired_entry && memory_state(probe.retired_entry) == MEM_FREE);
        assert(bytecode(invoke)->qn_state & QN_STATE_COMPILED);
    }
    JS_FreeValue(ctx, f);
    if (f_address)
        assert(memory_state(f_address) == MEM_FREE);

    JS_FreeValue(ctx, thrown);
    JS_FreeValue(ctx, a);
    JS_FreeValue(ctx, b);
    JS_FreeValue(ctx, obj);
    JS_FreeValue(ctx, converter);
    JS_FreeValue(ctx, clear_entry);
    JS_FreeValue(ctx, cold);
    JS_FreeValue(ctx, mutate);
    JS_FreeValue(ctx, invoke_error);
    JS_FreeValue(ctx, prefix);
    JS_FreeValue(ctx, augment);
    JS_FreeValue(ctx, delta);
    JS_FreeValue(ctx, replace);
    JS_FreeValue(ctx, invoke);
    JS_FreeValue(ctx, loop);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    puts("six exceptions, reference counts, and cache lifetime: OK");
}

typedef struct OrderProbe {
    JSClassID witness_class;
    JSValue outer, callee, factory, thrown, reenter;
    bool fail, interrupt;
    char marks[11], events[64];
    size_t count;
} OrderProbe;

static void order_event(OrderProbe *p, char event)
{
    assert(p->count + 1 < sizeof(p->events));
    p->events[p->count++] = event;
    p->events[p->count] = '\0';
}

/* Passive embedding observer: no allocation, evaluation or calls into JS. */
static void order_finalize(JSRuntime *rt, JSValueConst val)
{
    OrderProbe *p = JS_GetRuntimeOpaque(rt);
    const char *mark = JS_GetOpaque(val, p->witness_class);
    assert(mark);
    order_event(p, *mark);
}

static JSValue order_convert(JSContext *ctx, JSValueConst this_val,
                             int argc, JSValueConst *argv)
{
    OrderProbe *p = JS_GetRuntimeOpaque(JS_GetRuntime(ctx));
    (void)this_val;
    (void)argc;
    (void)argv;
    check_site(ctx, OP_add);
    order_event(p, 'N');
    return JS_Throw(ctx, JS_DupValue(ctx, p->thrown));
}

static JSValue order_make(JSContext *ctx, JSValueConst this_val,
                          int argc, JSValueConst *argv)
{
    OrderProbe *p = JS_GetRuntimeOpaque(JS_GetRuntime(ctx));
    char *mark;
    JSValue obj;
    int32_t id;
    (void)this_val;
    /* Integer labels keep the fixture in C1's supported opcode subset. */
    assert(argc == 1 && JS_IsNumber(argv[0]) && !JS_ToInt32(ctx, &id, argv[0]));
    assert(id >= 0 && id < sizeof(p->marks) - 1);
    mark = &p->marks[id];
    obj = JS_NewObjectClass(ctx, p->witness_class);
    assert(!JS_IsException(obj) && !JS_SetOpaque(obj, mark));
    if (*mark == 'F') {
        /* The caller's operand is the sole owner of this transient callee. */
        JSValue fn = p->callee;
        p->callee = JS_UNDEFINED;
        assert(JS_IsFunction(ctx, fn));
        assert(JS_SetPropertyStr(ctx, fn, "witness", obj) == 1);
        return fn;
    }
    if (*mark == 'x')
        assert(JS_SetPropertyStr(ctx, obj, "valueOf",
                                 JS_NewCFunction(ctx, order_convert, "valueOf", 0)) == 1);
    return obj;
}

static int order_interrupt(JSContext *ctx, void *opaque)
{
    (void)ctx;
    order_event(opaque, 'X');
    return 1;
}

static JSValue order_finish(JSContext *ctx, JSValueConst this_val,
                            int argc, JSValueConst *argv)
{
    JSRuntime *rt = JS_GetRuntime(ctx);
    OrderProbe *p = JS_GetRuntimeOpaque(rt);
    (void)this_val;
    (void)argc;
    (void)argv;
    check_site(ctx, OP_call0);
    if (p->interrupt) {
        /* Arm after the mutable argument write, before the loop's polls.
         * Use the real public interrupt API, not a forged exception/PC. */
        order_event(p, 'D');
        JS_SetInterruptHandler(rt, order_interrupt, p);
        return JS_NewInt32(ctx, 0);
    }
    if (p->fail) {
        order_event(p, 'T');
        return JS_Throw(ctx, JS_DupValue(ctx, p->thrown));
    }
    order_event(p, 'S');
    return JS_NewInt32(ctx, 100000);
}

static JSValue order_prepare(JSContext *ctx, JSValueConst this_val,
                             int argc, JSValueConst *argv)
{
    OrderProbe *p = JS_GetRuntimeOpaque(JS_GetRuntime(ctx));
    JSStackFrame *frame = ctx->rt->current_stack_frame->prev_frame;
    bool outer = JS_IsStrictEqual(ctx, frame->cur_func, p->outer);
    (void)this_val;
    assert(argc == 2 && JS_IsStrictEqual(ctx, argv[0], p->thrown) && JS_IsArray(argv[1]));
    check_site(ctx, outer ? OP_call : OP_call0);
    order_event(p, outer ? 'O' : 'C');
    if (outer) {
        /* The outer frame is still unwinding. Reenter a real bytecode call
         * that consumes x/y in slow addition, leaving only p to hand off. */
        check_thrown(ctx, call(ctx, p->reenter, 1, &p->factory), p->thrown);
        check_entry(p->reenter);
    }
    /* With a non-Error throw and undefined trace text, the interpreter can
     * prepare again at the outer frame; observe both before their releases. */
    return JS_UNDEFINED;
}

static JSValue order_call(JSContext *ctx, OrderProbe *p, JSValue finish)
{
    JSValue args[] = { p->factory, finish }, ret;
    assert(JS_IsUndefined(p->callee));
    p->callee = make_function(ctx,
        "function edit(a,b,make,finish) {\n"
        "    var local = make(5);\n" /* I: inner local */
        "    a = make(6);\n"        /* R: replacement of A */
        "    var i = finish();\n"
        "    while (i < 100000) { i = i+1 }\n"
        "    return i;\n"
        "}");
    ret = call(ctx, p->outer, countof(args), args);
    assert(JS_IsUndefined(p->callee));
    check_entry(p->outer);
    return ret;
}

static void check_events(const OrderProbe *p, const char *outcome, const char *expected)
{
    if (strcmp(p->events, expected))
        fprintf(stderr, "%s order: expected %s, got %s\n", outcome, expected, p->events);
    assert(!strcmp(p->events, expected));
    printf("%s events=%s\n", outcome, p->events);
}

static void exception_order(bool interrupt)
{
    JSRuntime *rt;
    JSContext *ctx = new_context(&rt);
    OrderProbe p = { .callee = JS_UNDEFINED, .reenter = JS_UNDEFINED,
                     .interrupt = interrupt, .marks = "LPFABIRpxy" };
    JSClassDef witness_class = { .class_name = "OrderWitness", .finalizer = order_finalize };
    JSValue ret, finish = JS_NewCFunction(ctx, order_finish, "finish", 0);
    size_t final_count;

    JS_SetRuntimeOpaque(rt, &p);
    JS_NewClassID(rt, &p.witness_class);
    assert(!JS_NewClass(rt, p.witness_class, &witness_class));
    p.thrown = JS_NewObject(ctx);
    JS_SetClassProto(ctx, p.witness_class, JS_GetPrototype(ctx, p.thrown));
    p.factory = JS_NewCFunction(ctx, order_make, "make", 1);
    p.outer = make_function(ctx,
        "function ordered(make,finish) {\n"
        "    var local = make(0);\n" /* L: outer local */
        "    return make(1) + make(2)(make(3), make(4), make, finish);\n" /* P + F(A,B,...) */
        "}");
    if (interrupt) {
        ret = order_call(ctx, &p, finish);
        JS_SetInterruptHandler(rt, NULL, NULL);
        assert(JS_IsException(ret));
        ret = JS_GetException(ctx);
        assert(JS_IsUncatchableError(ret));
        check_text(ctx, ret, "InternalError: interrupted");
        check_events(&p, "uncatchable=InternalError: interrupted", "ADXILPFRB");
    } else {
        JSValue global = JS_GetGlobalObject(ctx);
        JSValue error = JS_GetPropertyStr(ctx, global, "Error");
        check_text(ctx, order_call(ctx, &p, finish), "[object Object]100000");
        check_events(&p, "return=[object Object]100000", "ASIFRBPL");
        p.count = 0;
        p.events[0] = '\0';
        p.fail = true;
        p.reenter = make_function(ctx, "function reenter(make){return make(7)+(make(8)+make(9))}");
        assert(JS_SetPropertyStr(ctx, error, "prepareStackTrace",
                                 JS_NewCFunction(ctx, order_prepare, "prepareStackTrace", 2)) == 1);
        check_thrown(ctx, order_call(ctx, &p, finish), p.thrown);
        check_events(&p, "catchable=original object", "ATCIONxypBRFPL");
        JS_FreeValue(ctx, error);
        JS_FreeValue(ctx, global);
    }
    final_count = p.count;
    JS_FreeValue(ctx, p.reenter);
    JS_FreeValue(ctx, p.outer);
    JS_FreeValue(ctx, p.thrown);
    JS_FreeValue(ctx, p.factory);
    JS_FreeValue(ctx, finish);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    assert(p.count == final_count); /* no late or duplicate finalization */
}

static void check_rejected(JSValueConst fn, QnFallback reason, int opcode)
{
    JSFunctionBytecode *b = bytecode(fn);
    assert(b->qn_mem.rejection == reason);
    assert((int)b->qn_mem.blocker_plus_one - 1 == opcode);
    assert(!b->qn_native && !b->qn_mem.image && !(b->qn_state & QN_STATE_COMPILED));
}

static void negative(void)
{
    JSRuntime *rt;
    JSContext *ctx = new_context(&rt);
    JSValue broken = make_function(ctx, "function broken(a,b){return a+b}");
    JSValue catch_fn = make_function(ctx, "function caught(a,b){try{return a+b}catch(e){return 1}}");
    JSValue good = make_function(ctx, "function good(a,b){return a-b}");
    JSValue args[] = { js_int32(41), js_int32(1) };
    QnDecoded ir;
    QnCompileDiagnostic diag;
    QnHelpers bad_helpers = qn_helpers;
    QnEntry *entry;
    QnMemImage *image;
    int blocker;
    char *source;

    if (qn_policy_lint_enabled()) {
        /* Fail at the specific clang-cl stage, not later at TinyCC. */
        assert(qn_mem_compile("int qn_lint_invalid( {", &qn_helpers, &image, &entry, &diag)
               == QN_FB_LINT_ERROR);
        assert(!image && !entry);
    }
    assert(qn_decode_bytecode(bytecode(good), &ir, NULL) == 0);
    assert(qn_emit_function(&ir, &source, &blocker) == QN_FB_NONE);
    bad_helpers.abi_version++;
    assert(qn_mem_compile(source, &bad_helpers, &image, &entry, &diag) == QN_FB_HELPER_ABI);
    assert(!image && !entry);
    free(source);
    qn_decode_free(&ir);

    qn_test_fail_compilation = true;
    check_int(ctx, call(ctx, broken, 2, args), 42);
    assert(!qn_test_fail_compilation);
    check_rejected(broken, QN_FB_COMPILE_ERROR, QN_NO_INDEX);
    qn_test_fail_compilation = true;
    check_int(ctx, call(ctx, broken, 2, args), 42);
    assert(qn_test_fail_compilation); /* no second compiler call */
    check_rejected(broken, QN_FB_COMPILE_ERROR, QN_NO_INDEX);
    qn_test_fail_compilation = false;
    check_int(ctx, call(ctx, catch_fn, 2, args), 42);
    check_rejected(catch_fn, QN_FB_UNSUPPORTED_FLOW, QN_OP_catch);
    check_int(ctx, call(ctx, good, 2, args), 40);
    check_entry(good);

    JS_FreeValue(ctx, good);
    JS_FreeValue(ctx, catch_fn);
    JS_FreeValue(ctx, broken);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    puts("ABI rejection, compiler failure, catch-flow rejection, recovery: OK");
}

static void missing_opcode(void)
{
    JSRuntime *rt;
    JSContext *ctx = new_context(&rt);
    JSValue fn = make_function(ctx, "function missing(a,b){return a+b}");
    JSValue args[] = { js_int32(41), js_int32(1) };
    size_t i;
    /* This process links an actual dispatch table with OP_add omitted. */
    for (i = 0; i < qn_opcode_dispatch_count; i++)
        assert(qn_opcode_dispatch[i].id != QN_OP_add);
    for (i = 1; i <= 2; i++) {
        check_int(ctx, call(ctx, fn, 2, args), 42);
        check_rejected(fn, QN_FB_UNSUPPORTED, QN_OP_add);
        assert((bytecode(fn)->qn_state & QN_STATE_COUNT_MASK) == i);
    }
    JS_FreeValue(ctx, fn);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    puts("isolated OP_add absent: 42 on both calls, no installed entry");
}

static void source_artifact(bool collision)
{
    JSRuntime *rt;
    JSContext *ctx = new_context(&rt);
    JSValue fn = make_function(ctx, "function sourceAdd(a,b){return a+b}");
    JSValue args[] = { js_int32(41), js_int32(1) };
    assert(qn_policy_keep_c_enabled() && qn_policy_lint_enabled());
    if (collision) {
        /* Reserve the first name for this process before it compiles anything,
         * just as a retained artifact with a recycled PID would do. */
        const char sentinel[] = "int retained_source_sentinel(void) { return 271; }\r\n";
        const char *dir = getenv("QN_DIR");
        char path[MAX_PATH];
        FILE *old;
        int n;
        assert(dir && *dir && qn_policy_strict_enabled());
        n = snprintf(path, sizeof(path), "%s\\qn_%lu_1.c", dir, GetCurrentProcessId());
        assert(n > 0 && n < sizeof(path));
        old = fopen(path, "wbx");
        assert(old && fwrite(sentinel, 1, sizeof(sentinel) - 1, old) == sizeof(sentinel) - 1);
        assert(!fclose(old));
        check_int(ctx, call(ctx, fn, 2, args), 42);
        check_entry(fn);
        puts("retained-name collision: generated, linted and called through a fresh name");
    } else {
        /* QN_DIR is itself a regular file, so a new serial cannot help. */
        int i;
        for (i = 0; i < 2; i++) {
            check_int(ctx, call(ctx, fn, 2, args), 42);
            check_rejected(fn, QN_FB_SOURCE_IO, QN_NO_INDEX);
        }
        puts("source I/O failure: correct fallback and no installed entry");
    }
    JS_FreeValue(ctx, fn);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
}

static unsigned __stdcall worker(void *opaque)
{
    JSRuntime *rt;
    JSContext *ctx = new_context(&rt);
    JSValue f = make_function(ctx, "function workerAdd(a,b){return a+b}");
    JSValue args[] = { js_int32(39), js_int32(3) };
    int i;
    assert(WaitForSingleObject(opaque, 10000) == WAIT_OBJECT_0);
    for (i = 0; i < 3; i++)
        check_int(ctx, call(ctx, f, 2, args), 42);
    check_entry(f);
    JS_FreeValue(ctx, f);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return 0;
}

static void workers(void)
{
    enum { COUNT = 4 };
    HANDLE threads[COUNT], gate = CreateEventA(NULL, TRUE, FALSE, NULL);
    int i;
    assert(gate);
    for (i = 0; i < COUNT; i++) {
        threads[i] = (HANDLE)_beginthreadex(NULL, 0, worker, gate, 0, NULL);
        assert(threads[i]);
    }
    assert(SetEvent(gate));
    assert(WaitForMultipleObjects(COUNT, threads, TRUE, 20000) == WAIT_OBJECT_0);
    for (i = 0; i < COUNT; i++)
        CloseHandle(threads[i]);
    CloseHandle(gate);
    puts("four concurrent runtimes compiled and reused their own entries: OK");
}

static void threshold(void)
{
    JSRuntime *rt;
    JSContext *ctx = new_context(&rt);
    JSValue f = make_function(ctx, "function thresholdAdd(a,b){return a+b}");
    JSValue args[] = { js_int32(41), js_int32(1) };
    check_int(ctx, call(ctx, f, 2, args), 42);
    assert(bytecode(f)->qn_state == 1 && !bytecode(f)->qn_native);
    check_int(ctx, call(ctx, f, 2, args), 42);
    check_entry(f);
    assert((bytecode(f)->qn_state & QN_STATE_COUNT_MASK) == 2);
    JS_FreeValue(ctx, f);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    puts("QN_THRESHOLD=1 compiled on call 2: OK");
}

int main(int argc, char **argv)
{
    /* A failed assertion in a redirected CTest subprocess must exit, not
     * wait on a Windows error-dialog button. */
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _CALL_REPORTFAULT);
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
    assert(argc == 2 && !qn_policy_init());
    if (!strcmp(argv[1], "positive") || !strcmp(argv[1], "catchable") ||
        !strcmp(argv[1], "uncatchable")) {
        assert(qn_policy_threshold() == 0);
        assert(qn_policy_mode() == QN_MODE_INTERP || qn_policy_strict_enabled());
        if (!strcmp(argv[1], "positive"))
            positive();
        else
            exception_order(!strcmp(argv[1], "uncatchable"));
    } else {
        assert(qn_policy_mode() == QN_MODE_MEM);
        if (!strcmp(argv[1], "negative"))
            negative();
        else if (!strcmp(argv[1], "missing_opcode"))
            missing_opcode();
        else if (!strcmp(argv[1], "source_collision") || !strcmp(argv[1], "source_io"))
            source_artifact(!strcmp(argv[1], "source_collision"));
        else if (!strcmp(argv[1], "workers"))
            workers();
        else {
            assert(!strcmp(argv[1], "threshold") && qn_policy_threshold() == 1);
            threshold();
        }
    }
    qn_policy_dump_stats(stderr);
    return 0;
}
