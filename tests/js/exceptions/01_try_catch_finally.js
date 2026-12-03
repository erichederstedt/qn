const trace = [];
function f(shouldThrow) {
  try {
    trace.push("try");
    if (shouldThrow) throw new Error("expected");
    return "normal";
  } catch (e) {
    trace.push(`catch:${e.message}`);
    return "caught";
  } finally {
    trace.push("finally");
  }
}
console.log(f(false), trace.join(","));
trace.length = 0;
console.log(f(true), trace.join(","));
try {
  null.property;
} catch ({ name, message }) {
  console.log(name, message.includes("null"));
}
