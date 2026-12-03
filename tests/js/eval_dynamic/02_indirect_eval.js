const indirect = eval;
globalThis.indirectBase = 10;
function localScope() {
  const local = 42;
  const localVisible = indirect("typeof local");
  const directVisible = eval("local");
  return [localVisible, directVisible, indirect("indirectBase + 5")];
}
console.log(JSON.stringify(localScope()));
console.log((0, eval)("this === globalThis"), indirect("typeof localScope"));
indirect("var indirectVar = 23; globalThis.indirectProperty = 24");
console.log(indirectVar, globalThis.indirectProperty);
delete globalThis.indirectBase;
delete globalThis.indirectProperty;
delete globalThis.indirectVar;
