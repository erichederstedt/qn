const add = new Function("a", "b", "return a + b;");
const defaults = new Function("a", "b = a * 2", "return [a, b, arguments.length]");
console.log(add(3, 4), add.length, add.name);
console.log(JSON.stringify(defaults(5)), JSON.stringify(defaults(2, 3, 4)));
globalThis.dynamicGlobal = 8;
function makeInScope() {
  const local = 100;
  const f = new Function("return [typeof local, dynamicGlobal]");
  return f();
}
console.log(JSON.stringify(makeInScope()));
const Constructor = new Function("x", "this.x = x;");
console.log(new Constructor(11).x);
delete globalThis.dynamicGlobal;
