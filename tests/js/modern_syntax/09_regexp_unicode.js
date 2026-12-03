console.log(/[α-ω]+/u.exec("123αβγ456")[0]);
console.log(/\p{Script=Greek}+/u.exec("12αβγδ45")[0]);
console.log(/\p{Number}+/gu.exec("a12b٣٤")[0]);
const emoji = "A😀B";
console.log(emoji.match(/./g).length, emoji.match(/./gu).length);
console.log(/^.$/u.test("😀"), /^.$/.test("😀"));
console.log("😀".replace(/([\s\S])/u, "<$1>"));
console.log(/\u{1f600}/u.test("😀"), /^\p{ASCII}+$/u.test("abcXYZ123"));
