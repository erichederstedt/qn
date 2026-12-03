#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "qn.h"
#include "qn_decode.h"

#define VIEW(bytes_, max_) { .bytes = bytes_, .byte_count = sizeof(bytes_), .stack_size = max_ }

static QnDecoded accept(QnBytecodeView view)
{
    QnDecoded analysis;
    QnDecodeError error;
    int status = qn_decode(&view, &analysis, &error);
    if (status)
        fprintf(stderr, "%s pc=%d opcode=%d: %s\n", qn_decode_reason_name(error.reason),
                error.pc, error.opcode, error.detail);
    assert(!status);
    assert(analysis.max_depth == view.stack_size);
    return analysis;
}

static void reject(QnBytecodeView view, QnDecodeReason reason)
{
    QnDecoded analysis;
    QnDecodeError error;
    assert(qn_decode(&view, &analysis, &error) == -1);
    if (error.reason != reason)
        fprintf(stderr, "expected %s, got %s pc=%d opcode=%d: %s\n",
                qn_decode_reason_name(reason), qn_decode_reason_name(error.reason),
                error.pc, error.opcode, error.detail);
    assert(error.reason == reason && error.detail[0]);
    assert(!analysis.insns && !analysis.blocks && !analysis.edges && !analysis.pc_to_insn);
    assert(!analysis.regions && !analysis.gosubs && !analysis.insn_count);
    qn_decode_free(&analysis);
}

static const QnInstruction *at(const QnDecoded *a, int pc)
{
    assert(pc >= 0 && pc < a->byte_count && a->pc_to_insn[pc] >= 0);
    return &a->insns[a->pc_to_insn[pc]];
}

static bool edge(const QnDecoded *a, int from, int to, QnEdgeKind kind)
{
    const QnBlock *b = &a->blocks[at(a, from)->block];
    int i;
    for (i = 0; i < b->edge_count; i++) {
        const QnEdge *e = &a->edges[b->first_edge + i];
        if (e->block == at(a, to)->block && e->kind == kind)
            return true;
    }
    return false;
}

static void test_cfg(void)
{
    uint8_t diamond[] = {
        QN_OP_push_true,                 /* pc 0 */
        QN_OP_if_false8, 4,              /* pc 1 -> 6 */
        QN_OP_push_1,                    /* pc 3 */
        QN_OP_goto8, 2,                  /* pc 4 -> 7 */
        QN_OP_push_2,                    /* pc 6 */
        QN_OP_return,                    /* pc 7 */
    };
    const uint8_t loop[] = {
        QN_OP_push_false,                /* pc 0 */
        QN_OP_if_true, 7, 0, 0, 0,      /* pc 1 -> 9 */
        QN_OP_goto16, 0xf9, 0xff,        /* pc 6 -> 0 */
        QN_OP_return_undef,              /* pc 9 */
    };
    const uint8_t with[] = {
        QN_OP_undefined,
        QN_OP_with_get_var, 0, 0, 0, 0, 6, 0, 0, 0, 1, /* offset 6 + displacement 6 */
        QN_OP_push_0,                    /* pc 11, miss */
        QN_OP_return,                    /* pc 12, hit or miss after push */
    };
    QnBytecodeView view = VIEW(diamond, 1);
    QnDecoded a = accept(view);
    assert(a.block_count == 4 && a.insn_count == 6);
    assert(a.pc_to_insn[2] == QN_NO_INDEX && a.pc_to_insn[5] == QN_NO_INDEX);
    assert(at(&a, 1)->target == a.pc_to_insn[6]);
    assert(at(&a, 1)->depth == 1 && at(&a, 1)->depth_out == 0);
    assert(at(&a, 3)->depth == 0 && at(&a, 6)->depth == 0);
    assert(at(&a, 7)->depth == 1 && at(&a, 7)->depth_out == 0);
    assert(edge(&a, 1, 3, QN_EDGE_NEXT) && edge(&a, 1, 6, QN_EDGE_TAKEN));
    assert(edge(&a, 4, 7, QN_EDGE_JUMP) && edge(&a, 6, 7, QN_EDGE_NEXT));
    qn_decode_free(&a);

    view.stack_size = 2;
    reject(view, QN_DECODE_MAX_DEPTH);
    view.stack_size = 0;
    reject(view, QN_DECODE_MAX_DEPTH);
    diamond[6] = QN_OP_nop;
    diamond[7] = QN_OP_return_undef;
    reject(view, QN_DECODE_MERGE_DEPTH);

    a = accept((QnBytecodeView)VIEW(loop, 1));
    assert(at(&a, 6)->operands[0] == (uint32_t) -7);
    assert(edge(&a, 6, 0, QN_EDGE_JUMP) && edge(&a, 1, 9, QN_EDGE_TAKEN));
    qn_decode_free(&a);

    a = accept((QnBytecodeView)VIEW(with, 1));
    assert(at(&a, 11)->depth == 0 && at(&a, 12)->depth == 1);
    assert(edge(&a, 1, 12, QN_EDGE_TAKEN));
    qn_decode_free(&a);
}

