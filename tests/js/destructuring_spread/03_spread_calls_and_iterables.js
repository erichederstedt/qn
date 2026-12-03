function collect(a, b, ...rest) { return [a, b, rest]; }
console.log(JSON.stringify(collect(...[1, 2], 3, ...new Set([4, 5]))));
function Point(x, y) { this.x = x; this.y = y; }
const p = new Point(...[6, 7]);
console.log(p.x, p.y);
const chars = [..."ab", ...new Set("cd")];
console.log(chars.join(""), Math.max(...[3, 9, 2]));
const iterable = { *[Symbol.iterator]() { yield 8; yield 9; } };
console.log(JSON.stringify([0, ...iterable, 10]));
console.log(JSON.stringify(collect(...iterable)));
