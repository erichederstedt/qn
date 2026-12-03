async function* numbers() {
  yield await Promise.resolve(1);
  const received = yield 2;
  yield received * 3;
  return 99;
}
async function main() {
  const values = [];
  for await (const value of numbers()) values.push(value);
  const manual = numbers();
  const first = await manual.next();
  const second = await manual.next();
  const third = await manual.next(5);
  const last = await manual.next();
  console.log(JSON.stringify({ values, first, second, third, last }));
  return "async generator complete";
}
main().then(console.log);
