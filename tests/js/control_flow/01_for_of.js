const out = [];
for (const x of [1, 2, 3]) out.push(x * 2);
for (const [k, v] of new Map([["a", 1], ["b", 2]])) out.push(`${k}${v}`);
for (const c of "A😀") out.push(c.codePointAt(0).toString(16));
console.log(out.join(","));
const log = [];
const iterable = {
  [Symbol.iterator]() {
    let i = 0;
    return {
      next() { return i < 4 ? { value: ++i, done: false } : { value: 99, done: true }; },
      return() { log.push("closed"); return { done: true }; },
    };
  },
};
for (const n of iterable) { log.push(n); if (n === 2) break; }
console.log(log.join(","));
