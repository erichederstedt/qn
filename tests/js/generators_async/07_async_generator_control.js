const trace = [];
async function* inner() {
  try {
    yield 1;
    yield await Promise.resolve(2);
    yield 3;
  } finally {
    trace.push("inner-finally");
  }
}
async function* delegated() {
  yield 0;
  yield* inner();
  yield 4;
}
async function main() {
  const g = delegated();
  const seen = [];
  seen.push((await g.next()).value);
  seen.push((await g.next()).value);
  seen.push((await g.next()).value);
  const closed = await g.return(20);
  seen.push(JSON.stringify(closed));
  for await (const value of inner()) {
    seen.push(value);
    if (value === 2) break;
  }
  console.log(JSON.stringify(seen), trace.join(","));
  return "async generator control complete";
}
main().then(console.log);
