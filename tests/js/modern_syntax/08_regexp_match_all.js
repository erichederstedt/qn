const text = "a1 b22 c333";
const matches = [...text.matchAll(/([a-z])(\d+)/g)];
console.log(matches.map(m => `${m[0]}:${m[1]}:${m[2]}@${m.index}`).join("|"));
console.log(JSON.stringify(text.match(/[a-z]\d+/g)));
console.log(text.match(/b(\d+)/)[1]);
const split = "one:two;three,four".split(/([:;,])/);
console.log(JSON.stringify(split));
const re = /x/g;
console.log([..."x x".matchAll(re)].length, re.lastIndex);
