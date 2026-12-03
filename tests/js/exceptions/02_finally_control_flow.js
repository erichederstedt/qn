function returnFromFinally() {
  try { return "try"; } finally { return "finally"; }
}
function suppressThrow() {
  try { throw new Error("discarded"); } finally { return "recovered"; }
}
function normalReturn() {
  try { return "value"; } finally { const cleanup = true; }
}
console.log(returnFromFinally(), suppressThrow(), normalReturn());
const trace = [];
for (let i = 0; i < 5; i++) {
  try {
    trace.push(`try${i}`);
    if (i === 1) continue;
    if (i === 3) break;
    trace.push(`body${i}`);
  } finally {
    trace.push(`finally${i}`);
  }
}
console.log(trace.join(","));
