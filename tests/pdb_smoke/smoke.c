/* Hand-written input for the libtcc DLL/PDB risk checks.
 * Keep this file header-free: it is also valid in qn's minimal DLL mode. */

typedef unsigned long long qn_u64;
typedef long long qn_i64;

struct Point {
    int x;
    double y;
    qn_u64 tag;
};

struct Pair16 {
    qn_u64 low;
    qn_i64 high;
};

typedef void (*qn_void_callback)(void);
typedef struct Pair16 (*qn_pair16_callback)(struct Pair16 value);

__declspec(dllexport) int locals_probe(int seed)
{
    int local_i = seed + 7;
    double local_d = (double)local_i * 1.5;
    qn_u64 local_u = (qn_u64)local_i * 3;
    struct Point point_local;
    struct Point *point_ptr = &point_local;
    struct Pair16 pair_local;

    point_local.x = local_i;
    point_local.y = local_d;
    point_local.tag = local_u;
    pair_local.low = point_ptr->tag + 11;
    pair_local.high = (qn_i64)(point_ptr->x + 13);
    return (int)(pair_local.low + (qn_u64)pair_local.high);
}

#line 200 "pdb_smoke.c"
__declspec(dllexport) int line_native(void)
{
    return 200;
}

#line 10 "fake_source.js"
__declspec(dllexport) int line_fake_source(void)
{
    int js_local = 10;
    return js_local;
}

#line 300 "pdb_smoke.c"
__declspec(dllexport) void stack_probe(qn_void_callback callback)
{
    callback();
}

__declspec(dllexport) void exception_probe(qn_void_callback callback)
{
    callback();
}

__declspec(dllexport) struct Pair16 abi_roundtrip(struct Pair16 value)
{
    value.low ^= 0x00ff00ff00ff00ffULL;
    value.high += 37;
    return value;
}

__declspec(dllexport) struct Pair16 abi_via_callback(
    qn_pair16_callback callback, struct Pair16 value)
{
    struct Pair16 result = callback(value);
    result.low += 3;
    result.high -= 5;
    return result;
}

int DllMain(void *instance, unsigned long reason, void *reserved)
{
    (void)instance;
    (void)reason;
    (void)reserved;
    return 1;
}
