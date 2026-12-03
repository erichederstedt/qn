#ifndef QN_H
#define QN_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "quickjs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* JSStackFrame remains the engine frame.  Native entries borrow it and its
 * buffers for the duration of the call; they never own or free the frame. */
typedef struct JSStackFrame {
    struct JSStackFrame *prev_frame;
    JSValue cur_func;
    JSValue *arg_buf;
    JSValue *var_buf;
    struct JSVarRef **var_refs;
    uint8_t *cur_pc;
    uint16_t var_ref_count;
    uint16_t arg_count;
    bool is_strict_mode;
    bool is_constructor;
    JSValue *cur_sp;
    struct JSGCObjectHeader *cur_gc_obj;
} JSStackFrame;

struct JSFunctionBytecode;
struct QnMemImage;

/* Process-local bytecode cache, zeroed with JSFunctionBytecode and never
 * serialized. The rejection does not occupy bits in B1's qn_state. */
typedef struct QnMemCache {
    struct QnMemImage *image;
    uint16_t rejection;
    uint16_t blocker_plus_one;
} QnMemCache;

/* The entry returns an owned JSValue, exactly like OP_return.  On
 * JS_EXCEPTION it must leave the pending exception in ctx. */
typedef JSValue QnEntry(JSContext *ctx, JSStackFrame *sf,
                        JSValueConst this_obj, JSValueConst new_target,
                        int argc, JSValueConst *argv, int flags);

typedef enum QnMode {
    QN_MODE_INTERP = 0,
    QN_MODE_MEM = 1,
    QN_MODE_DLL = 2,
} QnMode;

/* Parse the process environment once.  qn-run calls this before evaluating;
 * engine users get the same validation lazily on their first bytecode call. */
int qn_policy_init(void);
QnMode qn_policy_mode(void);
uint32_t qn_policy_threshold(void);
int qn_policy_stats_enabled(void);
int qn_policy_strict_enabled(void);

void qn_policy_note_compiled(void);
void qn_policy_note_native_call(int is_exception);
void qn_policy_dump_stats(FILE *out);

/* Install or clear a hand-written/native-driver entry on a bytecode function.
 * The function object remains owned by the caller. */
int qn_set_native(JSContext *ctx, JSValueConst func_obj, QnEntry *entry);

/* Engine-private bridge, implemented by qn_glue.inc.  A zero return selects
 * the interpreter. A nonzero return stores the native result in *ret_val;
 * on a generated exception, *sp includes the transferred operand prefix. */
int qn_try_native(JSContext *ctx, struct JSFunctionBytecode *b,
                  JSStackFrame *sf, JSValueConst this_obj,
                  JSValueConst new_target, int argc, JSValueConst *argv,
                  int flags, JSValue *ret_val, JSValue **sp);

struct QnDecoded;
struct QnDecodeError;
/* Called once per visited function, including uncalled nested functions.
 * The name and analysis/error are borrowed for the duration of this call.
 * Exactly one of analysis/error is non-null. */
typedef void QnDecodeVisitor(void *opaque, const char *name, int nesting,
                             const struct QnDecoded *analysis,
                             const struct QnDecodeError *error);
/* Borrow the result of JS_Eval(..., JS_EVAL_FLAG_COMPILE_ONLY). Walk the root
 * script/module's constant-pool tree (not imported modules). Returns -1 on
 * an invalid root, incomplete traversal, or any rejected function. */
int qn_decode_compiled(JSContext *ctx, JSValueConst compiled,
                       QnDecodeVisitor *visitor, void *opaque);

/* Emitter operand is struct QnEmitter *; the B1 dummy also accepts NULL. */
typedef int QnEmitOpcode(void *opaque);

/* The generator requires one distinct emitter symbol per opcode. In C this
 * can introduce either a declaration or the definition of its thin shim. */
#define QN_REGISTER_OP(opcode, emitter) int emitter(void *opaque)

#ifdef __cplusplus
}
#endif

#endif /* QN_H */
