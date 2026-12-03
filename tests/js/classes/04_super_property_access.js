class Base {
  get value() { return this._value + 1; }
  set value(v) { this._value = v * 2; }
  describe() { return `base:${this._value}`; }
}
class Derived extends Base {
  read() { return super.value; }
  write(v) { super.value = v; return this._value; }
  describe() { return `derived:${super.describe()}`; }
}
const d = new Derived();
console.log(d.write(5), d.read(), d.value, d.describe());
console.log(Object.hasOwn(d, "_value"), Object.hasOwn(Base.prototype, "_value"));
const other = new Derived();
console.log(other.read(), d.value);
