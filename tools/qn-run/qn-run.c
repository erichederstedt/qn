/* Reuse quickjs-ng's CLI verbatim so module loading, jobs, errors and raw
 * output stay identical on the execution path. */
#include "qn.h"
#include "qn_decode.h"

#define main qn_embedded_qjs_main
#include "../../third_party/quickjs-ng/qjs.c"
#undef main

typedef struct DecodeInput {
    int index;
    int accepted;
    int rejected;
    bool dump;
} DecodeInput;

static void decode_visit(void *opaque, const char *name, int nesting,
                         const QnDecoded *analysis, const QnDecodeError *error)
{
    DecodeInput *input = opaque;
    if (input->dump)
        fprintf(stderr, "qn dump (file %d, nesting %d): %s\n", input->index, nesting, name);
    if (analysis) {
        input->accepted++;
        if (input->dump)
            qn_decode_dump(stderr, analysis);
    } else {
        const QnOpcodeInfo *op = qn_opcode_info(error->opcode);
        input->rejected++;
        printf("qn-decode-reject %d %s %s %d\n", input->index,
               qn_decode_reason_name(error->reason), op ? op->name : "-", error->pc);
        fprintf(stderr, "qn decode: file %d, %s: %s pc=%d opcode=%d: %s\n",
                input->index, name, qn_decode_reason_name(error->reason),
                error->pc, error->opcode, error->detail);
    }
}

/* JSLoadFileFunc contract: engine allocation, byte length excluding the NUL.
 * Never pass a source prefix to the compiler if reading the file failed. */
static uint8_t *decode_read_file(JSContext *ctx, size_t *out_len, const char *path)
{
    uint8_t chunk[8192], *buf = NULL;
    size_t len = 0, capacity = 0;
    int error = 0;
    FILE *f;

    *out_len = 0;
    f = fopen(path, "rb");
    if (!f)
        return NULL;

    for (;;) {
        size_t n, needed;
        errno = 0;
        n = fread(chunk, 1, sizeof(chunk), f);
        if (ferror(f) || (n < sizeof(chunk) && !feof(f))) {
            error = errno ? errno : EIO;
            break;
        }
        if (n > SIZE_MAX - len - 1) {
            error = EOVERFLOW;
            break;
        }
        needed = len + n + 1;
        if (needed > capacity) {
            uint8_t *next;
            if (capacity <= SIZE_MAX / 2 && needed < capacity * 2)
                needed = capacity * 2;
            next = js_realloc(ctx, buf, needed);
            if (!next) {
                error = ENOMEM;
                break;
            }
            buf = next;
            capacity = needed;
        }
        memcpy(buf + len, chunk, n);
        len += n;
        if (feof(f))
            break;
    }

    errno = 0;
    if (fclose(f) && !error)
        error = errno ? errno : EIO;
    if (error) {
        js_free(ctx, buf);
        errno = error;
        return NULL;
    }
    buf[len] = '\0';
    *out_len = len;
    return buf;
}

static JSModuleDef *decode_load_module(JSContext *ctx, const char *name,
                                       void *opaque, JSValueConst attributes)
{
    /* Only compile source/read data. Unlike js_module_loader this never
     * opens a native library. No module linking, jobs, or evaluation. */
    JSModuleDef *m = js_module_load(ctx, name, NULL, attributes, decode_read_file);
    if (!m)
        *(bool *)opaque = true;
    return m;
}

static const char *decode_compile_error(JSContext *ctx, const char *path)
{
    JSValue exc = JS_GetException(ctx);
    const char *reason = "compile_error";
    if (JS_IsError(exc)) {
        JSValue val = JS_GetPropertyStr(ctx, exc, "name");
        const char *name = JS_ToCString(ctx, val);
        if (name && !strcmp(name, "SyntaxError"))
            reason = "syntax_error";
        else if (name && !strcmp(name, "ReferenceError"))
            reason = "reference_error";
        else if (name && !strcmp(name, "TypeError"))
            reason = "type_error";
        else if (name && !strcmp(name, "InternalError"))
            reason = "internal_error";
        JS_FreeCString(ctx, name);
        JS_FreeValue(ctx, val);
    }
    const char *msg = JS_ToCString(ctx, exc);
    fprintf(stderr, "qn decode: %s: %s\n", path, msg ? msg : "could not compile");
    JS_FreeCString(ctx, msg);
    JS_FreeValue(ctx, exc);
    if (JS_HasException(ctx))
        JS_FreeValue(ctx, JS_GetException(ctx));
    return reason;
}

