const o = {
  name: "sample",
  n: 3,
  skip: undefined,
  nested: { z: 1 },
  toJSON(key) { return { key, name: this.name, n: this.n, nested: this.nested }; },
};
console.log(JSON.stringify(o));
console.log(JSON.stringify({ a: 1, b: [undefined, NaN, Infinity], c: null }));
console.log(JSON.stringify({ a: 1, b: 2 }, ["b"]));
const desc = Object.getOwnPropertyDescriptor(o, "n");
console.log(desc.value, desc.writable, desc.enumerable, desc.configurable);
