const trace = [];
outer: for (let i = 0; i < 4; i++) {
  for (let j = 0; j < 4; j++) {
    if (j === 1) continue outer;
    trace.push(`${i}${j}`);
    if (i === 2) break outer;
  }
  trace.push(`end${i}`);
}
console.log(trace.join(","));
let n = 0;
block: {
  trace.push("a");
  if (n === 0) break block;
  trace.push("unreachable");
}
loops: for (const x of [1, 2, 3, 4]) {
  if (x % 2) continue loops;
  n += x;
  if (n === 6) break loops;
}
console.log(trace.slice(-1)[0], n);
