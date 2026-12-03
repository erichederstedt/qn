const sparse = [1, , 3, undefined];
console.log(sparse.length, 0 in sparse, 1 in sparse, 3 in sparse);
console.log(sparse.map(x => String(x)).join("|"), JSON.stringify(sparse));
console.log(Object.keys(sparse).join(","), sparse.includes(undefined), sparse.indexOf(undefined));
const a = [10, 2, 1, 20, 3];
console.log(JSON.stringify(a.toSorted((x, y) => x - y)));
a.sort((x, y) => x - y);
console.log(a.join(","), [3, 1, 2].sort().join(","));
