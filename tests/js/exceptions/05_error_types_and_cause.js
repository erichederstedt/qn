const root = new Error("root");
const wrapped = new Error("wrapped", { cause: root });
console.log(wrapped.name, wrapped.message, wrapped.cause === root, wrapped.cause.message);
const errors = [
  new TypeError("type"),
  new RangeError("range"),
  new SyntaxError("syntax"),
  new EvalError("eval"),
  new URIError("uri"),
];
console.log(errors.map(e => `${e.name}:${e.message}`).join(","));
try { JSON.parse("{"); } catch (e) { console.log(e instanceof SyntaxError, e.name); }
try { throw "string-value"; } catch (e) { console.log(typeof e, e); }
try { throw { code: 17 }; } catch ({ code }) { console.log(code); }
