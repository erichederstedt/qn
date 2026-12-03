console.log(/\b(\w+)\s+\1\b/.test("word word"), /\b(\w+)\s+\1\b/.test("word other"));
console.log(/(?<quote>['"]).*?\k<quote>/.exec("say 'hello' now")[0]);
console.log(/(?:abc)+/.exec("abcabcx")[0], /(a)(b)?/.exec("a")[2]);
console.log(/a(?=b)/.test("ab"), /a(?!b)/.test("ac"), /(?<=a)b/.exec("ab")[0]);
console.log(/(?<!a)b/.test("cb"), /(?<!a)b/.test("ab"));
console.log("aaa".replace(/a/g, "b"), "a1b2".replace(/\d/g, "#"));
console.log(new RegExp("a(b)", "i").exec("xxAByy")[1]);
