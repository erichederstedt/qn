function classify(x) {
  const out = [];
  switch (x) {
    case 0:
      out.push("zero");
      break;
    case 1:
    case 2:
      out.push("small");
    case 3:
      out.push("fallthrough");
      break;
    case 4: {
      const local = "block";
      out.push(local);
      break;
    }
    default:
      out.push("other");
  }
  return out.join(",");
}
console.log([0, 1, 2, 3, 4, 9].map(classify).join("|"));
function middle(x) {
  switch (x) {
    case 1: return "one";
    default: return "default";
    case 2: return "two";
  }
}
console.log(middle(1), middle(2), middle(3));
