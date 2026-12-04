/* Included at the end of quickjs.c so this bridge can use engine internals. */

#include "qn_decode_engine.inc"
#include "qn_driver.h"
#include "qn_ops_all.inc"

#define QN_STATE_COUNT_MASK UINT32_C(0x7fffffff)
#define QN_STATE_COMPILED   UINT32_C(0x80000000)

static const QnHelpers qn_helpers = {
    .abi_version = QN_HELPERS_ABI_VERSION,
#define QN_HELPER(slot, ret, name, args) .name = qn_op_##name,
#include "qn_helpers_all.def"
#undef QN_HELPER
};

static void qn_drop_cached_entry(JSFunctionBytecode *b)
{
    QnMemImage *image = b->qn_mem.image;
    b->qn_native = NULL;
    b->qn_mem.image = NULL;
    qn_mem_release(image);
}

static void qn_install_entry(JSFunctionBytecode *b, QnEntry *entry)
{
    if (entry && !(b->qn_state & QN_STATE_COMPILED)) {
        b->qn_state |= QN_STATE_COMPILED;
        qn_policy_note_compiled();
    }
    /* B1's unique bytecode accounting is sticky across replacement. */
    b->qn_native = (void *)entry;
}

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
    if ((QnEntry *)b->qn_native != entry)
        qn_drop_cached_entry(b);
    qn_install_entry(b, entry);
    return 0;
}

