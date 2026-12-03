let a = 1;
let result = 0;
const scope = { a: 10, b: 2 };
with (scope) {
  result = a + b;
  a = 30;
}
console.log(result, a, scope.a, scope.b);
const outer = { value: 4 };
const inner = { value: 7, extra: 3 };
with (outer) {
  with (inner) {
    result = value + extra;
  }
}
console.log(result);
const unscopable = { visible: 5, hidden: 9, [Symbol.unscopables]: { hidden: true } };
let hidden = 12;
with (unscopable) {
  console.log(visible, hidden);
}
with ({ x: 2, y: 3 }) console.log(x * y);
