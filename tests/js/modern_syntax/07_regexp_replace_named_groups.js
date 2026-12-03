const re = /(?<word>[a-z]+)-(?<number>\d+)/gi;
const match = re.exec("item-42");
console.log(match[0], match.groups.word, match.groups.number, match.index);
console.log("a-1 b-22".replace(re, "$<number>:$<word>"));
const args = [];
const replaced = "x-3 y-4".replace(re, (whole, word, number, offset, text, groups) => {
  args.push([whole, word, number, offset, text, groups.word]);
  return number * 2;
});
console.log(replaced, JSON.stringify(args));
console.log("John Smith".replace(/(\w+) (\w+)/, "$2, $1"), "abc".replace(/b/, "$&$`$'"));
