let reads = 0;
const source = {
  a: 1,
  get b() { reads++; return 2; },
  hidden: 3,
};
Object.defineProperty(source, "hidden", { enumerable: false });
const copy = { start: 0, ...source, a: 9 };
console.log(JSON.stringify(copy), reads, Object.keys(copy).join(","));
const { a, ...rest } = copy;
console.log(a, JSON.stringify(rest), reads);
const symbol = Symbol("s");
const withSymbol = { [symbol]: 4, x: 1 };
const symbolCopy = { ...withSymbol };
console.log(symbolCopy[symbol], symbolCopy.x, Object.getOwnPropertySymbols(symbolCopy).length);
