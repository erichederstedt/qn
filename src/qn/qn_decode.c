#include "qn_decode.h"

#include <limits.h>
#include <stdarg.h>
#include <stdlib.h>

static const QnOpcodeInfo opcodes[] = {
#define DEF(id, size, pop, push, fmt) { #id, size, pop, push, QN_FMT_##fmt },
#define def(id, size, pop, push, fmt)
#include "quickjs-opcode.h"
};
_Static_assert(sizeof(opcodes) / sizeof(*opcodes) == QN_OP_COUNT, "opcode table order");

const QnOpcodeInfo *qn_opcode_info(int opcode)
{
    return (unsigned)opcode < QN_OP_COUNT ? &opcodes[opcode] : NULL;
}

const char *qn_decode_reason_name(QnDecodeReason reason)
{
    switch (reason) {
    case QN_DECODE_OK: return "ok";
    case QN_DECODE_BAD_INPUT: return "bad_input";
    case QN_DECODE_NOMEM: return "no_memory";
    case QN_DECODE_BAD_OPCODE: return "bad_opcode";
    case QN_DECODE_TRUNCATED: return "truncated";
    case QN_DECODE_BAD_OPERAND: return "bad_operand";
    case QN_DECODE_BAD_TARGET: return "bad_target";
    case QN_DECODE_FALLTHROUGH: return "fallthrough";
    case QN_DECODE_UNDERFLOW: return "underflow";
    case QN_DECODE_OVERFLOW: return "overflow";
    case QN_DECODE_MERGE_DEPTH: return "merge_depth";
    case QN_DECODE_MERGE_SPECIAL: return "merge_special";
    case QN_DECODE_BAD_MARKER: return "bad_marker";
    case QN_DECODE_BAD_RET: return "bad_ret";
    case QN_DECODE_SPECIAL_OPERAND: return "special_operand";
    case QN_DECODE_UNSUPPORTED: return "unsupported";
    case QN_DECODE_UNREACHABLE: return "unreachable";
    case QN_DECODE_MAX_DEPTH: return "max_depth";
    case QN_DECODE_TREE_LIMIT: return "tree_limit";
    }
    return "unknown";
}

typedef enum Flow {
    NEXT, STOP, JUMP, CONDITIONAL, WITH, CATCH, GOSUB, RET, RESUME,
} Flow;

static Flow flow(QnOpcode op)
{
    switch (op) {
    case QN_OP_tail_call: case QN_OP_tail_call_method:
    case QN_OP_return: case QN_OP_return_undef: case QN_OP_return_async:
    case QN_OP_throw: case QN_OP_throw_error:
        return STOP;
    case QN_OP_goto: case QN_OP_goto8: case QN_OP_goto16:
        return JUMP;
    case QN_OP_if_true: case QN_OP_if_false:
    case QN_OP_if_true8: case QN_OP_if_false8:
        return CONDITIONAL;
    case QN_OP_with_get_var: case QN_OP_with_delete_var:
    case QN_OP_with_get_ref: case QN_OP_with_get_ref_undef:
    case QN_OP_with_make_ref: case QN_OP_with_put_var:
        return WITH;
    case QN_OP_catch: return CATCH;
    case QN_OP_gosub: return GOSUB;
    case QN_OP_ret: return RET;
    case QN_OP_initial_yield: case QN_OP_yield: case QN_OP_yield_star:
    case QN_OP_async_yield_star: case QN_OP_await:
        return RESUME;
    default:
        return NEXT;
    }
}

typedef struct Successor {
    int insn;
    QnEdgeKind kind;
} Successor;

