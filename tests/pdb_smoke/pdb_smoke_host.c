#define _CRT_SECURE_NO_WARNINGS
#define _NO_CVCONST_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libtcc.h"

#define QN_EXCEPTION_CODE ((DWORD)0xE051A3u)

typedef uint64_t qn_u64;
typedef int64_t qn_i64;

struct Pair16 {
    qn_u64 low;
    qn_i64 high;
};

_Static_assert(sizeof(struct Pair16) == 16, "Pair16 must exercise the 16-byte ABI");

struct App {
    HANDLE process;
    HMODULE dll;
    DWORD64 dll_base;
    DWORD dll_size;
    BOOL symbols_initialized;
};

static int failure(const char *check, const char *format, ...)
{
    va_list args;
    fprintf(stderr, "pdb_smoke %s: FAIL: ", check);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
    return 1;
}

static void tcc_error(void *opaque, const char *message)
{
    int *count = (int *)opaque;
    ++*count;
    fprintf(stderr, "libtcc: %s\n", message);
}

static void dll_to_pdb_path(const char *dll_path, char *pdb_path, size_t capacity)
{
    char *dot;
    if (strlen(dll_path) >= capacity) {
        fprintf(stderr, "pdb_smoke: DLL path is too long\n");
        exit(2);
    }
    strcpy(pdb_path, dll_path);
    dot = strrchr(pdb_path, '.');
    if (!dot)
        dot = pdb_path + strlen(pdb_path);
    strcpy(dot, ".pdb");
}

static int prepend_to_path(const char *directory)
{
    char old_path[32768];
    DWORD length = GetEnvironmentVariableA("PATH", old_path, (DWORD)sizeof(old_path));
    size_t size;
    char *new_path;
    int ok;

    if (length >= sizeof(old_path)) {
        fprintf(stderr, "pdb_smoke compile: PATH is too long\n");
        return 1;
    }
    if (length == 0)
        old_path[0] = '\0';
    size = strlen(directory) + strlen(old_path) + 2;
    new_path = (char *)malloc(size);
    if (!new_path)
        return 1;
    strcpy(new_path, directory);
    strcat(new_path, ";");
    strcat(new_path, old_path);
    ok = SetEnvironmentVariableA("PATH", new_path);
    free(new_path);
    if (!ok) {
        fprintf(stderr, "pdb_smoke compile: SetEnvironmentVariable(PATH) failed: %lu\n",
                GetLastError());
        return 1;
    }
    return 0;
}

static int compile_smoke(const char *runtime_dir, const char *source_path,
                         const char *dll_path, const char *cv2pdb_dir)
{
    TCCState *state = NULL;
    char pdb_path[MAX_PATH * 4];
    int errors = 0;
    int result = 1;

    if (prepend_to_path(cv2pdb_dir) != 0)
        return 1;
    state = tcc_new();
    if (!state)
        return failure("compile", "tcc_new failed");
    tcc_set_error_func(state, &errors, tcc_error);
    tcc_set_lib_path(state, runtime_dir);
    /* -g must precede tcc_set_output_type: output setup allocates dState and
     * the DWARF sections only when debugging is already enabled. */
    if (tcc_set_options(state, "-g.pdb -nostdlib -Wl,-entry=DllMain") != 0) {
        failure("compile", "tcc_set_options failed");
        goto done;
    }
    if (tcc_set_output_type(state, TCC_OUTPUT_DLL) != 0) {
        failure("compile", "TCC_OUTPUT_DLL failed");
        goto done;
    }
    if (tcc_add_file(state, source_path) != 0) {
        failure("compile", "tcc_add_file failed for %s", source_path);
        goto done;
    }
    if (tcc_output_file(state, dll_path) != 0) {
        failure("compile", "tcc_output_file failed for %s", dll_path);
        goto done;
    }
    dll_to_pdb_path(dll_path, pdb_path, sizeof(pdb_path));
    if (GetFileAttributesA(pdb_path) == INVALID_FILE_ATTRIBUTES) {
        failure("compile", "PDB was not created: %s (Win32 error %lu)",
                pdb_path, GetLastError());
        goto done;
    }
    if (errors != 0) {
        failure("compile", "libtcc/cv2pdb reported %d error(s)", errors);
        goto done;
    }
    printf("pdb_smoke compile: PASS: %s and %s\n", dll_path, pdb_path);
    result = 0;

done:
    tcc_delete(state);
    return result;
}

