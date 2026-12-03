const trace = [];
async function failing() {
  try {
    await Promise.resolve("before");
    throw new TypeError("async failure");
  } finally {
    trace.push("inner-finally");
  }
}
async function main() {
  try {
    await failing();
  } catch (e) {
    trace.push(`caught:${e.name}:${e.message}`);
  } finally {
    trace.push("outer-finally");
  }
  const recovered = await Promise.reject("rejection").catch(e => `handled:${e}`);
  trace.push(recovered);
  return "done";
}
main().then(result => {
  console.log(result, trace.join(","));
  console.log("async errors complete");
});