/* RET successors are shared by all ret sites in a group and handled below. */
static int successors(const QnInstruction *insn, int i, Successor out[2])
{
    out[0] = (Successor){ i + 1, QN_EDGE_NEXT };
    switch (flow(insn->opcode)) {
    case STOP: case RET:
        return 0;
    case JUMP:
        out[0] = (Successor){ insn->target, QN_EDGE_JUMP };
        return 1;
    case CONDITIONAL: case WITH:
        out[1] = (Successor){ insn->target, QN_EDGE_TAKEN };
        return 2;
    case CATCH:
        out[1] = (Successor){ insn->target, QN_EDGE_HANDLER };
        return 2;
    case GOSUB:
        out[0].kind = QN_EDGE_CONTINUATION;
        out[1] = (Successor){ insn->target, QN_EDGE_GOSUB };
        return 2;
    case RESUME:
        out[0].kind = QN_EDGE_RESUME;
        return 1;
    case NEXT:
        return 1;
    }
    return 0;
}

/* Sparse persistent stack of special slots (ordinary JS values are implicit).
 * A producer is processed once; gosubs with the same entry use one canonical
 * token node. Thus equality of node indices implies equality of the complete
 * special-slot layout, without copying a stack for each instruction. */
typedef struct SpecialSlot {
    int slot;
    int prev;
    int marker;             /* nearest catch/iterator marker node, incl. self */
    int region;             /* region index, or -1 for a return token */
    int group;              /* finally group, or -1 for a marker */
} SpecialSlot;

typedef struct InsnState {
    int top;
    int group_at;           /* group whose entry is here, independent of op */
    int token_at;           /* canonical return token for that group */
    bool leader;
} InsnState;

typedef struct Decoder {
    QnDecoded *out;
    QnDecodeError *error;
    const QnBytecodeView *view;
    InsnState *state;
    SpecialSlot *slots;
    int slot_count;
    int *work;
    int work_count;
    int pc;                 /* current instruction, for diagnostics */
} Decoder;

static int fail(Decoder *d, QnDecodeReason reason, const char *format, ...)
{
    if (d->error) {
        va_list ap;
        d->error->reason = reason;
        d->error->pc = d->pc;
        d->error->opcode = d->pc < 0 ? QN_NO_INDEX : d->view->bytes[d->pc];
        va_start(ap, format);
        vsnprintf(d->error->detail, sizeof(d->error->detail), format, ap);
        va_end(ap);
    }
    return -1;
}

static void *alloc_array(size_t count, size_t item_size)
{
    if (count > SIZE_MAX / item_size)
        return NULL;
    return malloc(count * item_size);
}

static uint32_t read16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t read32(const uint8_t *p)
{
    return read16(p) | read16(p + 2) << 16;
}

static int label_target(Decoder *d, QnInstruction *insn, int base, int32_t diff)
{
    int64_t pc = (int64_t)base + diff;
    if (pc < 0 || pc >= d->out->byte_count ||
        (insn->target = d->out->pc_to_insn[pc]) == QN_NO_INDEX)
        return fail(d, QN_DECODE_BAD_TARGET, "target %lld is not an instruction",
                    (long long)pc);
    if (pc == 0 && insn->opcode == QN_OP_catch)
        return fail(d, QN_DECODE_BAD_TARGET, "catch offset zero is reserved for iterators");
    return 0;
}

static int bound(Decoder *d, uint32_t index, int count, const char *name)
{
    if (count < 0 || index >= (uint32_t)count)
        return fail(d, QN_DECODE_BAD_OPERAND, "%s index %u, limit %d",
                    name, (unsigned)index, count);
    return 0;
}

/* QuickJS encodes relative labels from the start of the label operand, not
 * from the opcode or from the subsequent instruction. */
