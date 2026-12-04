#ifndef QN_EMIT_CORE_H
#define QN_EMIT_CORE_H

#include "qn.h"
#include "qn_decode.h"

/* v2: call leaves fn/current argv owned by the caller on JS_EXCEPTION;
 * exception_stack transfers their (and other live operands') cleanup. */
#define QN_HELPERS_ABI_VERSION 2u

/* The generated prelude declares this same table from the same numbered
 * entries. See docs/ADDING_AN_OPCODE.md for the append-only ABI convention. */
typedef struct QnHelpers {
    uint32_t abi_version;
#define QN_HELPER(slot, ret, name, args) ret (*name) args;
#include "qn_helpers_all.def"
#undef QN_HELPER
} QnHelpers;

typedef enum QnFallback {
    QN_FB_NONE,
    QN_FB_NO_NATIVE,
    QN_FB_THRESHOLD,
    QN_FB_GENERATOR,
    QN_FB_ASYNC_FUNCTION,
    QN_FB_ASYNC_GENERATOR,
    QN_FB_MODULE_INIT,
    QN_FB_INVALID_MODE,
    QN_FB_SPECIAL_FRAME,
    QN_FB_STACK_BUDGET,
    QN_FB_SIZE_LIMIT,
    QN_FB_DECODE,
    QN_FB_UNSUPPORTED,
    QN_FB_UNSUPPORTED_FLOW,
    QN_FB_RESOURCE,
    QN_FB_SOURCE_IO,
    QN_FB_LINT_ERROR,
    QN_FB_COMPILE_ERROR,
    QN_FB_RELOCATE_ERROR,
    QN_FB_HELPER_ABI,
    QN_FB_COUNT,
} QnFallback;

/* Bounds for the initial backend, not for the interpreter/decoder. */
enum {
    QN_MEM_MAX_BYTES = 4096,
    QN_MEM_MAX_STACK = 32,
    QN_MEM_STACK_RESERVE = 32 * 1024,
};

/* Borrow successful B2 analysis. On success *source is malloc-owned.
 * On failure no C/entry escapes, and *blocker is an opcode or QN_NO_INDEX. */
QnFallback qn_emit_function(const QnDecoded *analysis, char **source, int *blocker);

typedef struct QnEmitter QnEmitter;

const QnInstruction *qn_emit_insn(const QnEmitter *e);
int qn_emit_target_block(const QnEmitter *e);
int qn_emit_target_pc(const QnEmitter *e);
int qn_emit_next_pc(const QnEmitter *e);
void qn_emitf(QnEmitter *e, const char *fmt, ...);
/* Emit the post-instruction bytecode PC before a potentially effectful call. */
void qn_emit_pc(QnEmitter *e);
/* Return the handoff label suffix for an error with [0, live) still owned. */
int qn_emit_exception(QnEmitter *e, int live);
/* Reserve reusable mutable argv scratch (at least one slot for call0). */
void qn_emit_need_argv(QnEmitter *e, int count);

#endif