static void app_close(struct App *app)
{
    if (app->symbols_initialized)
        SymCleanup(app->process);
    /* Deliberately do not unload the smoke DLL, matching qn's DLL lifetime. */
}

static int app_open(struct App *app, const char *dll_path, BOOL with_symbols)
{
    IMAGE_DOS_HEADER *dos;
    IMAGE_NT_HEADERS64 *nt;
    char directory[MAX_PATH * 4];
    char *slash;

    memset(app, 0, sizeof(*app));
    app->process = GetCurrentProcess();
    app->dll = LoadLibraryA(dll_path);
    if (!app->dll)
        return failure("load", "LoadLibrary(%s) failed: %lu", dll_path, GetLastError());
    app->dll_base = (DWORD64)(uintptr_t)app->dll;
    dos = (IMAGE_DOS_HEADER *)app->dll;
    nt = (IMAGE_NT_HEADERS64 *)((unsigned char *)app->dll + dos->e_lfanew);
    app->dll_size = nt->OptionalHeader.SizeOfImage;
    if (!with_symbols)
        return 0;

    if (strlen(dll_path) >= sizeof(directory))
        return failure("symbols", "DLL path is too long");
    strcpy(directory, dll_path);
    slash = strrchr(directory, '\\');
    {
        char *forward = strrchr(directory, '/');
        if (forward && (!slash || forward > slash))
            slash = forward;
    }
    if (slash)
        *slash = '\0';
    else
        strcpy(directory, ".");

    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES |
                  SYMOPT_EXACT_SYMBOLS | SYMOPT_FAIL_CRITICAL_ERRORS);
    if (!SymInitialize(app->process, directory, FALSE))
        return failure("symbols", "SymInitialize failed: %lu", GetLastError());
    app->symbols_initialized = TRUE;

    /* StackWalk64 also needs the host executable's function table and main. */
    if (with_symbols == 2) {
        char exe_path[MAX_PATH * 4];
        HMODULE exe = GetModuleHandleA(NULL);
        DWORD n = GetModuleFileNameA(NULL, exe_path, (DWORD)sizeof(exe_path));
        if (!n || n >= sizeof(exe_path) ||
            !SymLoadModuleEx(app->process, NULL, exe_path, NULL,
                             (DWORD64)(uintptr_t)exe, 0, NULL, 0))
            return failure("symbols", "loading host symbols failed: %lu", GetLastError());
    }

    if (!SymLoadModuleEx(app->process, NULL, dll_path, NULL, app->dll_base,
                         app->dll_size, NULL, 0))
        return failure("symbols", "SymLoadModuleEx(%s) failed: %lu",
                       dll_path, GetLastError());
    return 0;
}

static FARPROC export_address(struct App *app, const char *name)
{
    FARPROC address = GetProcAddress(app->dll, name);
    if (!address)
        failure("export", "GetProcAddress(%s) failed: %lu", name, GetLastError());
    return address;
}

static int check_pdb(struct App *app)
{
    IMAGEHLP_MODULE64 info;
    memset(&info, 0, sizeof(info));
    info.SizeOfStruct = sizeof(info);
    if (!SymGetModuleInfo64(app->process, app->dll_base, &info))
        return failure("check1", "SymGetModuleInfo64 failed: %lu", GetLastError());
    printf("check1: SymType=%d LoadedPdbName=%s\n", (int)info.SymType,
           info.LoadedPdbName);
    if (info.SymType != SymPdb)
        return failure("check1", "expected SymPdb (%d), got %d",
                       (int)SymPdb, (int)info.SymType);
    if (!info.LoadedPdbName[0] ||
        GetFileAttributesA(info.LoadedPdbName) == INVALID_FILE_ATTRIBUTES)
        return failure("check1", "matched PDB file does not exist: %s",
                       info.LoadedPdbName);
    /* SymLoadModuleEx matched the RSDS identity before selecting this PDB. */
    return 0;
}

