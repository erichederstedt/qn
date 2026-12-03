const name = "world";
const n = 4;
console.log(`hello ${name}, ${n * 2 + 1}`);
console.log(`outer ${`inner ${n}`} end`);
console.log(`line1\nline2 ${n}`);
console.log(JSON.stringify(`actual
newline ${n}`));
const obj = { toString() { return "custom"; }, valueOf() { return 9; } };
console.log(`${obj}`, `${n + obj.valueOf()}`);
console.log(`escaped: \` \\ \${notInterpolated}`);
