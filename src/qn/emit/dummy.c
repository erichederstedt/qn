#include "qn.h"

/* Build-time registration proof only; B1 has no bytecode emitter/driver. */
QN_REGISTER_OP(OP_nop, qn_emit_dummy_nop);

int qn_emit_dummy_nop(void *opaque)
{
    (void)opaque;
    return 0;
}