static int decode_operands(Decoder *d, QnInstruction *insn)
{
    const QnBytecodeView *v = d->view;
    QnOpcode op = insn->opcode;
    QnOperandFormat fmt = opcodes[op].format;
    const uint8_t *p = v->bytes + insn->pc + 1;
    uint32_t *a = insn->operands;

    switch (fmt) {
    case QN_FMT_none: break;
    case QN_FMT_none_int: a[0] = (uint32_t)(op - QN_OP_push_0); break;
    case QN_FMT_i8: a[0] = (uint32_t)(int32_t)(int8_t)p[0]; break;
    case QN_FMT_i16: a[0] = (uint32_t)(int32_t)(int16_t)read16(p); break;
    case QN_FMT_u8: a[0] = p[0]; break;
    case QN_FMT_u16: case QN_FMT_npop: a[0] = read16(p); break;
    case QN_FMT_u32: case QN_FMT_i32: case QN_FMT_atom: a[0] = read32(p); break;
    case QN_FMT_u32x2: a[0] = read32(p); a[1] = read32(p + 4); break;
    case QN_FMT_npopx: a[0] = (uint32_t)(op - QN_OP_call0); break;
    case QN_FMT_npop_u16: a[0] = read16(p); a[1] = read16(p + 2); break;
    case QN_FMT_atom_u8: a[0] = read32(p); a[1] = p[4]; break;
    case QN_FMT_atom_u16:
        a[0] = read32(p);
        a[1] = read16(p + 4);
        if (op == QN_OP_make_loc_ref)
            return bound(d, a[1], v->local_count, "local");
        if (op == QN_OP_make_arg_ref)
            return bound(d, a[1], v->arg_count, "argument");
        if (op == QN_OP_make_var_ref_ref)
            return bound(d, a[1], v->closure_count, "closure");
        break;
    case QN_FMT_const: case QN_FMT_const8:
        a[0] = fmt == QN_FMT_const ? read32(p) : p[0];
        return bound(d, a[0], v->constant_count, "constant");
    case QN_FMT_loc: case QN_FMT_loc8:
        a[0] = fmt == QN_FMT_loc ? read16(p) : p[0];
        if (op == QN_OP_using_dispose || op == QN_OP_using_dispose_async)
            return bound(d, a[0] + 1, v->local_count, "disposal method local");
        return bound(d, a[0], v->local_count, "local");
    case QN_FMT_arg:
        a[0] = read16(p);
        return bound(d, a[0], v->arg_count, "argument");
    case QN_FMT_var_ref:
        a[0] = read16(p);
        return bound(d, a[0], v->closure_count, "closure");
    case QN_FMT_none_loc:
        if (op == QN_OP_get_loc0_loc1) {
            a[1] = 1;
            return bound(d, a[1], v->local_count, "second local");
        }
        a[0] = (uint32_t)(op - QN_OP_get_loc0) % 4;
        return bound(d, a[0], v->local_count, "local");
    case QN_FMT_none_arg:
        a[0] = (uint32_t)(op - QN_OP_get_arg0) % 4;
        return bound(d, a[0], v->arg_count, "argument");
    case QN_FMT_none_var_ref:
        a[0] = (uint32_t)(op - QN_OP_get_var_ref0) % 4;
        return bound(d, a[0], v->closure_count, "closure");
    case QN_FMT_label8:
        a[0] = (uint32_t)(int32_t)(int8_t)p[0];
        return label_target(d, insn, insn->pc + 1, (int32_t)a[0]);
    case QN_FMT_label16:
        a[0] = (uint32_t)(int32_t)(int16_t)read16(p);
        return label_target(d, insn, insn->pc + 1, (int32_t)a[0]);
    case QN_FMT_label:
        a[0] = read32(p);
        return label_target(d, insn, insn->pc + 1, (int32_t)a[0]);
    case QN_FMT_atom_label_u8:
        a[0] = read32(p);
        a[1] = read32(p + 4);
        a[2] = p[8];
        return label_target(d, insn, insn->pc + 5, (int32_t)a[1]);
    default:
        return fail(d, QN_DECODE_UNSUPPORTED, "operand format %d", fmt);
    }
    return 0;
}

static int slot_at(Decoder *d, int top, int slot)
{
    while (top >= 0 && d->slots[top].slot > slot)
        top = d->slots[top].prev;
    return top >= 0 && d->slots[top].slot == slot ? top : QN_NO_INDEX;
}

static int marker_at_top(Decoder *d, int top)
{
    return top < 0 ? QN_NO_INDEX : d->slots[top].marker;
}

static int active_region(Decoder *d, int top)
{
    int marker = marker_at_top(d, top);
    return marker < 0 ? QN_NO_INDEX : d->slots[marker].region;
}

