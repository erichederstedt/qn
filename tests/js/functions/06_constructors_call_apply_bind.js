function Point(x, y) {
  this.x = x;
  this.y = y;
}
Point.prototype.sum = function(extra = 0) { return this.x + this.y + extra; };
const p = new Point(3, 4);
console.log(p.sum(), p instanceof Point, p.constructor === Point);
function describe(sep) { return [this.name, this.value].join(sep); }
const receiver = { name: "n", value: 8 };
console.log(describe.call(receiver, ":"), describe.apply(receiver, ["="]));
const bound = describe.bind(receiver, "/");
console.log(bound(), bound.length);
function factory(x) { return new Point(x, x + 1); }
console.log(factory(6).sum(), Reflect.construct(Point, [7, 8]).sum());
