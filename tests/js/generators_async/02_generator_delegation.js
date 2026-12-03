const trace = [];
function* inner() {
  try {
    const x = yield "a";
    yield x;
    return "inner-return";
  } finally {
    trace.push("inner-finally");
  }
}
function* outer() {
  yield "start";
  const result = yield* inner();
  yield result;
  yield* [1, 2];
  return "outer-return";
}
const g = outer();
console.log(g.next().value, g.next().value, g.next("received").value);
console.log(g.next().value, g.next().value, g.next().value, JSON.stringify(g.next()));
console.log(trace.join(","));