static int push_region(Decoder *d, int top, int slot, int creator, int handler)
{
    int node = d->slot_count++, region = d->out->region_count++;
    d->out->regions[region] = (QnCatchRegion){
        handler < 0 ? QN_REGION_ITERATOR : QN_REGION_HANDLER,
        creator, slot, handler, active_region(d, top),
    };
    d->slots[node] = (SpecialSlot){ slot, top, node, region, QN_NO_INDEX };
    return node;
}

static bool is_iterator(Decoder *d, int node)
{
    return node >= 0 && d->slots[node].region >= 0 &&
           d->out->regions[d->slots[node].region].kind == QN_REGION_ITERATOR;
}

static int enqueue(Decoder *d, int i, int depth, int top)
{
    QnInstruction *dst = &d->out->insns[i];
    if (depth < 0)
        return fail(d, QN_DECODE_UNDERFLOW, "edge to pc %d has depth %d", dst->pc, depth);
    if (depth > QN_MAX_STACK)
        return fail(d, QN_DECODE_OVERFLOW, "edge to pc %d has depth %d", dst->pc, depth);
    if (dst->depth != QN_NO_INDEX) {
        if (dst->depth != depth)
            return fail(d, QN_DECODE_MERGE_DEPTH, "target pc %d: %d vs %d",
                        dst->pc, dst->depth, depth);
        if (d->state[i].top != top)
            return fail(d, QN_DECODE_MERGE_SPECIAL, "different marker/return slots at pc %d",
                        dst->pc);
        return 0;
    }
    dst->depth = depth;
    dst->region = active_region(d, top);
    d->state[i].top = top;
    d->work[d->work_count++] = i;
    if (depth > d->out->max_depth)
        d->out->max_depth = depth;
    return 0;
}

/* Start with compute_stack_size's ordinary depth rules, then handle the
 * interpreter cases that inspect, push or remove control slots. Ordinary
 * opcodes may not consume/rearrange an unmodeled special value. */