static QnFallback qn_prepare_memory(JSContext *ctx, JSFunctionBytecode *b)
{
    QnDecoded analysis = { 0 };
    QnDecodeError decode_error;
    QnCompileDiagnostic diagnostic = { 0 };
    QnMemImage *image = NULL;
    QnEntry *entry = NULL;
    char *source = NULL;
    int blocker = QN_NO_INDEX;
    QnFallback reason;
    uint64_t start = qn_compile_clock_us(), end;

    /* Bound work before asking B2 to allocate its instruction tables. */
    if (b->byte_code_len > QN_MEM_MAX_BYTES || b->stack_size > QN_MEM_MAX_STACK) {
        reason = QN_FB_SIZE_LIMIT;
    } else if (qn_decode_bytecode(b, &analysis, &decode_error)) {
        blocker = decode_error.opcode;
        reason = decode_error.reason == QN_DECODE_NOMEM ? QN_FB_RESOURCE : QN_FB_DECODE;
    } else {
        reason = qn_emit_function(&analysis, &source, &blocker);
        if (reason == QN_FB_NONE)
            reason = qn_mem_compile(source, &qn_helpers, &image, &entry, &diagnostic);
    }
    end = qn_compile_clock_us();
    qn_policy_note_compile_attempt(end >= start ? end - start : 0);

    if (reason == QN_FB_NONE) {
        b->qn_mem.image = image;
        qn_install_entry(b, entry);
        qn_policy_note_compiled_opcodes(&analysis);
    } else {
        b->qn_mem.rejection = (uint16_t)reason;
        b->qn_mem.blocker_plus_one = qn_opcode_info(blocker) ? (uint16_t)(blocker + 1) : 0;
        if (diagnostic.message[0] &&
            (qn_policy_stats_enabled() || qn_policy_lint_enabled() || qn_policy_keep_c_enabled())) {
            char name[ATOM_GET_STR_BUF_SIZE];
            fprintf(stderr, "qn: %s (%s): %s\n", qn_bytecode_name(ctx, b, name),
                    qn_fallback_name(reason), diagnostic.message);
        }
    }
    free(source);
    qn_decode_free(&analysis);
    return reason;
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

/* Called only at the class-call entry points, before allocating a saved frame
 * or creating a promise. async_func_resume never calls this bridge. */
static int qn_refuse_coroutine_call(JSContext *ctx, JSValueConst func_obj,
                                    JSValue *ret_val)
{
    JSObject *p = JS_VALUE_GET_OBJ(func_obj);
    QnFallback reason;

    switch (p->class_id) {
    case JS_CLASS_GENERATOR_FUNCTION:
        reason = QN_FB_GENERATOR;
        break;
    case JS_CLASS_ASYNC_FUNCTION: /* includes JS_EVAL_FLAG_ASYNC closures */
        reason = QN_FB_ASYNC_FUNCTION;
        break;
    case JS_CLASS_ASYNC_GENERATOR_FUNCTION:
        reason = QN_FB_ASYNC_GENERATOR;
        break;
    default:
        /* Module evaluation calls js_async_function_call directly with a
         * JS_CLASS_BYTECODE_FUNCTION wrapper already seen at module linking. */
        return 0;
    }

    if (qn_policy_init()) {
        qn_policy_note_fallback(QN_FB_INVALID_MODE, QN_NO_INDEX);
        *ret_val = JS_ThrowInternalError(ctx, "qn: invalid native policy configuration");
        return 1;
    }
    if (qn_policy_mode() == QN_MODE_INTERP)
        return 0;

    qn_policy_note_fallback(reason, QN_NO_INDEX);
    return qn_strict_fallback(ctx, p->u.func.function_bytecode,
                               qn_fallback_name(reason), ret_val);
}

int qn_try_native(JSContext *ctx, JSFunctionBytecode *b,
                  JSStackFrame *sf, JSValueConst this_obj,
                  JSValueConst new_target, int argc, JSValueConst *argv,
                  int flags, JSValue *ret_val, JSValue **sp)
{
    QnEntry *entry;
    QnMemImage *image;
    QnMode mode;
    QnFallback reason;
    uint32_t calls;
    int blocker = QN_NO_INDEX;

    /* Saved frames branch to restart/exception without this hook. */
    if (flags & JS_CALL_FLAG_GENERATOR)
        return 0;

    if (qn_policy_init()) {
        qn_policy_note_fallback(QN_FB_INVALID_MODE, QN_NO_INDEX);
        *ret_val = JS_ThrowInternalError(ctx, "qn: invalid native policy configuration");
        return 1;
    }
    qn_decode_dump_on_call(ctx, b);
    mode = qn_policy_mode();
    if (mode == QN_MODE_INTERP)
        return 0;

    /* Module linking wraps async bytecode in JS_CLASS_BYTECODE_FUNCTION.
     * Count that wrapper call here, not the subsequent module evaluation. */
    if (b->func_kind != JS_FUNC_NORMAL) {
        reason = QN_FB_MODULE_INIT;
        goto fallback;
    }

    calls = b->qn_state & QN_STATE_COUNT_MASK;
    if (calls != QN_STATE_COUNT_MASK)
        calls++;
    b->qn_state = (b->qn_state & ~QN_STATE_COUNT_MASK) | calls;

    entry = (QnEntry *)b->qn_native;
    if (!entry && mode != QN_MODE_MEM) {
        reason = QN_FB_NO_NATIVE; /* D1 owns generated DLLs. */
        goto fallback;
    }
    if (calls <= qn_policy_threshold()) {
        reason = QN_FB_THRESHOLD;
        goto fallback;
    }
    if (!entry || b->qn_mem.image) {
        /* Don't apply generated-entry restrictions to B1 hand installs.
         * These restrictions are per call, not sticky on the bytecode. */
        if ((flags & ~JS_CALL_FLAG_COPY_ARGV) || b->is_derived_class_constructor
#ifdef ENABLE_DUMPS
            || check_dump_flag(ctx->rt, JS_DUMP_BYTECODE_STEP)
#endif
            ) {
            reason = QN_FB_SPECIAL_FRAME;
            goto fallback;
        }
        if (js_check_stack_overflow(ctx->rt, QN_MEM_STACK_RESERVE)) {
            reason = QN_FB_STACK_BUDGET;
            goto fallback;
        }
        if (!entry) {
            reason = (QnFallback)b->qn_mem.rejection;
            if (reason == QN_FB_NONE)
                reason = qn_prepare_memory(ctx, b);
            if (reason != QN_FB_NONE) {
                blocker = (int)b->qn_mem.blocker_plus_one - 1;
                goto fallback;
            }
            entry = (QnEntry *)b->qn_native;
        }
    }

    /* A bytecode function always has at least its return opcode.  Point just
     * past byte offset 0 so both backtrace implementations' `cur_pc - buf - 1`
     * arithmetic yields the valid entry position 0.  Generated entries may
     * replace this with a more precise PC before any throwing/helper call. */
    sf->cur_pc = b->byte_code_buf + 1;
    /* A callback may clear/replace the bytecode's cached entry while this
     * call is active. Pin the old image until even its epilogue is done. */
    image = b->qn_mem.image;
    qn_mem_retain(image);
    /* cur_sp is otherwise unused on this ordinary frame. Only generated
     * entries use it, as a per-activation out slot for their exception exit. */
    if (image)
        sf->cur_sp = NULL;
    *ret_val = entry(ctx, sf, this_obj, new_target, argc, argv, flags);
    if (image && sf->cur_sp) {
        assert(JS_IsException(*ret_val));
        *sp = sf->cur_sp;
        sf->cur_sp = NULL;
    }
    qn_mem_release(image);
    qn_policy_note_native_call(JS_IsException(*ret_val));
    return 1;

fallback:
    qn_policy_note_fallback(reason, blocker);
    if (qn_policy_strict_enabled()) {
        const QnOpcodeInfo *op = qn_opcode_info(blocker);
        const char *name = qn_fallback_name(reason);
        char detail[96];
        if (op) {
            snprintf(detail, sizeof(detail), "%s: %s", name, op->name);
            name = detail;
        }
        return qn_strict_fallback(ctx, b, name, ret_val);
    }
    return 0;
}
