let a = 1, b = 2;
[a, b] = [b, a];
const [first, , third = 30, ...rest] = [10, 20, undefined, 40, 50];
console.log(a, b, first, third, JSON.stringify(rest));
const nested = [1, [2, [3, 4]], 5];
const [one, [two, [three, four = 99]], five] = nested;
console.log(one, two, three, four, five);
function headTail([head, ...tail]) { return [head, tail]; }
console.log(JSON.stringify(headTail([7, 8, 9])));
const [x = 1, y = x + 1] = [];
console.log(x, y);
