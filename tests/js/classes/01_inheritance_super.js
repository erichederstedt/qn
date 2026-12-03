class Animal {
  constructor(name) { this.name = name; }
  speak() { return `${this.name}:generic`; }
  describe() { return `animal(${this.name})`; }
}
class Dog extends Animal {
  constructor(name) {
    super(name);
    this.kind = "dog";
  }
  speak() { return `${super.speak()}:woof`; }
  describe() { return `${super.describe()}:${this.kind}`; }
}
const d = new Dog("Rex");
console.log(d.speak(), d.describe());
console.log(d instanceof Dog, d instanceof Animal, d instanceof Object);
console.log(Animal.prototype.isPrototypeOf(Dog.prototype), Object.getPrototypeOf(Dog) === Animal);
