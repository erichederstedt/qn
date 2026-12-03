function counter(start) {
  let value = start;
  return {
    next() { return ++value; },
    add(n) { value += n; return value; },
    read() { return value; },
  };
}
const a = counter(2);
const b = counter(10);
console.log(a.next(), a.next(), a.add(5), a.read());
console.log(b.next(), b.read(), a.read());
function compose(f, g) { return x => f(g(x)); }
console.log(compose(x => x + 1, x => x * 3)(5));
