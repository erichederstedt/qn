// Ordinary all-mode parity: the declaration wrapper and DLL may interpret.
// Strict memory-only assertions are in the qn_mem.focused CTest.
function f(a, b) { return a + b; }
function loop(n) {
    var i = 0;
    while (i < n) { i = i + 1; }
    return i;
}
function invoke(fn, x, y) { return fn(x, y) + 1; }

print(f(19, 23), loop(17), invoke(f, 8, 2), f(5, 6));