static int transfer(Decoder *d, int i)
{
    QnInstruction *insn = &d->out->insns[i];
    QnOpcode op = insn->opcode;
    const QnOpcodeInfo *info = &opcodes[op];
    int pop = info->pop, depth = insn->depth, top = d->state[i].top;
    int top_slot = top < 0 ? QN_NO_INDEX : d->slots[top].slot;
    int taken_depth, taken_top = top;
    Successor edges[2];
    int n = successors(insn, i, edges);
    int next_depth, j;

    d->pc = insn->pc;
    if (info->format == QN_FMT_npop || info->format == QN_FMT_npop_u16 ||
        info->format == QN_FMT_npopx)
        pop += (int)insn->operands[0];
    if (depth < pop)
        return fail(d, QN_DECODE_UNDERFLOW, "need %d slots, have %d", pop, depth);
    next_depth = taken_depth = depth - pop + info->push;
    if (next_depth > QN_MAX_STACK)
        return fail(d, QN_DECODE_OVERFLOW, "opcode leaves %d slots", next_depth);

    switch (op) {
    case QN_OP_catch:
        /* At the handler the marker is replaced by the exception. */
        top = push_region(d, top, depth, i, insn->target);
        break;
    case QN_OP_gosub: {
        InsnState *entry = &d->state[insn->target];
        if (entry->token_at < 0) {
            entry->token_at = d->slot_count++;
            d->slots[entry->token_at] = (SpecialSlot){
                depth, top, marker_at_top(d, top), QN_NO_INDEX, insn->gosub_group,
            };
        } else {
            const SpecialSlot *token = &d->slots[entry->token_at];
            if (token->slot != depth)
                return fail(d, QN_DECODE_MERGE_DEPTH, "gosub callers disagree at pc %d",
                            d->out->insns[insn->target].pc);
            if (token->prev != top)
                return fail(d, QN_DECODE_MERGE_SPECIAL, "gosub caller layouts disagree at pc %d",
                            d->out->insns[insn->target].pc);
        }
        taken_depth++;
        taken_top = entry->token_at;
        break;
    }
    case QN_OP_ret:
        if (top_slot != depth - 1 || d->slots[top].group < 0)
            return fail(d, QN_DECODE_BAD_RET, "ret does not consume a gosub token");
        /* No transfer can move/copy a token: popping it gives exactly the
         * depth and layout already checked at every caller continuation. */
        insn->gosub_group = d->slots[top].group;
        top = d->slots[top].prev;
        break;
    case QN_OP_for_of_start: case QN_OP_for_await_of_start:
        if (top_slot >= depth - 1)
            return fail(d, QN_DECODE_SPECIAL_OPERAND, "iterator input is a control slot");
        /* JS_CallInternal puts the marker *above* iter_obj and next. */
        top = push_region(d, top, depth + 1, i, QN_NO_INDEX);
        break;
    case QN_OP_drop: case QN_OP_nip: case QN_OP_nip1:
        if (top_slot > depth - pop)
            return fail(d, QN_DECODE_SPECIAL_OPERAND, "nip would move a control slot");
        if (top_slot == depth - pop)
            top = d->slots[top].prev;
        break;
    case QN_OP_nip_catch: {
        int marker = marker_at_top(d, top);
        if (marker < 0 || top_slot == depth - 1)
            return fail(d, QN_DECODE_BAD_MARKER, "nip_catch needs a marker below a result value");
        next_depth = d->slots[marker].slot + 1; /* replace marker with TOS */
        top = d->slots[marker].prev;
        break;
    }
    case QN_OP_dup3:
        if (top_slot < depth - 3)
            break;
        /* for-await-of: duplicate iter_obj/next/marker, then immediately
         * drop the copy of the marker before calling next. */
        if (top_slot != depth - 1 || !is_iterator(d, top) ||
            i + 1 == d->out->insn_count || d->out->insns[i + 1].opcode != QN_OP_drop)
            return fail(d, QN_DECODE_SPECIAL_OPERAND, "unmodeled dup3 of a control slot");
        top = push_region(d, top, next_depth - 1, i, QN_NO_INDEX);
        break;
    case QN_OP_iterator_close:
        if (top_slot == depth - 1 && is_iterator(d, top))
            top = d->slots[top].prev;
        else if (top_slot >= depth - 3)
            return fail(d, QN_DECODE_BAD_MARKER, "invalid iterator_close tuple");
        /* The compiler also emits a dummy (ordinary undefined) marker after
         * nip_catch when preserving a return value. */
        break;
    case QN_OP_for_of_next: {
        int marker_slot = depth - 1 - (int)insn->operands[0];
        if (marker_slot < 2)
            return fail(d, QN_DECODE_UNDERFLOW, "for_of_next iterator lies below stack");
        if (!is_iterator(d, slot_at(d, top, marker_slot)))
            return fail(d, QN_DECODE_BAD_MARKER, "for_of_next has no iterator marker in slot %d",
                        marker_slot);
        break;
    }
    case QN_OP_iterator_next: case QN_OP_iterator_call: {
        int marker = slot_at(d, top, depth - 2);
        if (top_slot == depth - 1 ||
            slot_at(d, top, depth - 3) >= 0 || slot_at(d, top, depth - 4) >= 0 ||
            (marker >= 0 && !is_iterator(d, marker)))
            return fail(d, QN_DECODE_SPECIAL_OPERAND, "invalid iterator call tuple");
        break;
    }
    case QN_OP_copy_data_properties: {
        unsigned mask = insn->operands[0];
        int offsets[] = { mask & 3, (mask >> 2) & 7, (mask >> 5) & 7 };
        for (j = 0; j < 3; j++) {
            int slot = depth - 1 - offsets[j];
            if (slot < 0)
                return fail(d, QN_DECODE_UNDERFLOW, "copy_data_properties reads below stack");
            if (slot_at(d, top, slot) >= 0)
                return fail(d, QN_DECODE_SPECIAL_OPERAND, "copy_data_properties reads a control slot");
        }
        break;
    }
    default:
        if (top_slot >= depth - pop)
            return fail(d, QN_DECODE_SPECIAL_OPERAND, "opcode uses control slot %d", top_slot);
        if (flow(op) == WITH) {
            /* On a miss only the with object is dropped. The successful
             * path can consume the RHS or leave an extra value/reference. */
            switch (op) {
            case QN_OP_with_put_var: taken_depth--; break;
            case QN_OP_with_get_var: case QN_OP_with_delete_var: taken_depth++; break;
            default: taken_depth += 2; break;
            }
        }
        break;
    }

    insn->depth_out = next_depth;
    if (next_depth > d->out->max_depth)
        d->out->max_depth = next_depth;
    if (n > 0 && edges[0].kind == QN_EDGE_NEXT &&
        insn->region != active_region(d, top))
        d->state[i + 1].leader = true;
    if (n > 0 && enqueue(d, edges[0].insn, next_depth, top))
        return -1;
    if (n > 1 && enqueue(d, edges[1].insn, taken_depth, taken_top))
        return -1;
    return 0;
}

