function factorial(n) { return n <= 1 ? 1 : n * factorial(n - 1); }
function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
function even(n) { return n === 0 ? true : odd(n - 1); }
function odd(n) { return n === 0 ? false : even(n - 1); }
console.log(factorial(8), fib(12), even(20), odd(20), even(21));
const sumTree = node => Array.isArray(node) ? node.reduce((n, child) => n + sumTree(child), 0) : node;
console.log(sumTree([1, [2, 3], [[4], 5], 6]));
