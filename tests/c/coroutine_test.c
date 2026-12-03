#ifdef NDEBUG
#undef NDEBUG
#endif

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "qn.h"

#ifndef ENABLE_DUMPS
#error "coroutine_test requires genuine leak checking"
#endif

/* Fixture construction needs js_closure, not execution of an ordinary eval
 * wrapper (which would itself fall back or throw in strict mode). */
#include "../../third_party/quickjs-ng/quickjs.c"

/* Test failures must be noninteractive even with the Windows Debug CRT. */
#define CHECK(expr)                                                         \
    do {                                                                    \
        if (!(expr)) {                                                      \
            fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expr); \
            exit(EXIT_FAILURE);                                             \
        }                                                                   \
    } while (0)

enum TestKind { GENERATOR, ASYNC_FUNCTION, ASYNC_GENERATOR, ASYNC_EVAL, MODULE_INIT };

static const struct {
    const char *name;
    JSClassID function_class;
    const char *source;
    const char *message;
} cases[] = {
    [GENERATOR] = {
        "generator", JS_CLASS_GENERATOR_FUNCTION,
        "(function* g(n = (++globalThis.effects, 10)) {"
        " const box = {n}; ++globalThis.effects; yield box.n;"
        " ++globalThis.effects; yield box.n + 1;"
        " ++globalThis.effects; return box.n + 2; })",
        "qn strict fallback: g (generator)",
    },
    [ASYNC_FUNCTION] = {
        "async_function", JS_CLASS_ASYNC_FUNCTION,
        "(async function af(n = (++globalThis.effects, 10)) {"
        " const box = {n}; ++globalThis.effects; await 0;"
        " ++globalThis.effects; await 0;"
        " ++globalThis.effects; return box.n + 2; })",
        "qn strict fallback: af (async_function)",
    },
    [ASYNC_GENERATOR] = {
        "async_generator", JS_CLASS_ASYNC_GENERATOR_FUNCTION,
        "(async function* ag(n = (++globalThis.effects, 10)) {"
        " const box = {n}; ++globalThis.effects; yield await box.n;"
        " ++globalThis.effects; yield box.n + 1;"
        " ++globalThis.effects; return box.n + 2; })",
        "qn strict fallback: ag (async_generator)",
    },
    [ASYNC_EVAL] = {
        "async_eval", 0,
        "++globalThis.effects; await 0; ++globalThis.effects; await 0;"
        " ++globalThis.effects; 12;",
        "qn strict fallback: <eval> (async_function)",
    },
    [MODULE_INIT] = {
        "module_init", 0,
        "export const n = 10; ++globalThis.effects; await 0; globalThis.effects += n;",
        "qn strict fallback: <eval> (module_init)",
    },
};