static int build_cfg(Decoder *d)
{
    QnDecoded *a = d->out;
    size_t edge_count = 0;
    int i, j, block, edge;
    Successor next[2];

    for (i = 0; i < a->insn_count; i++) {
        if (d->state[i].leader)
            a->block_count++;
        if (i + 1 == a->insn_count || d->state[i + 1].leader)
            edge_count += successors(&a->insns[i], i, next);
        if (a->insns[i].opcode == QN_OP_gosub)
            edge_count++; /* shared ret edges, counted just once per call */
    }
    if (edge_count > INT_MAX)
        return fail(d, QN_DECODE_UNSUPPORTED, "too many CFG edges");
    a->edge_count = (int)edge_count;
    a->blocks = alloc_array(a->block_count, sizeof(*a->blocks));
    a->edges = edge_count ? alloc_array(edge_count, sizeof(*a->edges)) : NULL;
    if (!a->blocks || (edge_count && !a->edges))
        return fail(d, QN_DECODE_NOMEM, "CFG allocation");

    block = QN_NO_INDEX;
    for (i = 0; i < a->insn_count; i++) {
        if (d->state[i].leader)
            a->blocks[++block].first = i;
        a->insns[i].block = block;
        a->blocks[block].end = i + 1;
    }
    edge = 0;
    for (j = 0; j < a->gosub_count; j++) {
        QnGosubGroup *g = &a->gosubs[j];
        g->first_return_edge = edge;
        edge += g->return_count;
        g->return_count = 0;
    }
    for (i = 0; i < a->insn_count; i++) {
        if (a->insns[i].opcode == QN_OP_gosub) {
            QnGosubGroup *g = &a->gosubs[a->insns[i].gosub_group];
            a->edges[g->first_return_edge + g->return_count++] =
                (QnEdge){ a->insns[i + 1].block, QN_EDGE_RET };
        }
    }
    for (block = 0; block < a->block_count; block++) {
        QnBlock *b = &a->blocks[block];
        i = b->end - 1;
        if (a->insns[i].opcode == QN_OP_ret) {
            const QnGosubGroup *g = &a->gosubs[a->insns[i].gosub_group];
            b->first_edge = g->first_return_edge;
            b->edge_count = g->return_count;
        } else {
            b->first_edge = edge;
            b->edge_count = successors(&a->insns[i], i, next);
            for (j = 0; j < b->edge_count; j++)
                a->edges[edge++] = (QnEdge){ a->insns[next[j].insn].block, next[j].kind };
        }
    }
    return 0;
}

void qn_decode_free(QnDecoded *a)
{
    free(a->gosubs);
    free(a->regions);
    free(a->edges);
    free(a->blocks);
    free(a->pc_to_insn);
    free(a->insns);
    *a = (QnDecoded){ 0 };
}

