const source = { a: 1, b: undefined, c: 3, nested: { x: 4 }, extra: 5 };
const { a, b = 20, c: renamed, nested: { x }, ...remaining } = source;
console.log(a, b, renamed, x, JSON.stringify(remaining));
const key = "dynamic";
const { [key]: computed = 42, missing = 7 } = { dynamic: 9 };
console.log(computed, missing);
let p, q;
({ p = 1, q = p + 1 } = { q: 8 });
console.log(p, q);
function sum({ x = 0, y = 0 }) { return x + y; }
console.log(sum({ x: 2 }), sum({ y: 3 }), sum({}));
