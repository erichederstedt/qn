const inputs = [null, undefined, true, false, "", " 12 ", "12px", "0x10", []];
console.log(inputs.map(x => String(Number(x))).join(","));
console.log(parseInt("08", 10), parseInt("0x20"), parseFloat("1.25e2tail"));
console.log(+"5" + +"6", "5" - "2", true + true + false);
console.log((5.9 | 0), (-5.9 | 0), (2 ** 40 | 0));
