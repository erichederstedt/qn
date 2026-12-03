const trace = [];
function valueAfterAwait(value) {
  return Promise.resolve(value).then(v => { trace.push(`then:${v}`); return v * 2; });
}
async function main() {
  trace.push("start");
  const a = await valueAfterAwait(2);
  const b = await 3;
  const all = await Promise.all([Promise.resolve(4), 5, valueAfterAwait(6)]);
  trace.push(`values:${a},${b},${all.join("/")}`);
  return a + b + all.reduce((x, y) => x + y, 0);
}
main().then(result => {
  trace.push(`result:${result}`);
  console.log(trace.join(","));
  console.log("async complete");
});
trace.push("sync-end");
