#include "qn_driver.h"

#include <ctype.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

typedef struct QnPolicy {
    int valid;
    QnMode mode;
    uint32_t threshold;
    int stats;
    int strict;
    int lint;
    int keep_c;
    atomic_uint_fast64_t compiled_functions;
    atomic_uint_fast64_t compile_attempts;
    atomic_uint_fast64_t compile_time_us;
    atomic_uint_fast64_t native_calls;
    atomic_uint_fast64_t native_exceptions;
    atomic_uint_fast64_t fallback_reasons[QN_FB_COUNT];
    atomic_uint_fast64_t compiled_opcodes[QN_OP_COUNT];
    atomic_uint_fast64_t fallback_opcodes[QN_OP_COUNT];
} QnPolicy;

static QnPolicy qn_policy;
/* 0 = not started, 1 = one thread parsing, 2 = ready. */
static atomic_int qn_policy_init_state;

static int qn_parse_bool(const char *name, int default_value, int *out)
{
    const char *value = getenv(name);
    if (!value || !*value) {
        *out = default_value;
        return 0;
    }
    if (!strcmp(value, "0") || !strcmp(value, "1")) {
        *out = value[0] - '0';
        return 0;
    }
    fprintf(stderr, "qn: %s must be 0 or 1, got '%s'\n", name, value);
    return -1;
}

static int qn_policy_parse(void)
{
    const char *mode;
    const char *threshold;
    char *end;
    unsigned long long parsed;

    qn_policy.valid = 0;
    qn_policy.mode = QN_MODE_INTERP;
    qn_policy.threshold = 0;

    mode = getenv("QN_MODE");
    if (!mode || !*mode || !strcmp(mode, "interp")) {
        qn_policy.mode = QN_MODE_INTERP;
    } else if (!strcmp(mode, "mem")) {
        qn_policy.mode = QN_MODE_MEM;
    } else if (!strcmp(mode, "dll")) {
        /* D1 owns actual DLL generation.  Until then every ordinary function
         * without a manually installed entry falls back safely. */
        qn_policy.mode = QN_MODE_DLL;
    } else {
        fprintf(stderr, "qn: QN_MODE must be interp, mem or dll, got '%s'\n", mode);
        return -1;
    }

    threshold = getenv("QN_THRESHOLD");
    if (threshold && *threshold) {
        const char *number = threshold;
        /* strtoull accepts '-' and may wrap a negative input into range. */
        while (isspace((unsigned char)*number))
            number++;
        errno = 0;
        parsed = strtoull(number, &end, 10);
        if (*number == '-' || errno || end == number || *end || parsed > UINT32_C(0x7ffffffe)) {
            fprintf(stderr, "qn: QN_THRESHOLD must be an integer in [0, 2147483646], got '%s'\n",
                    threshold);
            return -1;
        }
        qn_policy.threshold = (uint32_t)parsed;
    }
    if (qn_parse_bool("QN_STATS", 0, &qn_policy.stats) ||
        qn_parse_bool("QN_STRICT", 0, &qn_policy.strict) ||
        qn_parse_bool("QN_LINT", 0, &qn_policy.lint) ||
        qn_parse_bool("QN_KEEP_C", 0, &qn_policy.keep_c))
        return -1;

    qn_policy.valid = 1;
    return 0;
}

int qn_policy_init(void)
{
    int expected;
    int result;

    if (atomic_load_explicit(&qn_policy_init_state, memory_order_acquire) == 2)
        return qn_policy.valid ? 0 : -1;

    expected = 0;
    if (atomic_compare_exchange_strong_explicit(&qn_policy_init_state, &expected, 1,
                                                memory_order_acq_rel,
                                                memory_order_acquire)) {
        result = qn_policy_parse();
        atomic_store_explicit(&qn_policy_init_state, 2, memory_order_release);
        return result;
    }
    while (atomic_load_explicit(&qn_policy_init_state, memory_order_acquire) != 2) {
        /* Another runtime/thread is completing the one-time parse. */
    }
    return qn_policy.valid ? 0 : -1;
}

QnMode qn_policy_mode(void)
{
    if (qn_policy_init())
        return QN_MODE_INTERP;
    return qn_policy.mode;
}

uint32_t qn_policy_threshold(void)
{
    return qn_policy.threshold;
}

int qn_policy_stats_enabled(void)
{
    return qn_policy.stats;
}

int qn_policy_strict_enabled(void)
{
    return qn_policy.strict;
}

int qn_policy_lint_enabled(void)
{
    return qn_policy.lint;
}

int qn_policy_keep_c_enabled(void)
{
    return qn_policy.keep_c;
}

static void qn_count(atomic_uint_fast64_t *counter)
{
    atomic_fetch_add_explicit(counter, 1, memory_order_relaxed);
}

