const re = /a(b+)(c)/gi;
console.log(re.source, re.flags, re.global, re.ignoreCase, re.sticky);
const input = "Abbc abBC xabc";
console.log(JSON.stringify(re.exec(input)), re.lastIndex);
console.log(re.test(input), re.lastIndex);
re.lastIndex = 0;
console.log(input.replace(re, "[$1|$2|$3]"), re.lastIndex);
console.log(/abc/i.test("xxAbCxx"), /\d{2,3}/.exec("a1234b")[0]);
console.log(/a/.constructor === RegExp, /a/ instanceof RegExp);
