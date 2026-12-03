class AppError extends Error {
  constructor(message) { super(message); this.name = "AppError"; }
}
const cleanup = [];
function inner() { cleanup.push("inner"); throw new AppError("deep failure"); }
function middle() {
  try { return inner(); } finally { cleanup.push("middle-finally"); }
}
function outer() {
  try { return middle(); } catch (e) {
    cleanup.push(`outer-catch:${e.name}:${e.message}`);
    return "handled";
  } finally {
    cleanup.push("outer-finally");
  }
}
console.log(outer(), cleanup.join(","));
try { outer(); } catch { console.log("unexpected"); }
function rethrow(e) { try { throw e; } catch (same) { throw same; } }
try { rethrow(new RangeError("range")); } catch (e) { console.log(e.name, e.message); }