static JSValue make_function(JSContext *ctx, const char *source, JSClassID class_id)
{
    JSValue script = JS_Eval(ctx, source, strlen(source), "<coroutine_fixture>",
                             JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    CHECK(JS_VALUE_GET_TAG(script) == JS_TAG_FUNCTION_BYTECODE);
    const JSFunctionBytecode *root = JS_VALUE_GET_PTR(script);
    CHECK(root->cpool_count == 1);
    JSValue child = root->cpool[0];
    CHECK(JS_VALUE_GET_TAG(child) == JS_TAG_FUNCTION_BYTECODE);
    const JSFunctionBytecode *b = JS_VALUE_GET_PTR(child);
    CHECK(b->closure_var_count == 0);
    /* js_closure consumes the child reference; the pool keeps its own. */
    JSValue func = js_closure(ctx, JS_DupValue(ctx, child), NULL, NULL);
    JS_FreeValue(ctx, script);
    CHECK(JS_IsFunction(ctx, func) && JS_GetClassID(func) == class_id);
    return func;
}

static void check_int(JSValueConst value, int expected)
{
    CHECK(JS_VALUE_GET_TAG(value) == JS_TAG_INT && JS_VALUE_GET_INT(value) == expected);
}

static void check_effects(JSContext *ctx, JSValueConst global, int expected)
{
    JSValue effects = JS_GetPropertyStr(ctx, global, "effects");
    check_int(effects, expected);
    JS_FreeValue(ctx, effects);
}

static void execute_job(JSContext *ctx)
{
    JSContext *job_ctx;
    CHECK(JS_ExecutePendingJob(JS_GetRuntime(ctx), &job_ctx) == 1);
    CHECK(job_ctx == ctx);
}

static void drain_jobs(JSContext *ctx)
{
    for (int i = 0; JS_IsJobPending(JS_GetRuntime(ctx)); i++) {
        CHECK(i < 16);
        execute_job(ctx);
    }
}

static void check_generator(JSContext *ctx, JSValueConst global,
                            JSValueConst iterator, bool is_async)
{
    CHECK(JS_GetClassID(iterator) == (is_async ? JS_CLASS_ASYNC_GENERATOR : JS_CLASS_GENERATOR));
    /* Parameter initializers have run, but the body has not. */
    check_effects(ctx, global, 1);
    JSAtom next = JS_NewAtom(ctx, "next");
    CHECK(next != JS_ATOM_NULL);
    for (int i = 0; i < 3; i++) {
        JSValue item = JS_Invoke(ctx, iterator, next, 0, NULL);
        if (is_async) {
            if (i == 0)
                CHECK(JS_PromiseState(ctx, item) == JS_PROMISE_PENDING);
            drain_jobs(ctx);
            CHECK(JS_PromiseState(ctx, item) == JS_PROMISE_FULFILLED);
            JSValue promise = item;
            item = JS_PromiseResult(ctx, promise);
            JS_FreeValue(ctx, promise);
        }
        CHECK(JS_IsObject(item));
        JSValue value = JS_GetPropertyStr(ctx, item, "value");
        JSValue done = JS_GetPropertyStr(ctx, item, "done");
        check_int(value, 10 + i);
        CHECK(JS_IsBool(done) && JS_ToBool(ctx, done) == (i == 2));
        check_effects(ctx, global, 2 + i);
        JS_FreeValue(ctx, done);
        JS_FreeValue(ctx, value);
        JS_FreeValue(ctx, item);
    }
    JS_FreeAtom(ctx, next);
}

static void check_async(JSContext *ctx, JSValueConst global,
                        JSValueConst promise, bool is_eval)
{
    int effects = is_eval ? 1 : 2;
    for (int i = 0; i < 2; i++) {
        CHECK(JS_PromiseState(ctx, promise) == JS_PROMISE_PENDING);
        check_effects(ctx, global, effects + i);
        execute_job(ctx);
    }
    check_effects(ctx, global, effects + 2);
    CHECK(JS_PromiseState(ctx, promise) == JS_PROMISE_FULFILLED);
    JSValue result = JS_PromiseResult(ctx, promise);
    if (is_eval) {
        CHECK(JS_IsObject(result));
        JSValue value = JS_GetPropertyStr(ctx, result, "value");
        check_int(value, 12);
        JS_FreeValue(ctx, value);
    } else {
        check_int(result, 12);
    }
    JS_FreeValue(ctx, result);
}

static void catch_refusal(JSContext *ctx, JSValueConst result, const char *expected)
{
    CHECK(JS_IsException(result));
    JSValue exception = JS_GetException(ctx);
    CHECK(JS_IsError(exception));
    JSValue message = JS_GetPropertyStr(ctx, exception, "message");
    const char *text = JS_ToCString(ctx, message);
    if (!text || strcmp(text, expected))
        fprintf(stderr, "expected '%s', got '%s'\n", expected, text ? text : "<none>");
    CHECK(text && !strcmp(text, expected));
    JS_FreeCString(ctx, text);
    JS_FreeValue(ctx, message);
    JS_FreeValue(ctx, exception);
}

int main(int argc, char **argv)
{
    unsigned kind;
    CHECK(argc == 3 && (!strcmp(argv[2], "allow") || !strcmp(argv[2], "refuse")));
    for (kind = 0; kind < sizeof(cases) / sizeof(cases[0]); kind++) {
        if (!strcmp(cases[kind].name, argv[1]))
            break;
    }
    CHECK(kind < sizeof(cases) / sizeof(cases[0]));
    CHECK(qn_policy_init() == 0 && qn_policy_stats_enabled());
    bool refuse = !strcmp(argv[2], "refuse");
    JSRuntime *rt = JS_NewRuntime();
    CHECK(rt);
    JS_SetDumpFlags(rt, JS_ABORT_ON_LEAKS);
    CHECK((JS_GetDumpFlags(rt) & JS_ABORT_ON_LEAKS) == JS_ABORT_ON_LEAKS);
    JSContext *ctx = JS_NewContext(rt);
    CHECK(ctx);
    JSValue global = JS_GetGlobalObject(ctx);
    const char *source = cases[kind].source;
    JSClassID class_id = cases[kind].function_class;
    JSValue func = class_id ? make_function(ctx, source, class_id) : JS_UNDEFINED;

    qn_policy_dump_stats(stderr);  /* setup must not execute a wrapper */
    for (int i = 0; i < 2; i++) {
        /* Reuse the same function object for a second initial activation. */
        CHECK(JS_SetPropertyStr(ctx, global, "effects", JS_NewInt32(ctx, 0)) == 1);
        JSValue result;
        if (class_id) {
            result = JS_Call(ctx, func, JS_UNDEFINED, 0, NULL);
        } else if (kind == ASYNC_EVAL) {
            result = JS_Eval(ctx, source, strlen(source), "<coroutine_eval>", JS_EVAL_FLAG_ASYNC);
        } else {
            result = JS_Eval(ctx, source, strlen(source), i ? "second.mjs" : "first.mjs",
                             JS_EVAL_TYPE_MODULE);
        }
        qn_policy_dump_stats(stderr);  /* count before any C catch or job/next */
        if (refuse) {
            catch_refusal(ctx, result, cases[kind].message);
            check_effects(ctx, global, 0);
        } else {
            CHECK(!JS_IsException(result));
            switch (kind) {
            case GENERATOR:
            case ASYNC_GENERATOR:
                check_generator(ctx, global, result, kind == ASYNC_GENERATOR);
                break;
            case ASYNC_FUNCTION:
            case ASYNC_EVAL:
                check_async(ctx, global, result, kind == ASYNC_EVAL);
                break;
            case MODULE_INIT:
                CHECK(JS_PromiseState(ctx, result) == JS_PROMISE_PENDING);
                check_effects(ctx, global, 1);
                drain_jobs(ctx);
                CHECK(JS_PromiseState(ctx, result) == JS_PROMISE_FULFILLED);
                check_effects(ctx, global, 11);
                break;
            }
        }
        CHECK(!JS_IsJobPending(rt) && !JS_HasException(ctx));
        JS_FreeValue(ctx, result);
        qn_policy_dump_stats(stderr);  /* subsequent resumes must not count */
    }
    JS_FreeValue(ctx, func);
    JS_FreeValue(ctx, global);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return 0;
}
