let defaultCalls = 0;
function next() { return ++defaultCalls; }
function f(a = next(), b = a * 2, ...rest) {
  return { a, b, rest, length: arguments.length, defaults: defaultCalls };
}
console.log(JSON.stringify(f()));
console.log(JSON.stringify(f(3, undefined, 5, 6)));
console.log(JSON.stringify(f(4, 7, 8)));
const arrow = (...xs) => xs.reduce((a, b) => a + b, 0);
console.log(arrow(1, 2, 3), f.length, arrow.length);
