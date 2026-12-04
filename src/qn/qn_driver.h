#ifndef QN_DRIVER_H
#define QN_DRIVER_H

#include "qn_emit_core.h"

typedef struct QnMemImage QnMemImage;

typedef struct QnCompileDiagnostic {
    char message[256];
} QnCompileDiagnostic;

/* Compile only emitted C, without calling into JS. On success the image
 * owns the relocated entry and has one reference. On error both are NULL. */
QnFallback qn_mem_compile(const char *source, const QnHelpers *helpers,
                          QnMemImage **image, QnEntry **entry,
                          QnCompileDiagnostic *diagnostic);
/* Image references stay on the bytecode runtime's owning thread. NULL is OK. */
void qn_mem_retain(QnMemImage *image);
void qn_mem_release(QnMemImage *image);
uint64_t qn_compile_clock_us(void);

int qn_policy_lint_enabled(void);
int qn_policy_keep_c_enabled(void);
const char *qn_fallback_name(QnFallback reason);
void qn_policy_note_fallback(QnFallback reason, int opcode);
void qn_policy_note_compile_attempt(uint64_t elapsed_us);
void qn_policy_note_compiled_opcodes(const QnDecoded *analysis);

#ifdef QN_MEM_TESTING
/* Only linked into the isolated C harness. The next actual TCC compile
 * receives invalid C, after the genuine source has still passed lint. */
extern bool qn_test_fail_compilation;
#endif

#endif
