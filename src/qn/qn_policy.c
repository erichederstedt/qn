#include "qn.h"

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
    atomic_uint_fast64_t compiled_functions;
    atomic_uint_fast64_t native_calls;
    atomic_uint_fast64_t native_exceptions;
    atomic_uint_fast64_t fallbacks;
    atomic_uint_fast64_t fallback_no_native;
    atomic_uint_fast64_t fallback_threshold;
    atomic_uint_fast64_t fallback_generator;
    atomic_uint_fast64_t fallback_async_function;
    atomic_uint_fast64_t fallback_async_generator;
    atomic_uint_fast64_t fallback_module_init;
    atomic_uint_fast64_t fallback_invalid_mode;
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
        qn_parse_bool("QN_STRICT", 0, &qn_policy.strict))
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

void qn_policy_note_fallback(const char *reason)
{
    qn_count(&qn_policy.fallbacks);
    if (!strcmp(reason, "no_native"))
        qn_count(&qn_policy.fallback_no_native);
    else if (!strcmp(reason, "threshold"))
        qn_count(&qn_policy.fallback_threshold);
    else if (!strcmp(reason, "generator"))
        qn_count(&qn_policy.fallback_generator);
    else if (!strcmp(reason, "async_function"))
        qn_count(&qn_policy.fallback_async_function);
    else if (!strcmp(reason, "async_generator"))
        qn_count(&qn_policy.fallback_async_generator);
    else if (!strcmp(reason, "module_init"))
        qn_count(&qn_policy.fallback_module_init);
    else if (!strcmp(reason, "invalid_mode"))
        qn_count(&qn_policy.fallback_invalid_mode);
}

void qn_policy_dump_stats(FILE *out)
{
    if (qn_policy_init() || !qn_policy.stats)
        return;
    fprintf(out,
            "qn_stats:\n"
            "compiled_functions: %llu\n"
            "compile_attempts: 0\n"
            "native_calls: %llu\n"
            "native_exceptions: %llu\n"
            "fallbacks: %llu\n"
            "compile_time_ms: 0.000\n"
            "fallback.no_native: %llu\n"
            "fallback.threshold: %llu\n"
            "fallback.generator: %llu\n"
            "fallback.async_function: %llu\n"
            "fallback.async_generator: %llu\n"
            "fallback.module_init: %llu\n"
            "fallback.invalid_mode: %llu\n",
            (unsigned long long)qn_count_load(&qn_policy.compiled_functions),
            (unsigned long long)qn_count_load(&qn_policy.native_calls),
            (unsigned long long)qn_count_load(&qn_policy.native_exceptions),
            (unsigned long long)qn_count_load(&qn_policy.fallbacks),
            (unsigned long long)qn_count_load(&qn_policy.fallback_no_native),
            (unsigned long long)qn_count_load(&qn_policy.fallback_threshold),
            (unsigned long long)qn_count_load(&qn_policy.fallback_generator),
            (unsigned long long)qn_count_load(&qn_policy.fallback_async_function),
            (unsigned long long)qn_count_load(&qn_policy.fallback_async_generator),
            (unsigned long long)qn_count_load(&qn_policy.fallback_module_init),
            (unsigned long long)qn_count_load(&qn_policy.fallback_invalid_mode));
    fflush(out);
}
