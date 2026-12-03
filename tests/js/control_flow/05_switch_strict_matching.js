const object = {};
function match(x) {
  switch (x) {
    case NaN: return "nan";
    case "1": return "string-one";
    case 1: return "number-one";
    case object: return "same-object";
    case null: return "null";
    case undefined: return "undefined";
    default: return "default";
  }
}
console.log([NaN, "1", 1, object, {}, null, undefined].map(match).join(","));
let result = "";
switch (2) {
  case 1: result += "a";
  default: result += "b";
  case 2: result += "c";
  case 3: result += "d"; break;
  case 4: result += "e";
}
console.log(result);
