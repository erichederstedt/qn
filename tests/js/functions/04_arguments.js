function sloppy(a, b) {
  const before = [arguments.length, arguments[0], arguments[1], arguments[2]];
  a = 20;
  arguments[1] = 30;
  return [...before, a, b, arguments[0], arguments[1], arguments[2]];
}
console.log(JSON.stringify(sloppy(1, 2)));
function strictArgs(a, b) {
  "use strict";
  a = 20;
  arguments[1] = 30;
  return [a, b, arguments[0], arguments[1], arguments.length];
}
console.log(JSON.stringify(strictArgs(1, 2)));
function types() { return Array.from(arguments, x => typeof x).join(","); }
console.log(types(1, "x", null, undefined, { a: 1 }));
