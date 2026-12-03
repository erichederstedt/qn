const a = [1, 2, 3, 4];
console.log(JSON.stringify(a.map(x => x * 2)));
console.log(JSON.stringify(a.filter(x => x % 2)));
console.log(a.reduce((sum, x) => sum + x, 10), a.reduceRight((s, x) => s + x, ""));
console.log(JSON.stringify(a.slice(1, -1)), JSON.stringify(a.toSpliced(1, 2, 8, 9)));
console.log(JSON.stringify([[1], [2, 3], []].flat()), JSON.stringify([1, [2, [3]]].flat(2)));
console.log(a.find(x => x > 2), a.findIndex(x => x > 2), a.some(x => x < 0), a.every(x => x > 0));
