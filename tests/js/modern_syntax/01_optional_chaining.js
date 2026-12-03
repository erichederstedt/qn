const obj = {
  a: { b: 3 },
  arr: [4, 5],
  fn(x) { return this.a.b + x; },
};
console.log(obj?.a?.b, obj?.missing?.x, obj.missing?.deep);
console.log(obj.arr?.[1], obj.missing?.[0], obj.fn?.(4), obj.missing?.());
const map = new Map([["key", { value: 8 }]]);
console.log(map.get("key")?.value, map.get("none")?.value);
let touched = false;
function touch() { touched = true; return obj; }
console.log(null?.a, touch()?.a.b, touched);
touched = false;
console.log(obj.missing?.[touch()], touched);