int qn_decode(const QnBytecodeView *view, QnDecoded *out, QnDecodeError *error)
{
    Decoder d = { .out = out, .error = error, .view = view, .pc = QN_NO_INDEX };
    int region_capacity = 0, gosub_capacity = 0;
    int pc, i, status = -1;

    if (error)
        *error = (QnDecodeError){ .pc = QN_NO_INDEX, .opcode = QN_NO_INDEX };
    if (!out)
        return fail(&d, QN_DECODE_BAD_INPUT, "no output");
    *out = (QnDecoded){ 0 };
    if (!view || !view->bytes || view->byte_count <= 0 ||
        view->stack_size < 0 || view->stack_size > QN_MAX_STACK ||
        view->local_count < 0 || view->arg_count < 0 || view->closure_count < 0 ||
        view->constant_count < 0)
        return fail(&d, QN_DECODE_BAD_INPUT, "invalid bytecode view");
    out->byte_count = view->byte_count;

    /* First walk validates lengths before any operand reads, and sizes the
     * instruction/scratch tables by instruction count, not byte count. */
    for (pc = 0; pc < view->byte_count; ) {
        int op = view->bytes[pc];
        d.pc = pc;
        if (op == QN_OP_invalid || op >= QN_OP_COUNT)
            goto invalid_opcode;
        if (opcodes[op].size > view->byte_count - pc)
            goto truncated;
        if (op == QN_OP_catch || op == QN_OP_for_of_start ||
            op == QN_OP_for_await_of_start || op == QN_OP_dup3)
            region_capacity++;
        if (op == QN_OP_gosub)
            gosub_capacity++;
        out->insn_count++;
        pc += opcodes[op].size;
    }
    d.pc = QN_NO_INDEX;
    out->insns = alloc_array(out->insn_count, sizeof(*out->insns));
    out->pc_to_insn = alloc_array(out->byte_count, sizeof(*out->pc_to_insn));
    d.state = alloc_array(out->insn_count, sizeof(*d.state));
    d.work = alloc_array(out->insn_count, sizeof(*d.work));
    if (region_capacity)
        out->regions = alloc_array(region_capacity, sizeof(*out->regions));
    if (gosub_capacity)
        out->gosubs = alloc_array(gosub_capacity, sizeof(*out->gosubs));
    if (region_capacity || gosub_capacity)
        d.slots = alloc_array(region_capacity + gosub_capacity, sizeof(*d.slots));
    if (!out->insns || !out->pc_to_insn || !d.state || !d.work ||
        (region_capacity && !out->regions) || (gosub_capacity && !out->gosubs) ||
        ((region_capacity || gosub_capacity) && !d.slots)) {
        fail(&d, QN_DECODE_NOMEM, "instruction table allocation");
        goto done;
    }
    for (pc = 0; pc < out->byte_count; pc++)
        out->pc_to_insn[pc] = QN_NO_INDEX;
    for (i = 0, pc = 0; i < out->insn_count; i++) {
        QnOpcode op = (QnOpcode)view->bytes[pc];
        out->pc_to_insn[pc] = i;
        out->insns[i] = (QnInstruction){
            .pc = pc, .opcode = op, .target = QN_NO_INDEX, .depth = QN_NO_INDEX,
            .gosub_group = QN_NO_INDEX,
        };
        d.state[i] = (InsnState){ QN_NO_INDEX, QN_NO_INDEX, QN_NO_INDEX, false };
        pc += opcodes[op].size;
    }
    d.state[0].leader = true;
    for (i = 0; i < out->insn_count; i++) {
        QnInstruction *insn = &out->insns[i];
        Flow f = flow(insn->opcode);
        Successor next[2];
        int j, n;
        bool needs_target = f == JUMP || f == CONDITIONAL || f == WITH ||
                            f == CATCH || f == GOSUB;
        d.pc = insn->pc;
        if (decode_operands(&d, insn))
            goto done;
        if (needs_target != (insn->target >= 0) ||
            (!view->resumable && (f == RESUME || insn->opcode == QN_OP_return_async))) {
            fail(&d, QN_DECODE_UNSUPPORTED, "unexpected control flow");
            goto done;
        }
        if (needs_target)
            d.state[insn->target].leader = true;
        if (f != NEXT && i + 1 < out->insn_count)
            d.state[i + 1].leader = true;
        n = successors(insn, i, next);
        for (j = 0; j < n; j++) {
            if (next[j].insn >= out->insn_count) {
                fail(&d, QN_DECODE_FALLTHROUGH, "missing next instruction");
                goto done;
            }
        }
        if (f == GOSUB) {
            int *group = &d.state[insn->target].group_at;
            if (*group == QN_NO_INDEX) {
                *group = out->gosub_count++;
                out->gosubs[*group] = (QnGosubGroup){ .entry = insn->target };
            }
            insn->gosub_group = *group;
            out->gosubs[*group].return_count++;
        }
    }
    if (enqueue(&d, 0, 0, QN_NO_INDEX))
        goto done;
    while (d.work_count > 0) {
        if (transfer(&d, d.work[--d.work_count]))
            goto done;
    }
    for (i = 0; i < out->insn_count; i++) {
        if (out->insns[i].depth == QN_NO_INDEX) {
            d.pc = out->insns[i].pc;
            fail(&d, QN_DECODE_UNREACHABLE, "instruction depth was not validated");
            goto done;
        }
    }
    d.pc = QN_NO_INDEX;
    if (out->max_depth != view->stack_size) {
        fail(&d, QN_DECODE_MAX_DEPTH, "computed %d, engine stack_size %d",
             out->max_depth, view->stack_size);
        goto done;
    }
    status = build_cfg(&d);
    goto done;

invalid_opcode:
    fail(&d, QN_DECODE_BAD_OPCODE, "invalid final opcode %u", (unsigned)view->bytes[pc]);
    goto done;
truncated:
    fail(&d, QN_DECODE_TRUNCATED, "operand crosses the end of bytecode");
done:
    free(d.work);
    free(d.slots);
    free(d.state);
    if (status)
        qn_decode_free(out);
    return status;
}

