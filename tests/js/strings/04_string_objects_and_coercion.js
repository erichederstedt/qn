const boxed = new String("box");
console.log(typeof boxed, boxed instanceof String, boxed.length, Object.keys(boxed).join(","));
console.log(boxed + "!", boxed.valueOf(), String({ toString() { return "object-text"; } }));
const custom = { [Symbol.toPrimitive](hint) { return hint === "number" ? 9 : "nine"; } };
console.log(String(custom), +custom, `${custom}`);
console.log("abc".valueOf() === "abc", new String("x") == "x", new String("x") === "x");