static const char *base_name(const char *path)
{
    const char *a = strrchr(path, '/');
    const char *b = strrchr(path, '\\');
    const char *p = a;
    if (b && (!p || b > p))
        p = b;
    return p ? p + 1 : path;
}

static int expect_line(struct App *app, const char *function,
                       const char *expected_file, DWORD expected_line)
{
    FARPROC address = export_address(app, function);
    IMAGEHLP_LINE64 line;
    DWORD displacement = 0;
    if (!address)
        return 1;
    memset(&line, 0, sizeof(line));
    line.SizeOfStruct = sizeof(line);
    /* Probe inside the function, not the shared preceding/end boundary at +0. */
    if (!SymGetLineFromAddr64(app->process, (DWORD64)(uintptr_t)address + 1,
                              &displacement, &line))
        return failure("check2", "%s: SymGetLineFromAddr64 failed: %lu",
                       function, GetLastError());
    printf("check2: %s -> %s:%lu +%lu\n", function, line.FileName,
           line.LineNumber, displacement);
    if (_stricmp(base_name(line.FileName), expected_file) != 0 ||
        line.LineNumber != expected_line)
        return failure("check2", "%s: expected %s:%lu, got %s:%lu",
                       function, expected_file, expected_line,
                       line.FileName, line.LineNumber);
    return 0;
}

static int check_lines(struct App *app)
{
    int (*native_line)(void) = (int (*)(void))export_address(app, "line_native");
    int (*fake_line)(void) = (int (*)(void))export_address(app, "line_fake_source");
    if (!native_line || !fake_line)
        return 1;
    if (native_line() != 200 || fake_line() != 10)
        return failure("check2", "line probe functions returned unexpected values");
    if (expect_line(app, "line_native", "pdb_smoke.c", 200) != 0)
        return 1;
    return expect_line(app, "line_fake_source", "fake_source.js", 10);
}

enum LocalBits {
    LOCAL_I = 1u << 0,
    LOCAL_D = 1u << 1,
    LOCAL_U = 1u << 2,
    POINT_LOCAL = 1u << 3,
    POINT_PTR = 1u << 4,
    PAIR_LOCAL = 1u << 5,
    ALL_LOCALS = (1u << 6) - 1
};

struct EnumLocals {
    unsigned seen;
    ULONG point_type;
    ULONG point_ptr_type;
};

static BOOL CALLBACK enum_local_symbol(PSYMBOL_INFO symbol, ULONG size, void *opaque)
{
    struct EnumLocals *locals = (struct EnumLocals *)opaque;
    (void)size;
    printf("check3/4 symbol: %-20s tag=%d type=%lu address=0x%llx\n",
           symbol->Name, (int)symbol->Tag, symbol->TypeIndex,
           (unsigned long long)symbol->Address);
    if (strcmp(symbol->Name, "local_i") == 0)
        locals->seen |= LOCAL_I;
    else if (strcmp(symbol->Name, "local_d") == 0)
        locals->seen |= LOCAL_D;
    else if (strcmp(symbol->Name, "local_u") == 0)
        locals->seen |= LOCAL_U;
    else if (strcmp(symbol->Name, "point_local") == 0) {
        locals->seen |= POINT_LOCAL;
        locals->point_type = symbol->TypeIndex;
    } else if (strcmp(symbol->Name, "point_ptr") == 0) {
        locals->seen |= POINT_PTR;
        locals->point_ptr_type = symbol->TypeIndex;
    } else if (strcmp(symbol->Name, "pair_local") == 0)
        locals->seen |= PAIR_LOCAL;
    return TRUE;
}

