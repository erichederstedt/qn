/* Reuse quickjs-ng's CLI verbatim so module loading, jobs, errors and raw
 * output stay identical.  Only native-policy validation is added. */
#include "qn.h"

#define main qn_embedded_qjs_main
#include "../../third_party/quickjs-ng/qjs.c"
#undef main

int main(int argc, char **argv)
{
    int result;
    if (qn_policy_init())
        return 2;
    result = qn_embedded_qjs_main(argc, argv);
    /* JS_DetectModule and embedders may create temporary runtimes.  Emit one
     * cumulative process summary, not repeated partial per-runtime blocks. */
    qn_policy_dump_stats(stderr);
    return result;
}
