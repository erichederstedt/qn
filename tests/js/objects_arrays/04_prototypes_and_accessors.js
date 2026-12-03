const proto = {
  factor: 3,
  get computed() { return this.base * this.factor; },
  set computed(v) { this.base = v / this.factor; },
};
const o = Object.create(proto);
o.base = 4;
console.log(o.computed, Object.keys(o).join(","));
o.computed = 30;
console.log(o.base, o.computed, proto.base);
console.log(Object.getPrototypeOf(o) === proto, o instanceof Object);
const descriptor = Object.getOwnPropertyDescriptor(proto, "computed");
console.log(typeof descriptor.get, typeof descriptor.set, descriptor.enumerable);
