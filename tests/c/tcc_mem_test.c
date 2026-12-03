#include <stdio.h>

#include "libtcc.h"

static void tcc_error(void *opaque, const char *message)
{
    (void)opaque;
    fprintf(stderr, "tcc_mem_test: %s\n", message);
}

int main(int argc, char **argv)
{
    static const char source[] =
        "int qn_mem_test(int a, int b)\n"
        "{\n"
        "    int c = a * 2 - 3;\n"
        "    return c + b;\n"
        "}\n";
    TCCState *state;
    int (*function)(int, int);
    int result = 1;
    int value;

    if (argc != 2) {
        fprintf(stderr, "usage: tcc_mem_test <tcc-runtime-dir>\n");
        return 2;
    }

    state = tcc_new();
    if (!state) {
        fprintf(stderr, "tcc_mem_test: tcc_new failed\n");
        return 1;
    }
    tcc_set_error_func(state, NULL, tcc_error);
    tcc_set_lib_path(state, argv[1]);

    if (tcc_set_output_type(state, TCC_OUTPUT_MEMORY) != 0) {
        fprintf(stderr, "tcc_mem_test: TCC_OUTPUT_MEMORY failed\n");
        goto done;
    }
    if (tcc_compile_string(state, source) != 0) {
        fprintf(stderr, "tcc_mem_test: compilation failed\n");
        goto done;
    }
    if (tcc_relocate(state) < 0) {
        fprintf(stderr, "tcc_mem_test: relocation failed\n");
        goto done;
    }

    function = (int (*)(int, int))tcc_get_symbol(state, "qn_mem_test");
    if (!function) {
        fprintf(stderr, "tcc_mem_test: qn_mem_test symbol not found\n");
        goto done;
    }

    value = function(19, 23);
    if (value != 58) {
        fprintf(stderr, "tcc_mem_test: expected 58, got %d\n", value);
        goto done;
    }

    printf("tcc_mem_test: qn_mem_test(19, 23) = %d\n", value);
    result = 0;

done:
    tcc_delete(state);
    return result;
}
