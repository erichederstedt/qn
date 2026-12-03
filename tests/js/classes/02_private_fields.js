class Counter {
  #value;
  #step;
  static #instances = 0;
  constructor(start = 0, step = 1) {
    this.#value = start;
    this.#step = step;
    Counter.#instances++;
  }
  #advance() { this.#value += this.#step; return this.#value; }
  next() { return this.#advance(); }
  add(n) { this.#value += n; return this; }
  get value() { return this.#value; }
  static count() { return Counter.#instances; }
  static has(obj) { return #value in obj; }
}
const c = new Counter(3, 2);
console.log(c.next(), c.add(5).next(), c.value);
console.log(Counter.count(), Counter.has(c), Counter.has({}));
class SubCounter extends Counter {}
const s = new SubCounter(10);
console.log(s.next(), Counter.count(), Counter.has(s));
