const seen = [];
function tag(strings, value) {
  seen.push(strings);
  return [strings, value];
}
function site(value) { return tag`fixed${value}tail`; }
const first = site(1);
const second = site(2);
console.log(first[1], second[1], first[0] === second[0], seen[0] === seen[1]);
console.log(first[0].raw === second[0].raw, Object.isFrozen(first[0]));
function dynamicSite(flag) {
  if (flag) return tag`same${1}`;
  return tag`same${2}`;
}
const a = dynamicSite(true), b = dynamicSite(false);
console.log(a[0] === b[0], a[0].join(","), b[0].join(","));
console.log(String.raw`\unicode\x41\n`, String.raw`one${2}three`);
