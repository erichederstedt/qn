let x = 1;
const y = 2;
const result = eval("x += 4; let evalLet = 9; x + y");
console.log(result, x, y, typeof evalLet);
console.log(eval("var evalVar = 7; evalVar"), typeof evalVar);
function direct() {
  let local = 3;
  const value = eval("local *= 5; local + 1");
  return [value, local];
}
console.log(JSON.stringify(direct()));
function strictEval() {
  "use strict";
  let local = 2;
  eval("var scoped = 8; local = scoped + local");
  return [local, typeof scoped];
}
console.log(JSON.stringify(strictEval()));
console.log(eval("({ answer: 6 * 7 }).answer"));