static int enumerate_locals(struct App *app, struct EnumLocals *locals)
{
    FARPROC address = export_address(app, "locals_probe");
    if (!address)
        return 1;
    memset(locals, 0, sizeof(*locals));
    if (!SymSearch(app->process, app->dll_base, 0, SymTagNull, "*",
                   0, enum_local_symbol, locals,
                   SYMSEARCH_RECURSE | SYMSEARCH_ALLITEMS))
        return failure("check3", "SymSearch for local scopes failed: %lu", GetLastError());
    return 0;
}

static int check_locals(struct App *app)
{
    struct EnumLocals locals;
    int (*probe)(int) = (int (*)(int))export_address(app, "locals_probe");
    if (!probe)
        return 1;
    if (probe(4) != 68)
        return failure("check3", "locals_probe(4) did not return 68");
    if (enumerate_locals(app, &locals) != 0)
        return 1;
    if (locals.seen != ALL_LOCALS)
        return failure("check3", "local-name mask 0x%x, expected 0x%x",
                       locals.seen, ALL_LOCALS);
    return 0;
}

static int check_point_fields(struct App *app, ULONG type_id, const char *label)
{
    ULONG tag = SymTagNull;
    ULONG child_count = 0;
    TI_FINDCHILDREN_PARAMS *children;
    size_t bytes;
    unsigned found = 0;
    ULONG i;

    if (!SymGetTypeInfo(app->process, app->dll_base, type_id, TI_GET_SYMTAG, &tag))
        return failure("check4", "%s: TI_GET_SYMTAG failed: %lu", label, GetLastError());
    if (tag == SymTagPointerType) {
        ULONG target = 0;
        if (!SymGetTypeInfo(app->process, app->dll_base, type_id, TI_GET_TYPE, &target))
            return failure("check4", "%s: pointer TI_GET_TYPE failed: %lu",
                           label, GetLastError());
        type_id = target;
        if (!SymGetTypeInfo(app->process, app->dll_base, type_id, TI_GET_SYMTAG, &tag))
            return failure("check4", "%s: target TI_GET_SYMTAG failed: %lu",
                           label, GetLastError());
    }
    if (tag != SymTagUDT)
        return failure("check4", "%s: expected UDT or pointer-to-UDT, tag=%d",
                       label, (int)tag);
    if (!SymGetTypeInfo(app->process, app->dll_base, type_id,
                        TI_GET_CHILDRENCOUNT, &child_count))
        return failure("check4", "%s: TI_GET_CHILDRENCOUNT failed: %lu",
                       label, GetLastError());
    bytes = sizeof(TI_FINDCHILDREN_PARAMS) +
            (child_count ? child_count - 1 : 0) * sizeof(ULONG);
    children = (TI_FINDCHILDREN_PARAMS *)calloc(1, bytes);
    if (!children)
        return failure("check4", "out of memory");
    children->Count = child_count;
    children->Start = 0;
    if (!SymGetTypeInfo(app->process, app->dll_base, type_id,
                        TI_FINDCHILDREN, children)) {
        free(children);
        return failure("check4", "%s: TI_FINDCHILDREN failed: %lu",
                       label, GetLastError());
    }
    for (i = 0; i < child_count; ++i) {
        PWSTR name = NULL;
        if (!SymGetTypeInfo(app->process, app->dll_base, children->ChildId[i],
                            TI_GET_SYMNAME, &name)) {
            free(children);
            return failure("check4", "%s: child TI_GET_SYMNAME failed: %lu",
                           label, GetLastError());
        }
        printf("check4: %s field: %ls\n", label, name ? name : L"(null)");
        if (name && wcscmp(name, L"x") == 0)
            found |= 1;
        else if (name && wcscmp(name, L"y") == 0)
            found |= 2;
        else if (name && wcscmp(name, L"tag") == 0)
            found |= 4;
        if (name)
            LocalFree(name);
    }
    free(children);
    if (found != 7)
        return failure("check4", "%s: field mask 0x%x, expected x/y/tag", label, found);
    return 0;
}