static void test_regions(void)
{
    const uint8_t catches[] = {
        QN_OP_catch, 16, 0, 0, 0,       /* pc 0, handler 17 */
        QN_OP_catch, 9, 0, 0, 0,        /* pc 5, handler 15 */
        QN_OP_push_0, QN_OP_push_1,     /* pc 10, 11 */
        QN_OP_nip_catch,                /* pc 12, depth 4 -> 2 */
        QN_OP_nip_catch, QN_OP_return,  /* pc 13, 14 */
        QN_OP_nip_catch, QN_OP_return,  /* pc 15, 16: inner handler */
        QN_OP_return,                   /* pc 17: outer handler */
    };
    const uint8_t wrong_merge[] = {
        QN_OP_catch, 6, 0, 0, 0,       /* handler pc 7 with an exception */
        QN_OP_goto8, 1,                /* jump into handler with marker still live */
        QN_OP_return_undef,
    };
    const uint8_t iterator[] = {
        QN_OP_undefined,
        QN_OP_for_of_start,
        QN_OP_undefined, QN_OP_undefined,
        QN_OP_for_of_next, 2,           /* pc 4: marker two below TOS */
        QN_OP_drop, QN_OP_drop, QN_OP_drop, QN_OP_drop,
        QN_OP_iterator_close,          /* pc 10 */
        QN_OP_return_undef,            /* pc 11 */
    };
    QnDecoded a = accept((QnBytecodeView)VIEW(catches, 4));
    int outer = at(&a, 5)->region;
    int inner = at(&a, 10)->region;
    assert(a.region_count == 2 && outer != inner && outer >= 0 && inner >= 0);
    assert(a.regions[outer].creator == a.pc_to_insn[0] && a.regions[outer].slot == 0);
    assert(a.regions[inner].creator == a.pc_to_insn[5] && a.regions[inner].slot == 1);
    assert(a.regions[outer].handler == a.pc_to_insn[17] && a.regions[outer].parent == -1);
    assert(a.regions[inner].handler == a.pc_to_insn[15] && a.regions[inner].parent == outer);
    assert(a.regions[inner].kind == QN_REGION_HANDLER);
    assert(edge(&a, 5, 15, QN_EDGE_HANDLER) && edge(&a, 0, 17, QN_EDGE_HANDLER));
    assert(at(&a, 12)->depth == 4 && at(&a, 12)->depth_out == 2);
    assert(at(&a, 13)->region == outer && at(&a, 14)->region == -1);
    assert(at(&a, 15)->depth == 2 && at(&a, 15)->region == outer);
    assert(at(&a, 17)->depth == 1 && at(&a, 17)->region == -1);
    qn_decode_free(&a);
    reject((QnBytecodeView)VIEW(wrong_merge, 1), QN_DECODE_MERGE_SPECIAL);

    a = accept((QnBytecodeView)VIEW(iterator, 7));
    assert(a.region_count == 1 && a.regions[0].kind == QN_REGION_ITERATOR);
    assert(a.regions[0].slot == 2 && a.regions[0].handler == -1);
    assert(at(&a, 4)->region == 0 && at(&a, 10)->region == 0 && at(&a, 11)->region == -1);
    qn_decode_free(&a);
}