void qn_decode_dump(FILE *out, const QnDecoded *a)
{
    static const char *const edge_names[] = {
        "next", "jump", "taken", "handler-seed", "gosub",
        "continuation-seed", "ret", "resume",
    };
    int i, j;

    fprintf(out, "  bytes=%d instructions=%d blocks=%d max_depth=%d regions=%d gosub_groups=%d\n",
            a->byte_count, a->insn_count, a->block_count, a->max_depth,
            a->region_count, a->gosub_count);
    for (i = 0; i < a->region_count; i++) {
        const QnCatchRegion *r = &a->regions[i];
        fprintf(out, "  region R%d: %s creator=%d slot=%d parent=%d handler=%d\n",
                i, r->kind == QN_REGION_HANDLER ? "catch" : "iterator",
                a->insns[r->creator].pc, r->slot, r->parent,
                r->handler < 0 ? -1 : a->insns[r->handler].pc);
    }
    for (i = 0; i < a->block_count; i++) {
        const QnBlock *b = &a->blocks[i];
        fprintf(out, "  B%d:", i);
        for (j = 0; j < b->edge_count; j++) {
            const QnEdge *e = &a->edges[b->first_edge + j];
            fprintf(out, " %s:B%d", edge_names[e->kind], e->block);
        }
        fputc('\n', out);
        for (j = b->first; j < b->end; j++) {
            const QnInstruction *insn = &a->insns[j];
            const QnOpcodeInfo *info = &opcodes[insn->opcode];
            fprintf(out, "    %5d %-23s depth=%d->%d region=%d",
                    insn->pc, info->name, insn->depth, insn->depth_out, insn->region);
            if (info->format != QN_FMT_none)
                fprintf(out, " operands=[0x%x,0x%x,0x%x]", (unsigned)insn->operands[0],
                        (unsigned)insn->operands[1], (unsigned)insn->operands[2]);
            if (insn->target >= 0)
                fprintf(out, " target=%d", a->insns[insn->target].pc);
            if (insn->gosub_group >= 0)
                fprintf(out, " finally=%d", insn->gosub_group);
            fputc('\n', out);
        }
    }
}
