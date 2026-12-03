console.log(String(NaN), String(Infinity), String(-Infinity), String(-0));
console.log(Object.is(-0, 0), Object.is(NaN, NaN), Number.isNaN(NaN));
console.log(Number.isFinite(1 / 0), Number.isFinite(42), Number.isInteger(3.0));
console.log(Math.round(-1.5), Math.round(-1.6), Math.trunc(-3.9));
console.log(-7 % 3, 7 % -3, Math.max(-0, 0), Math.min(-0, 0));
