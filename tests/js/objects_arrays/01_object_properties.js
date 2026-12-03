const o = { b: 1, 10: "ten", 2: "two", a: 2 };
o[1] = "one";
o.c = 3;
delete o.b;
console.log(Object.keys(o).join(","));
console.log(Object.entries(o).map(([k, v]) => `${k}:${v}`).join("|"));
Object.defineProperty(o, "hidden", { value: 42, enumerable: false, writable: false });
console.log(Object.keys(o).includes("hidden"), o.hidden, Object.getOwnPropertyNames(o).join(","));
console.log(Object.hasOwn(o, "a"), "a" in o, "missing" in o);