static int check_types(struct App *app)
{
    struct EnumLocals locals;
    if (enumerate_locals(app, &locals) != 0)
        return 1;
    if (!locals.point_type || !locals.point_ptr_type)
        return failure("check4", "point_local or point_ptr type index is missing");
    if (check_point_fields(app, locals.point_type, "point_local") != 0)
        return 1;
    return check_point_fields(app, locals.point_ptr_type, "point_ptr");
}

static int check_unwind_entries(struct App *app)
{
    static const char *const names[] = {
        "locals_probe", "line_native", "line_fake_source", "stack_probe",
        "exception_probe", "abi_roundtrip", "abi_via_callback"
    };
    unsigned i;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        FARPROC address = export_address(app, names[i]);
        DWORD64 image_base = 0;
        PRUNTIME_FUNCTION entry;
        if (!address)
            return 1;
        entry = RtlLookupFunctionEntry((DWORD64)(uintptr_t)address, &image_base, NULL);
        if (!entry || image_base != app->dll_base)
            return failure("check5", "%s entry: RtlLookupFunctionEntry=%p base=0x%llx",
                           names[i], entry, (unsigned long long)image_base);
        entry = RtlLookupFunctionEntry((DWORD64)(uintptr_t)address + 1,
                                       &image_base, NULL);
        if (!entry || image_base != app->dll_base)
            return failure("check5", "%s entry+1 has no matching RUNTIME_FUNCTION",
                           names[i]);
        printf("check5: %s RUNTIME_FUNCTION=%p\n", names[i], entry);
    }
    return 0;
}

struct StackResult {
    struct App *app;
    int saw_stack_probe;
    int saw_main;
};

static void inspect_stack_symbol(struct StackResult *result, DWORD64 address)
{
    unsigned char storage[sizeof(SYMBOL_INFO) + MAX_SYM_NAME];
    PSYMBOL_INFO symbol = (PSYMBOL_INFO)storage;
    DWORD64 displacement = 0;
    memset(storage, 0, sizeof(storage));
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = MAX_SYM_NAME;
    if (SymFromAddr(result->app->process, address, &displacement, symbol)) {
        printf("check6: frame 0x%llx %s+0x%llx\n",
               (unsigned long long)address, symbol->Name,
               (unsigned long long)displacement);
        if (strcmp(symbol->Name, "stack_probe") == 0)
            result->saw_stack_probe = 1;
        if (strcmp(symbol->Name, "main") == 0)
            result->saw_main = 1;
    } else {
        printf("check6: frame 0x%llx (no symbol)\n", (unsigned long long)address);
    }
}

static struct StackResult g_stack_result;

static void stack_callback(void)
{
    CONTEXT context;
    STACKFRAME64 frame;
    unsigned depth;

    RtlCaptureContext(&context);
    memset(&frame, 0, sizeof(frame));
    frame.AddrPC.Offset = context.Rip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrStack.Offset = context.Rsp;
    frame.AddrStack.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = context.Rbp;
    frame.AddrFrame.Mode = AddrModeFlat;

    for (depth = 0; depth < 64; ++depth) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, g_stack_result.app->process,
                         GetCurrentThread(), &frame, &context, NULL,
                         SymFunctionTableAccess64, SymGetModuleBase64, NULL))
            break;
        if (!frame.AddrPC.Offset)
            break;
        inspect_stack_symbol(&g_stack_result, frame.AddrPC.Offset);
    }
}

static int check_stack_walk(struct App *app)
{
    void (*probe)(void (*)(void)) =
        (void (*)(void (*)(void)))export_address(app, "stack_probe");
    if (!probe)
        return 1;
    memset(&g_stack_result, 0, sizeof(g_stack_result));
    g_stack_result.app = app;
    probe(stack_callback);
    if (!g_stack_result.saw_stack_probe || !g_stack_result.saw_main)
        return failure("check6", "stack walk saw stack_probe=%d main=%d",
                       g_stack_result.saw_stack_probe, g_stack_result.saw_main);
    return 0;
}

static void raise_callback(void)
{
    RaiseException(QN_EXCEPTION_CODE, 0, 0, NULL);
}