static void test_gosub(void)
{
    const uint8_t code[] = {
        QN_OP_push_true,               /* pc 0 */
        QN_OP_if_false8, 7,            /* pc 1 -> 9 */
        QN_OP_gosub, 11, 0, 0, 0,     /* pc 3 -> 15 */
        QN_OP_return_undef,            /* pc 8 */
        QN_OP_gosub, 5, 0, 0, 0,      /* pc 9 -> 15 */
        QN_OP_return_undef,            /* pc 14 */
        QN_OP_gosub, 5, 0, 0, 0,      /* pc 15 -> 21 with outer token still live */
        QN_OP_ret,                     /* pc 20 */
        QN_OP_ret,                     /* pc 21 */
    };
    const uint8_t forged[] = {
        QN_OP_gosub, 5, 0, 0, 0, QN_OP_return_undef,
        QN_OP_drop, QN_OP_push_1, QN_OP_ret, /* plain int is not a proven token */
    };
    QnDecoded a = accept((QnBytecodeView)VIEW(code, 2));
    int outer = at(&a, 3)->gosub_group;
    int inner = at(&a, 15)->gosub_group;
    assert(a.gosub_count == 2 && outer >= 0 && inner >= 0 && outer != inner);
    assert(outer == at(&a, 9)->gosub_group && outer == at(&a, 20)->gosub_group);
    assert(inner == at(&a, 21)->gosub_group);
    assert(a.gosubs[outer].entry == a.pc_to_insn[15] && a.gosubs[outer].return_count == 2);
    assert(a.gosubs[inner].entry == a.pc_to_insn[21] && a.gosubs[inner].return_count == 1);
    assert(at(&a, 15)->depth == 1 && at(&a, 21)->depth == 2);
    assert(edge(&a, 3, 15, QN_EDGE_GOSUB) && edge(&a, 3, 8, QN_EDGE_CONTINUATION));
    assert(edge(&a, 20, 8, QN_EDGE_RET) && edge(&a, 20, 14, QN_EDGE_RET));
    assert(edge(&a, 21, 20, QN_EDGE_RET) && !edge(&a, 21, 8, QN_EDGE_RET));
    qn_decode_free(&a);
    reject((QnBytecodeView)VIEW(forged, 1), QN_DECODE_BAD_RET);
}

static void test_rejections(void)
{
    const uint8_t invalid[] = { 255 };
    const uint8_t truncated[] = { QN_OP_with_get_var, 0, 0, 0, 0 };
    const uint8_t wide[] = { QN_OP_goto, 255, 255, 255, 127 };
    const uint8_t into_operand[] = { QN_OP_goto8, 2, QN_OP_push_i8, 1, QN_OP_return };
    const uint8_t past_end[] = { QN_OP_goto8, 1 };
    const uint8_t zero_catch[] = { QN_OP_catch, 255, 255, 255, 255, QN_OP_return_undef };
    const uint8_t fallthrough[] = { QN_OP_nop };
    const uint8_t call[] = { QN_OP_push_0, QN_OP_call, 0xff, 0xff, QN_OP_return };
    const uint8_t short_call[] = { QN_OP_undefined, QN_OP_call1, QN_OP_return };
    const uint8_t local[] = { QN_OP_get_loc1, QN_OP_return };
    const uint8_t nip[] = { QN_OP_push_0, QN_OP_push_1, QN_OP_nip_catch, QN_OP_return };
    const uint8_t special[] = { QN_OP_catch, 6, 0, 0, 0, QN_OP_dup, QN_OP_return, QN_OP_return };
    const uint8_t dead[] = { QN_OP_return_undef, QN_OP_return_undef };
    const uint8_t yield[] = { QN_OP_initial_yield, QN_OP_return_undef };
    const uint8_t deep_read[] = { QN_OP_undefined, QN_OP_for_of_start,
                                  QN_OP_for_of_next, 3, QN_OP_return };

    reject((QnBytecodeView){0}, QN_DECODE_BAD_INPUT);
    reject((QnBytecodeView)VIEW(invalid, 0), QN_DECODE_BAD_OPCODE);
    reject((QnBytecodeView)VIEW(truncated, 0), QN_DECODE_TRUNCATED);
    reject((QnBytecodeView)VIEW(wide, 0), QN_DECODE_BAD_TARGET);
    reject((QnBytecodeView)VIEW(into_operand, 1), QN_DECODE_BAD_TARGET);
    reject((QnBytecodeView)VIEW(past_end, 0), QN_DECODE_BAD_TARGET);
    reject((QnBytecodeView)VIEW(zero_catch, 1), QN_DECODE_BAD_TARGET);
    reject((QnBytecodeView)VIEW(fallthrough, 0), QN_DECODE_FALLTHROUGH);
    reject((QnBytecodeView)VIEW(call, 1), QN_DECODE_UNDERFLOW);
    reject((QnBytecodeView)VIEW(short_call, 1), QN_DECODE_UNDERFLOW);
    reject((QnBytecodeView)VIEW(local, 1), QN_DECODE_BAD_OPERAND);
    reject((QnBytecodeView)VIEW(nip, 2), QN_DECODE_BAD_MARKER);
    reject((QnBytecodeView)VIEW(special, 2), QN_DECODE_SPECIAL_OPERAND);
    reject((QnBytecodeView)VIEW(dead, 0), QN_DECODE_UNREACHABLE);
    reject((QnBytecodeView)VIEW(yield, 0), QN_DECODE_UNSUPPORTED);
    reject((QnBytecodeView)VIEW(deep_read, 5), QN_DECODE_UNDERFLOW);
}