static int decode_file(char *path, int flags, DecodeInput *input)
{
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx = NULL;
    uint8_t *buf;
    size_t len;
    const char *reason = "setup";
    const char *mode = "unknown";
    bool dependency_error = false;
    JSValue compiled;

    /* The default module normalizer recognizes '/' as the separator. */
#ifdef _WIN32
    for (char *p = path; *p; p++)
        if (*p == '\\')
            *p = '/';
#endif
    if (!rt)
        goto done;
    JS_SetDumpFlags(rt, JS_ABORT_ON_LEAKS);
    if ((JS_GetDumpFlags(rt) & JS_ABORT_ON_LEAKS) != JS_ABORT_ON_LEAKS)
        goto done;
    ctx = JS_NewContext(rt);
    if (!ctx)
        goto done;
    buf = decode_read_file(ctx, &len, path);
    if (!buf) {
        perror(path);
        reason = "io_error";
        goto done;
    }
    if (flags < 0)
        flags = js__has_suffix(path, ".mjs") || JS_DetectModule((const char *)buf, len)
              ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL;
    if (flags == JS_EVAL_TYPE_MODULE) {
        mode = "module";
        JS_SetModuleLoaderFunc2(rt, NULL, decode_load_module,
                                js_module_check_attributes, &dependency_error);
        /* These create definitions and register export names, without
         * running the C module init functions (which require linking). */
        if (!js_init_module_std(ctx, "qjs:std") || !js_init_module_os(ctx, "qjs:os") ||
            !js_init_module_bjson(ctx, "qjs:bjson")) {
            js_free(ctx, buf);
            goto done;
        }
    } else {
        mode = flags & JS_EVAL_FLAG_STRICT ? "strict" : "script";
    }
    compiled = JS_Eval(ctx, (const char *)buf, len, path,
                       flags | JS_EVAL_FLAG_COMPILE_ONLY);
    js_free(ctx, buf);
    if (JS_IsException(compiled)) {
        reason = decode_compile_error(ctx, path);
        if (dependency_error)
            reason = "dependency_error";
    } else if (qn_decode_compiled(ctx, compiled, decode_visit, input)) {
        reason = input->rejected ? "analysis" : "bad_root";
    } else {
        reason = "ok";
    }
    JS_FreeValue(ctx, compiled);

done:
    if (ctx)
        JS_FreeContext(ctx);
    if (rt)
        JS_FreeRuntime(rt);
    printf("qn-decode-result %d %s %s %d %d\n", input->index, mode, reason,
           input->accepted, input->rejected);
    return strcmp(reason, "ok") != 0;
}

static int decode_main(int argc, char **argv)
{
    const char *usage = "usage: qn-run --decode-only [--auto|--script|--strict|--module] [--] FILE ...\n"
                        "Compile and analyze without running JS. QN_DUMP=1 disassembles to stderr.\n";
    const char *dump = getenv("QN_DUMP");
    int arg = 2, index = 0, flags = -1, result = 0;
    if (arg < argc) {
        if (!strcmp(argv[arg], "--script"))
            flags = JS_EVAL_TYPE_GLOBAL;
        else if (!strcmp(argv[arg], "--strict"))
            flags = JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_STRICT;
        else if (!strcmp(argv[arg], "--module"))
            flags = JS_EVAL_TYPE_MODULE;
        else if (!strcmp(argv[arg], "--help")) {
            fputs(usage, stdout);
            return 0;
        }
        if (flags >= 0 || !strcmp(argv[arg], "--auto"))
            arg++;
    }
    if (arg < argc && !strcmp(argv[arg], "--")) {
        arg++;
    } else if (arg < argc && argv[arg][0] == '-') {
        fputs(usage, stderr);
        return 2;
    }
    if (arg == argc) {
        fputs(usage, stderr);
        return 2;
    }
    for (; arg < argc; arg++) {
        DecodeInput input = { .index = index++, .dump = dump && !strcmp(dump, "1") };
        result |= decode_file(argv[arg], flags, &input);
    }
    return result;
}

int main(int argc, char **argv)
{
    int result;
    if (argc > 1 && !strcmp(argv[1], "--decode-only"))
        return decode_main(argc, argv);
    if (qn_policy_init())
        return 2;
    result = qn_embedded_qjs_main(argc, argv);
    /* JS_DetectModule and embedders may create temporary runtimes.  Emit one
     * cumulative process summary, not repeated partial per-runtime blocks. */
    qn_policy_dump_stats(stderr);
    return result;
}
