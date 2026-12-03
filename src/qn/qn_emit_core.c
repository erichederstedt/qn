#include "qn_emit_core.h"

#include <stdarg.h>
#include <stdlib.h>

#include "qn_prelude.h"
#include "qn_emit_dispatch.inc"

_Static_assert(sizeof(void *) == 8 && sizeof(JSValue) == 16 &&
               offsetof(JSValue, tag) == 8, "C1 requires the Windows x64 JSValue ABI");
_Static_assert(offsetof(QnHelpers, abi_version) == 0, "abi_version must be first");
_Static_assert(QN_MEM_MAX_STACK < 63, "exception depth bitmap");

struct QnEmitter {
    const QnDecoded *analysis;
    const QnInstruction *insn;
    char *text;
    size_t len, cap;
    uint64_t exception_depths;
    int argv_slots;
    bool oom;
    bool bad_shape;
};

const QnInstruction *qn_emit_insn(const QnEmitter *e)
{
    return e->insn;
}

int qn_emit_target_block(const QnEmitter *e)
{
    return e->analysis->insns[e->insn->target].block;
}

int qn_emit_target_pc(const QnEmitter *e)
{
    return e->analysis->insns[e->insn->target].pc;
}

int qn_emit_next_pc(const QnEmitter *e)
{
    return e->insn->pc + qn_opcode_info(e->insn->opcode)->size;
}

void qn_emitf(QnEmitter *e, const char *fmt, ...)
{
    va_list ap;
    int n;
    size_t need;

    if (e->oom)
        return;
    va_start(ap, fmt);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= SIZE_MAX - e->len) {
        e->oom = true;
        return;
    }
    need = e->len + (size_t)n + 1;
    if (need > e->cap) {
        size_t cap = e->cap > SIZE_MAX / 2 ? need : e->cap * 2;
        char *next;
        if (cap < need)
            cap = need;
        if (cap < 4096)
            cap = 4096;
        next = realloc(e->text, cap);
        if (!next) {
            e->oom = true;
            return;
        }
        e->text = next;
        e->cap = cap;
    }
    va_start(ap, fmt);
    vsnprintf(e->text + e->len, e->cap - e->len, fmt, ap);
    va_end(ap);
    e->len += n;
}

void qn_emit_pc(QnEmitter *e)
{
    qn_emitf(e, "    sf->cur_pc = qn_bytecode + %d;\n", qn_emit_next_pc(e));
}

int qn_emit_exception(QnEmitter *e, int live)
{
    if (live < 0 || live > e->analysis->max_depth) {
        e->bad_shape = true;
        return 0;
    }
    e->exception_depths |= UINT64_C(1) << live;
    return live;
}

void qn_emit_need_argv(QnEmitter *e, int count)
{
    if (count < 1 || count > e->analysis->max_depth)
        e->bad_shape = true;
    else if (count > e->argv_slots)
        e->argv_slots = count;
}

/* Rely on B2 for byte/operand bounds, CFG completeness and stack agreement,
 * but accept only C1's normal, symmetric edges and ordinary JS value slots. */
static QnFallback qn_preflight(const QnDecoded *a, QnEmitOpcode *const *dispatch, int *blocker)
{
    int j;

    if (a->byte_count > QN_MEM_MAX_BYTES || a->max_depth > QN_MEM_MAX_STACK)
        return QN_FB_SIZE_LIMIT;
    if (a->region_count) {
        *blocker = a->insns[a->regions[0].creator].opcode;
        return QN_FB_UNSUPPORTED_FLOW;
    }
    for (j = 0; j < a->block_count; j++) {
        const QnBlock *b = &a->blocks[j];
        const QnInstruction *last = &a->insns[b->end - 1];
        int k;

        for (k = 0; k < b->edge_count; k++) {
            const QnEdge *edge = &a->edges[b->first_edge + k];
            const QnBlock *target = &a->blocks[edge->block];
            if ((edge->kind != QN_EDGE_NEXT && edge->kind != QN_EDGE_TAKEN &&
                 edge->kind != QN_EDGE_JUMP) ||
                a->insns[target->first].depth != last->depth_out) {
                *blocker = last->opcode;
                return QN_FB_UNSUPPORTED_FLOW;
            }
        }
    }
    for (j = 0; j < a->insn_count; j++) {
        if (!dispatch[a->insns[j].opcode]) {
            *blocker = a->insns[j].opcode;
            return QN_FB_UNSUPPORTED;
        }
    }
    return QN_FB_NONE;
}

