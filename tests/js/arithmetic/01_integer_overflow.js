const values = [
  0x7fffffff | 0,
  (0x7fffffff + 1) | 0,
  0xffffffff | 0,
  0xffffffff >>> 0,
  Math.imul(0x7fffffff, 2),
  -1 >>> 1,
  -8 >> 2,
  1 << 31,
  1 << 32,
];
console.log(JSON.stringify(values));
console.log((0xffffffff + 2) | 0, (0xffffffff + 2) >>> 0);
