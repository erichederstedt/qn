const methodName = "computed";
class Example {
  base = 4;
  doubled = this.base * 2;
  static category = "example";
  static initialized;
  static { this.initialized = this.category.toUpperCase(); }
  [methodName](x) { return this.base + x; }
  ["field" + "Name"] = "yes";
}
console.log(Example.category, Example.initialized);
const e = new Example();
console.log(e.base, e.doubled, e.fieldName, e.computed(6));
class Child extends Example { base = 9; }
const c = new Child();
console.log(c.base, c.doubled, c.computed(1));