static void qn_emit_prologue(QnEmitter *out, const QnEmitter *body)
{
    int j;
    qn_emitf(out, "%s\n", qn_prelude);
    /* Check the generated compiler's layout against the actual host compile. */
    qn_emitf(out, "_Static_assert(sizeof(JSValue) == %zu && "
             "__builtin_offsetof(JSValue, tag) == %zu, \"JSValue layout\");\n"
             "_Static_assert(sizeof(JSStackFrame) == %zu, \"frame layout\");\n"
             "_Static_assert(sizeof(QnHelpers) == %zu, \"helper layout\");\n",
             sizeof(JSValue), offsetof(JSValue, tag), sizeof(JSStackFrame),
             sizeof(QnHelpers));
#define QN_CHECK_OFFSET(type, field)                                              \
    qn_emitf(out, "_Static_assert(__builtin_offsetof(" #type ", " #field          \
             ") == %zu, \"" #type "." #field "\");\n", offsetof(type, field))
    QN_CHECK_OFFSET(JSStackFrame, arg_buf);
    QN_CHECK_OFFSET(JSStackFrame, var_buf);
    QN_CHECK_OFFSET(JSStackFrame, cur_pc);
    QN_CHECK_OFFSET(QnHelpers, abi_version);
#define QN_HELPER(slot, ret, name, args) QN_CHECK_OFFSET(QnHelpers, name);
#include "qn_helpers_all.def"
#undef QN_HELPER
#undef QN_CHECK_OFFSET
    qn_emitf(out, "#define QN_TAG_EXCEPTION %d\n"
             "#define QN_VALUE(tag, value) ((JSValue){{ .uint64 = (uint32_t)(value) }, (tag)})\n"
             "#define QN_INT(value) QN_VALUE(%d, (value))\n"
             "#define QN_BOOL(value) QN_VALUE(%d, (value))\n"
             "#define QN_NULL QN_VALUE(%d, 0)\n"
             "#define QN_UNDEFINED QN_VALUE(%d, 0)\n"
             "#define QN_EXCEPTION QN_VALUE(QN_TAG_EXCEPTION, 0)\n\n"
             "int qn_set_helpers(const QnHelpers *helpers)\n"
             "{\n"
             "    if (!helpers || helpers->abi_version != %u) return -1;\n"
             "    H = helpers;\n"
             "    return 0;\n"
             "}\n\n"
             "JSValue qn_entry(JSContext *ctx, JSStackFrame *sf, JSValueConst this_obj,\n"
             "                 JSValueConst new_target, int argc, JSValueConst *argv, int flags)\n"
             "{\n"
             "    uint8_t *qn_bytecode = H->bytecode(sf);\n",
             JS_TAG_EXCEPTION, JS_TAG_INT, JS_TAG_BOOL, JS_TAG_NULL,
             JS_TAG_UNDEFINED, QN_HELPERS_ABI_VERSION);
    for (j = 0; j < body->analysis->max_depth; j++)
        qn_emitf(out, "    JSValue stk%d;\n", j);
    if (body->argv_slots)
        qn_emitf(out, "    JSValue qn_argv[%d];\n", body->argv_slots);
    if (body->exception_depths >> 1)
        qn_emitf(out, "    JSValue *qn_stack;\n");
    qn_emitf(out, "    (void)ctx; (void)qn_bytecode; (void)this_obj; (void)new_target;\n"
             "    (void)argc; (void)argv; (void)flags;\n"
             "    goto qn_b0;\n");
}

static void qn_emit_exception_tail(QnEmitter *e)
{
    int depth;
    bool reached = false;
    if (!e->exception_depths)
        return;
    /* Set the real stack extent only on the exception edge. Share stores
     * between depths; their indices, not store order, give the engine the
     * interpreter's operand order. The engine is the sole unwinder. */
    for (depth = e->analysis->max_depth; depth > 0; depth--) {
        if (e->exception_depths & (UINT64_C(1) << depth)) {
            qn_emitf(e, "qn_exception_%d:\n"
                     "    qn_stack = H->exception_stack(sf, %d);\n"
                     "    goto qn_handoff_%d;\n", depth, depth, depth);
        }
    }
    for (depth = e->analysis->max_depth; depth > 0; depth--) {
        if (e->exception_depths & (UINT64_C(1) << depth)) {
            qn_emitf(e, "qn_handoff_%d:\n", depth);
            reached = true;
        }
        if (reached)
            qn_emitf(e, "    qn_stack[%d] = stk%d;\n", depth - 1, depth - 1);
    }
    if (e->exception_depths & 1)
        qn_emitf(e, "qn_exception_0:\n");
    qn_emitf(e, "    return QN_EXCEPTION;\n");
}

QnFallback qn_emit_function(const QnDecoded *a, char **source, int *blocker)
{
    QnEmitter body = { .analysis = a }, out = { 0 };
    QnEmitOpcode *dispatch[QN_OP_COUNT] = { 0 };
    QnFallback result;
    size_t r;
    int j;

    *source = NULL;
    *blocker = QN_NO_INDEX;
    for (r = 0; r < qn_opcode_dispatch_count; r++)
        dispatch[qn_opcode_dispatch[r].id] = qn_opcode_dispatch[r].emit;
    result = qn_preflight(a, dispatch, blocker);
    if (result != QN_FB_NONE)
        return result;

    for (j = 0; j < a->block_count; j++) {
        const QnBlock *b = &a->blocks[j];
        int k;
        qn_emitf(&body, "qn_b%d:\n    ;\n", j);
        for (k = b->first; k < b->end; k++) {
            const QnInstruction *i = &a->insns[k];
            body.insn = i;
            if (dispatch[i->opcode](&body) || body.bad_shape) {
                *blocker = i->opcode;
                result = QN_FB_UNSUPPORTED;
                goto done;
            }
        }
        /* Families emit taken/unconditional transfers and terminal exits. */
        for (k = 0; k < b->edge_count; k++) {
            const QnEdge *edge = &a->edges[b->first_edge + k];
            if (edge->kind == QN_EDGE_NEXT)
                qn_emitf(&body, "    goto qn_b%d;\n", edge->block);
        }
    }
    qn_emit_exception_tail(&body);
    if (!body.oom) {
        qn_emit_prologue(&out, &body);
        qn_emitf(&out, "%s}\n", body.text);
    }
    if (body.oom || out.oom) {
        result = QN_FB_RESOURCE;
    } else {
        *source = out.text;
        out.text = NULL;
    }
done:
    free(out.text);
    free(body.text);
    return result;
}
