const s = "A\u00e9\ud83d\ude00";
console.log(s.length, s.charCodeAt(0), s.charCodeAt(2), s.codePointAt(2).toString(16));
console.log(JSON.stringify(Array.from(s)), JSON.stringify([...s].map(c => c.codePointAt(0).toString(16))));
console.log(String.fromCharCode(65, 233), String.fromCodePoint(0x1f600));
console.log(JSON.stringify(s.slice(1, 3)), JSON.stringify(s.substring(3, 1)));
