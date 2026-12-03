function* gen() {
  const received = yield 1;
  yield received * 2;
  return "finished";
}
const g = gen();
console.log(JSON.stringify(g.next()));
console.log(JSON.stringify(g.next(6)));
console.log(JSON.stringify(g.next()));
console.log(JSON.stringify(g.next()));
function* noValues() { if (false) yield 0; }
console.log(JSON.stringify([...noValues()]));
function* counter() { yield* [1, 2]; yield 3; }
console.log(JSON.stringify([...counter()]));
