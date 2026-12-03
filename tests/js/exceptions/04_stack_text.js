function inner() { throw new Error("stable stack"); }
function outer() { return inner(); }
try {
  outer();
} catch (e) {
  const lines = String(e.stack).split("\n");
  const normalized = lines.map((line, index) => {
    if (index === 0) return line;
    const match = /^\s*at\s+([^\s(]+)/.exec(line);
    return match ? `at ${match[1]}` : "at <anonymous>";
  });
  console.log(JSON.stringify(normalized));
  console.log(lines[0] === "Error: stable stack", /inner/.test(lines[1] || ""));
  console.log(normalized.every(line => !line.includes("\\") && !line.includes("/")));
}
