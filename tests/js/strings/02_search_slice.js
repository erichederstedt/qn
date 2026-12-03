const s = "abcabcABC";
console.log(s.indexOf("bc"), s.lastIndexOf("bc"), s.includes("cab"), s.startsWith("abc"), s.endsWith("ABC"));
console.log(s.slice(-4), s.slice(-4, -1), s.substring(-2, 3), s.at(-1));
console.log(JSON.stringify("a,b,,c".split(",")), JSON.stringify("a1b22c".split(/\d+/)));
console.log("ab".repeat(4), "abc".replace("b", "XY"), "aaa".replaceAll("a", "b"));