static int check_seh(struct App *app)
{
    void (*probe)(void (*)(void)) =
        (void (*)(void (*)(void)))export_address(app, "exception_probe");
    DWORD caught = 0;
    if (!probe)
        return 1;
    __try {
        probe(raise_callback);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        caught = GetExceptionCode();
    }
    if (caught != QN_EXCEPTION_CODE)
        return failure("check7", "caught exception 0x%lx, expected 0x%lx",
                       caught, QN_EXCEPTION_CODE);
    printf("check7: caught 0x%lx across exception_probe\n", caught);
    return 0;
}

static struct Pair16 host_pair16_callback(struct Pair16 value)
{
    struct Pair16 result;
    result.low = value.low + 0x1020304050607080ULL;
    result.high = value.high - 101;
    return result;
}

static int pair16_equal(struct Pair16 a, struct Pair16 b)
{
    return a.low == b.low && a.high == b.high;
}

static int check_abi(struct App *app)
{
    struct Pair16 (*roundtrip)(struct Pair16) =
        (struct Pair16 (*)(struct Pair16))export_address(app, "abi_roundtrip");
    struct Pair16 (*via_callback)(struct Pair16 (*)(struct Pair16), struct Pair16) =
        (struct Pair16 (*)(struct Pair16 (*)(struct Pair16), struct Pair16))
            export_address(app, "abi_via_callback");
    struct Pair16 input;
    struct Pair16 expected;
    struct Pair16 actual;

    if (!roundtrip || !via_callback)
        return 1;
    input.low = 0x0123456789abcdefULL;
    input.high = -1234567;

    /* clang-cl caller -> libtcc callee -> clang-cl caller (return value). */
    expected.low = input.low ^ 0x00ff00ff00ff00ffULL;
    expected.high = input.high + 37;
    actual = roundtrip(input);
    if (!pair16_equal(actual, expected))
        return failure("check8", "roundtrip got {%llx,%lld}, expected {%llx,%lld}",
                       (unsigned long long)actual.low, (long long)actual.high,
                       (unsigned long long)expected.low, (long long)expected.high);

    /* libtcc caller -> clang-cl callback -> libtcc -> clang-cl caller. */
    expected = host_pair16_callback(input);
    expected.low += 3;
    expected.high -= 5;
    actual = via_callback(host_pair16_callback, input);
    if (!pair16_equal(actual, expected))
        return failure("check8", "callback got {%llx,%lld}, expected {%llx,%lld}",
                       (unsigned long long)actual.low, (long long)actual.high,
                       (unsigned long long)expected.low, (long long)expected.high);
    printf("check8: direct and callback Pair16 values match clang-cl\n");
    return 0;
}

int main(int argc, char **argv)
{
    struct App app;
    int check;
    int result;
    BOOL with_symbols;

    if (argc == 6 && strcmp(argv[1], "compile") == 0)
        return compile_smoke(argv[2], argv[3], argv[4], argv[5]);
    if (argc != 3 || strncmp(argv[1], "check", 5) != 0) {
        fprintf(stderr,
                "usage:\n"
                "  pdb_smoke_host compile <runtime> <source.c> <dll> <cv2pdb-dir>\n"
                "  pdb_smoke_host check<1..8> <dll>\n");
        return 2;
    }
    check = atoi(argv[1] + 5);
    if (check < 1 || check > 8)
        return 2;
    with_symbols = (check >= 1 && check <= 4) ? 1 : (check == 6 ? 2 : 0);
    if (app_open(&app, argv[2], with_symbols) != 0) {
        app_close(&app);
        return 1;
    }

    switch (check) {
    case 1: result = check_pdb(&app); break;
    case 2: result = check_lines(&app); break;
    case 3: result = check_locals(&app); break;
    case 4: result = check_types(&app); break;
    case 5: result = check_unwind_entries(&app); break;
    case 6: result = check_stack_walk(&app); break;
    case 7: result = check_seh(&app); break;
    case 8: result = check_abi(&app); break;
    default: result = 2; break;
    }
    if (result == 0)
        printf("pdb_smoke check%d: PASS\n", check);
    app_close(&app);
    return result;
}
