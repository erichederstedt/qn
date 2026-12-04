#include "qn_driver.h"
#include "libtcc.h"

#define WIN32_LEAN_AND_MEAN 1
#include <windows.h>

#include <errno.h>
#include <process.h>
#include <stdlib.h>

struct QnMemImage {
    TCCState *state;
    unsigned references;
};

/* The pin uses process-global compiler state. These locks cover qn's TCC
 * API calls only, including teardown, never entry/helper/JS execution. */
static SRWLOCK qn_tcc_lock = SRWLOCK_INIT;
static volatile LONG qn_source_serial;

#ifdef QN_MEM_TESTING
bool qn_test_fail_compilation;
#endif

uint64_t qn_compile_clock_us(void)
{
    LARGE_INTEGER ticks, hz;
    if (!QueryPerformanceCounter(&ticks) || !QueryPerformanceFrequency(&hz))
        return 0;
    return (uint64_t)((double)ticks.QuadPart * 1000000.0 / (double)hz.QuadPart);
}

static void qn_tcc_error(void *opaque, const char *message)
{
    QnCompileDiagnostic *diagnostic = opaque;
    if (!diagnostic->message[0])
        snprintf(diagnostic->message, sizeof(diagnostic->message), "%s", message);
}

static int qn_source_dir(char dir[MAX_PATH])
{
    const char *configured = getenv("QN_DIR");
    int n;

    if (configured && *configured) {
        n = snprintf(dir, MAX_PATH, "%s", configured);
    } else {
        char temp[MAX_PATH];
        DWORD len = GetTempPathA(MAX_PATH, temp);
        if (!len || len >= MAX_PATH)
            return -1;
        n = snprintf(dir, MAX_PATH, "%sqn", temp);
        if (n < 0 || n >= MAX_PATH)
            return -1;
        if (!CreateDirectoryA(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
            return -1;
        n = snprintf(dir, MAX_PATH, "%sqn\\%lu", temp, GetCurrentProcessId());
    }
    if (n < 0 || n >= MAX_PATH)
        return -1;
    return !CreateDirectoryA(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS ? -1 : 0;
}

static QnFallback qn_check_source(const char *source, QnCompileDiagnostic *diagnostic)
{
    const int keep = qn_policy_keep_c_enabled(), lint = qn_policy_lint_enabled();
    char dir[MAX_PATH], path[MAX_PATH], quoted[MAX_PATH + 3];
    FILE *file;
    int n, failed;

    if (!keep && !lint)
        return QN_FB_NONE;
    if (qn_source_dir(dir))
        goto io_error;
    /* Exclusive creation; no silent overwrite if a previous process left a
     * file at the same path. Try a new serial only on a name collision. */
    for (;;) {
        n = snprintf(path, sizeof(path), "%s\\qn_%lu_%lu.c", dir, GetCurrentProcessId(),
                     (unsigned long)InterlockedIncrement(&qn_source_serial));
        if (n < 0 || n >= (int)sizeof(path))
            goto io_error;
        file = fopen(path, "wbx");
        if (file)
            break;
        if (errno != EEXIST)
            goto io_error;
    }
    failed = fputs(source, file) == EOF;
    failed |= fclose(file) != 0;
    if (failed) {
        DeleteFileA(path);
        goto io_error;
    }
    if (lint) {
        intptr_t status;
        snprintf(quoted, sizeof(quoted), "\"%s\"", path);
        status = _spawnlp(_P_WAIT, "clang-cl.exe", "clang-cl.exe", "/nologo", "/W4", "/WX",
                          "/TC", "-fsyntax-only", quoted, (char *)NULL);
        if (status != 0) {
            snprintf(diagnostic->message, sizeof(diagnostic->message),
                     "clang-cl syntax check failed (status %lld)", (long long)status);
            if (!keep)
                DeleteFileA(path);
            return QN_FB_LINT_ERROR;
        }
    }
    if (!keep)
        DeleteFileA(path);
    return QN_FB_NONE;

io_error:
    snprintf(diagnostic->message, sizeof(diagnostic->message), "cannot write generated C in QN_DIR");
    return QN_FB_SOURCE_IO;
}

QnFallback qn_mem_compile(const char *source, const QnHelpers *helpers,
                          QnMemImage **image, QnEntry **entry,
                          QnCompileDiagnostic *diagnostic)
{
    typedef int SetHelpers(const QnHelpers *);
    TCCState *state;
    QnMemImage *owner;
    SetHelpers *set_helpers = NULL;
    QnEntry *compiled = NULL;
    QnFallback reason;

    *image = NULL;
    *entry = NULL;
    diagnostic->message[0] = '\0';
    reason = qn_check_source(source, diagnostic);
    if (reason != QN_FB_NONE)
        return reason;

    owner = malloc(sizeof(*owner));
    if (!owner)
        return QN_FB_RESOURCE;
    AcquireSRWLockExclusive(&qn_tcc_lock);
    state = tcc_new();
    reason = QN_FB_RESOURCE;
    if (!state)
        goto finish_tcc;
    tcc_set_error_func(state, diagnostic, qn_tcc_error);
    tcc_set_lib_path(state, QN_TCC_RUNTIME_DIR);
    reason = QN_FB_COMPILE_ERROR;
    if (tcc_set_options(state, "-std=c11 -nostdlib -Werror") < 0 ||
        tcc_set_output_type(state, TCC_OUTPUT_MEMORY) < 0)
        goto finish_tcc;
#ifdef QN_MEM_TESTING
    if (qn_test_fail_compilation) {
        qn_test_fail_compilation = false;
        source = "int qn_broken_compilation( {";
    }
#endif
    if (tcc_compile_string(state, source) < 0)
        goto finish_tcc;
    reason = QN_FB_RELOCATE_ERROR;
    if (tcc_relocate(state) < 0)
        goto finish_tcc;
    set_helpers = (SetHelpers *)tcc_get_symbol(state, "qn_set_helpers");
    compiled = (QnEntry *)tcc_get_symbol(state, "qn_entry");
    if (!set_helpers || !compiled)
        goto finish_tcc;
    tcc_set_error_func(state, NULL, NULL); /* don't keep caller's diagnostic pointer */
    reason = QN_FB_NONE;
finish_tcc:
    if (reason != QN_FB_NONE && state)
        tcc_delete(state);
    ReleaseSRWLockExclusive(&qn_tcc_lock);

    if (reason != QN_FB_NONE) {
        free(owner);
        return reason;
    }
    owner->state = state;
    owner->references = 1;
    if (set_helpers(helpers)) {
        qn_mem_release(owner);
        return QN_FB_HELPER_ABI;
    }
    *image = owner;
    *entry = compiled;
    return QN_FB_NONE;
}

void qn_mem_retain(QnMemImage *image)
{
    if (image)
        image->references++;
}

void qn_mem_release(QnMemImage *image)
{
    if (image && --image->references == 0) {
        AcquireSRWLockExclusive(&qn_tcc_lock);
        tcc_delete(image->state);
        ReleaseSRWLockExclusive(&qn_tcc_lock);
        free(image);
    }
}