static void visit(void *opaque, const char *name, int nesting,
                  const QnDecoded *a, const QnDecodeError *err)
{
    unsigned *seen = opaque;
    if (err)
        fprintf(stderr, "%s: %s at pc %d: %s\n", name, qn_decode_reason_name(err->reason),
                err->pc, err->detail);
    assert(!err && a && a->insn_count > 0);
    if (!strcmp(name, "outer")) {
        assert(nesting == 1 && a->gosub_count == 1 && a->region_count == 2);
        assert(!(*seen & 2));
        *seen |= 2;
    } else if (!strcmp(name, "notCalled")) {
        /* Independently known peak: argument + constant on each branch.
         * The adapter has already compared this to the real b->stack_size. */
        assert(nesting == 2 && a->max_depth == 2);
        assert(!(*seen & 4));
        *seen |= 4;
    } else {
        assert(nesting == 0 && !(*seen & 1));
        *seen |= 1;
    }
}

static void test_engine_view(void)
{
    static const char source[] =
        "function outer(x) {                                   \n"
        "  function notCalled(y) { return y ? y+1 : y+2; }     \n"
        "  try { if (x) return notCalled(x); throw 1; }        \n"
        "  catch (e) { return e; }                            \n"
        "  finally { x += 2; }                                \n"
        "}                                                   \n"
        "throw 99;                                           \n";
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx;
    JSValue compiled;
    unsigned seen = 0;

    assert(rt);
    JS_SetDumpFlags(rt, JS_ABORT_ON_LEAKS);
    assert((JS_GetDumpFlags(rt) & JS_ABORT_ON_LEAKS) == JS_ABORT_ON_LEAKS);
    ctx = JS_NewContext(rt);
    assert(ctx);
    assert(qn_decode_compiled(ctx, JS_UNDEFINED, visit, &seen) == -1 && seen == 0);
    compiled = JS_Eval(ctx, source, sizeof(source) - 1, "<decode_test>",
                       JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    assert(!JS_IsException(compiled));
    assert(qn_decode_compiled(ctx, compiled, visit, &seen) == 0 && seen == 7);
    assert(!JS_HasException(ctx));
    JS_FreeValue(ctx, compiled);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
}

int main(void)
{
    test_cfg();
    test_regions();
    test_gosub();
    test_rejections();
    test_engine_view();
    puts("decode_test: CFG, stack, regions, finally, rejection, and compile-only bridge passed");
    return 0;
}
