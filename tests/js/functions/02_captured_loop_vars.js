const letFns = [];
const varFns = [];
for (let i = 0; i < 3; i++) letFns.push(() => i);
for (var j = 0; j < 3; j++) varFns.push(() => j);
console.log(letFns.map(f => f()).join(","), varFns.map(f => f()).join(","));
const perIteration = [];
for (const x of [4, 5, 6]) {
  let y = x * 2;
  perIteration.push(() => [x, y]);
}
console.log(JSON.stringify(perIteration.map(f => f())));
const callbacks = [];
for (let k = 0; k < 2; k++) {
  callbacks.push(() => k);
  k += 0;
}
console.log(callbacks.map(f => f()).join(","));