static uint64_t qn_count_load(const atomic_uint_fast64_t *counter)
{
    return (uint64_t)atomic_load_explicit(counter, memory_order_relaxed);
}

void qn_policy_note_compiled(void)
{
    qn_count(&qn_policy.compiled_functions);
}

void qn_policy_note_native_call(int is_exception)
{
    qn_count(&qn_policy.native_calls);
    if (is_exception)
        qn_count(&qn_policy.native_exceptions);
}

static const char *const qn_fallback_names[QN_FB_COUNT] = {
    [QN_FB_NO_NATIVE] = "no_native",
    [QN_FB_THRESHOLD] = "threshold",
    [QN_FB_GENERATOR] = "generator",
    [QN_FB_ASYNC_FUNCTION] = "async_function",
    [QN_FB_ASYNC_GENERATOR] = "async_generator",
    [QN_FB_MODULE_INIT] = "module_init",
    [QN_FB_INVALID_MODE] = "invalid_mode",
    [QN_FB_SPECIAL_FRAME] = "special_frame",
    [QN_FB_STACK_BUDGET] = "stack_budget",
    [QN_FB_SIZE_LIMIT] = "size_limit",
    [QN_FB_DECODE] = "decode",
    [QN_FB_UNSUPPORTED] = "unsupported_opcode",
    [QN_FB_UNSUPPORTED_FLOW] = "unsupported_flow",
    [QN_FB_RESOURCE] = "resource",
    [QN_FB_SOURCE_IO] = "source_io",
    [QN_FB_LINT_ERROR] = "lint_error",
    [QN_FB_COMPILE_ERROR] = "compile_error",
    [QN_FB_RELOCATE_ERROR] = "relocate_error",
    [QN_FB_HELPER_ABI] = "helper_abi",
};

const char *qn_fallback_name(QnFallback reason)
{
    return qn_fallback_names[reason];
}

void qn_policy_note_compile_attempt(uint64_t elapsed_us)
{
    qn_count(&qn_policy.compile_attempts);
    atomic_fetch_add_explicit(&qn_policy.compile_time_us, elapsed_us, memory_order_relaxed);
}

void qn_policy_note_compiled_opcodes(const QnDecoded *a)
{
    int i;
    for (i = 0; i < a->insn_count; i++)
        qn_count(&qn_policy.compiled_opcodes[a->insns[i].opcode]);
}

void qn_policy_note_fallback(QnFallback reason, int opcode)
{
    qn_count(&qn_policy.fallback_reasons[reason]);
    if (qn_opcode_info(opcode))
        qn_count(&qn_policy.fallback_opcodes[opcode]);
}

void qn_policy_dump_stats(FILE *out)
{
    uint64_t reasons[QN_FB_COUNT], fallbacks = 0;
    int n;
    if (qn_policy_init() || !qn_policy.stats)
        return;
    /* Derive the total from the same loads as the printed reason rows, even
     * if independent runtimes are still recording fallback events. */
    for (n = 1; n < QN_FB_COUNT; n++) {
        reasons[n] = qn_count_load(&qn_policy.fallback_reasons[n]);
        fallbacks += reasons[n];
    }
    fprintf(out,
            "qn_stats:\n"
            "compiled_functions: %llu\n"
            "compile_attempts: %llu\n"
            "native_calls: %llu\n"
            "native_exceptions: %llu\n"
            "fallbacks: %llu\n"
            "compile_time_ms: %.3f\n",
            (unsigned long long)qn_count_load(&qn_policy.compiled_functions),
            (unsigned long long)qn_count_load(&qn_policy.compile_attempts),
            (unsigned long long)qn_count_load(&qn_policy.native_calls),
            (unsigned long long)qn_count_load(&qn_policy.native_exceptions),
            (unsigned long long)fallbacks,
            qn_count_load(&qn_policy.compile_time_us) / 1000.0);
    for (n = 1; n < QN_FB_COUNT; n++) {
        fprintf(out, "fallback.%s: %llu\n", qn_fallback_name((QnFallback)n),
                (unsigned long long)reasons[n]);
    }
    for (n = 0; n < QN_OP_COUNT; n++) {
        uint64_t compiled = qn_count_load(&qn_policy.compiled_opcodes[n]);
        uint64_t fallback = qn_count_load(&qn_policy.fallback_opcodes[n]);
        const char *name = qn_opcode_info(n)->name;
        if (compiled)
            fprintf(out, "compiled_opcode.%s: %llu\n", name, (unsigned long long)compiled);
        if (fallback)
            fprintf(out, "fallback_opcode.%s: %llu\n", name, (unsigned long long)fallback);
    }
    fflush(out);
}
