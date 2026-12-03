function tag(strings, ...values) {
  return {
    cooked: Array.from(strings),
    raw: Array.from(strings.raw),
    values,
    frozen: Object.isFrozen(strings) && Object.isFrozen(strings.raw),
  };
}
console.log(JSON.stringify(tag`a${1}b${2}c`));
console.log(JSON.stringify(tag`line\nnext\t${5}`));
console.log(String.raw`C:\temp\new`, String.raw({ raw: ["a", "b", "c"] }, 1, 2));
function joinTag(strings, ...values) {
  return strings.reduce((out, s, i) => out + s + (i < values.length ? `[${values[i]}]` : ""), "");
}
console.log(joinTag`x=${1 + 2};y=${"yes"}`);
