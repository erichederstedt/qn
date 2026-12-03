const trace = [];
function* g() {
  try {
    yield 1;
    yield 2;
  } catch (e) {
    trace.push(`caught:${e}`);
    yield `recovery:${e}`;
  } finally {
    trace.push("finally");
  }
  yield 3;
}
const a = g();
console.log(a.next().value, a.throw("boom").value, a.next().value, a.next().done);
console.log(trace.join(","));
const b = g();
console.log(b.next().value, JSON.stringify(b.return(99)), b.next().done);
console.log(trace.join(","));
const c = g();
c.next();
try { c.throw("unhandled"); } catch (e) { console.log(e); }
console.log(trace.join(","));
