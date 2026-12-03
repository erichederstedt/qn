#ifndef QN_DECODE_H
#define QN_DECODE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/* Use the final opcode numbering: temporary opcodes alias the short ones
 * in the compiler's earlier passes and are not part of this table. */
typedef enum QnOpcode {
#define DEF(id, size, pop, push, fmt) QN_OP_##id,
#define def(id, size, pop, push, fmt)
#include "quickjs-opcode.h"
    QN_OP_COUNT
} QnOpcode;

typedef enum QnOperandFormat {
#define FMT(fmt) QN_FMT_##fmt,
#include "quickjs-opcode.h"
} QnOperandFormat;

typedef struct QnOpcodeInfo {
    const char *name;
    uint8_t size;
    uint8_t pop;
    uint8_t push;
    QnOperandFormat format;
} QnOpcodeInfo;

const QnOpcodeInfo *qn_opcode_info(int opcode);

enum { QN_NO_INDEX = -1, QN_MAX_STACK = 65534 };

/* A borrowed view of the engine's *final* bytecode. The result owns its
 * arrays and does not borrow anything from the view. This is a structural and
 * operand-stack analysis, not a JS value/type or untrusted-bytecode verifier. */
typedef struct QnBytecodeView {
    const uint8_t *bytes;
    int byte_count;
    int stack_size;
    int local_count;
    int arg_count;
    int closure_count;
    int constant_count;
    bool resumable;
} QnBytecodeView;

typedef struct QnInstruction {
    int pc;                 /* byte offset; all other references are indices */
    QnOpcode opcode;
    /* Operands in encoding order (signed immediates sign-extended into
     * uint32_t); implicit short operands are expanded. Labels are resolved
     * separately into target, an instruction index. */
    uint32_t operands[3];
    int target;
    int depth;              /* on entry, before consuming operands */
    int depth_out;          /* after the canonical effect, before edge deltas */
    int region;             /* innermost active marker on entry, or -1 */
    int block;
    int gosub_group;        /* common finally entry, on gosub and ret only */
} QnInstruction;

typedef enum QnEdgeKind {
    QN_EDGE_NEXT,
    QN_EDGE_JUMP,
    QN_EDGE_TAKEN,          /* taken conditional or successful with lookup */
    QN_EDGE_HANDLER,        /* synthetic seed: exception replaces the marker */
    QN_EDGE_GOSUB,
    QN_EDGE_CONTINUATION,   /* synthetic sizing edge, not a direct transfer */
    QN_EDGE_RET,
    QN_EDGE_RESUME,         /* compiler's logical post-resume state */
} QnEdgeKind;

typedef struct QnEdge {
    int block;              /* successor; its first instruction gives depth */
    QnEdgeKind kind;
} QnEdge;

typedef struct QnBlock {
    int first;              /* instruction span [first, end) */
    int end;
    int first_edge;
    int edge_count;
} QnBlock;

typedef enum QnRegionKind {
    QN_REGION_HANDLER,
    QN_REGION_ITERATOR,     /* JS_TAG_CATCH_OFFSET with operand zero */
} QnRegionKind;

typedef struct QnCatchRegion {
    QnRegionKind kind;
    int creator;            /* instruction that pushed the marker */
    int slot;               /* 0-based operand-stack slot */
    int handler;            /* instruction index (-1 for iterator cleanup) */
    int parent;             /* enclosing marker index, or -1 */
} QnCatchRegion;

typedef struct QnGosubGroup {
    int entry;              /* finally entry instruction */
    /* Each RET of this group shares this span of QN_EDGE_RET edges, one
     * per gosub. The call site is immediately before the target block's
     * first instruction. No block references the span if there is no ret. */
    int first_return_edge;
    int return_count;
} QnGosubGroup;

typedef struct QnDecoded {
    QnInstruction *insns;
    int *pc_to_insn;        /* byte_count entries, -1 at an operand byte */
    QnBlock *blocks;
    /* Normal/explicit edges. Exceptional flow is represented compactly by
     * insns[i].region + the parent chain (skip iterator regions to find the
     * handler), not by per-throwable-block edges. This is entry state, not
     * the live stack/ownership at a throw within an opcode. */
    QnEdge *edges;
    QnCatchRegion *regions;
    QnGosubGroup *gosubs;
    int byte_count;
    int insn_count;
    int block_count;
    int edge_count;
    int region_count;
    int gosub_count;
    int max_depth;
} QnDecoded;

typedef enum QnDecodeReason {
    QN_DECODE_OK,
    QN_DECODE_BAD_INPUT,
    QN_DECODE_NOMEM,
    QN_DECODE_BAD_OPCODE,
    QN_DECODE_TRUNCATED,
    QN_DECODE_BAD_OPERAND,
    QN_DECODE_BAD_TARGET,
    QN_DECODE_FALLTHROUGH,
    QN_DECODE_UNDERFLOW,
    QN_DECODE_OVERFLOW,
    QN_DECODE_MERGE_DEPTH,
    QN_DECODE_MERGE_SPECIAL,
    QN_DECODE_BAD_MARKER,
    QN_DECODE_BAD_RET,
    QN_DECODE_SPECIAL_OPERAND,
    QN_DECODE_UNSUPPORTED,
    QN_DECODE_UNREACHABLE,
    QN_DECODE_MAX_DEPTH,
    QN_DECODE_TREE_LIMIT,
} QnDecodeReason;

typedef struct QnDecodeError {
    QnDecodeReason reason;
    int pc;
    int opcode;
    char detail[128];
} QnDecodeError;

const char *qn_decode_reason_name(QnDecodeReason reason);
/* Supply a fresh (or freed) out. Returns 0 on success; on -1, out is empty
 * and error (optional) describes the first failed invariant. */
int qn_decode(const QnBytecodeView *view, QnDecoded *out, QnDecodeError *error);
void qn_decode_free(QnDecoded *analysis);
void qn_decode_dump(FILE *out, const QnDecoded *analysis);

/* Read-only engine bridge for a single b, for the future native driver. */
struct JSFunctionBytecode;
int qn_decode_bytecode(const struct JSFunctionBytecode *b, QnDecoded *out,
                       QnDecodeError *error);

#endif /* QN_DECODE_H */
