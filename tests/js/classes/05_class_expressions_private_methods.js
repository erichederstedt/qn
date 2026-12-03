const Named = class InternalName {
  #prefix = "item";
  #format(n) { return `${this.#prefix}:${n}`; }
  format(n) { return this.#format(n); }
  static nameOf() { return InternalName.name; }
};
const Anonymous = class {
  constructor(v) { this.v = v; }
  valueOf() { return this.v; }
};
const n = new Named();
console.log(Named.name, Named.nameOf(), n.format(7));
console.log(Anonymous.name, +new Anonymous(12));
console.log(n instanceof Named, typeof n.format, typeof n.prefix);
