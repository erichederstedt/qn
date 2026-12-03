# Task board summary

| ID | Status | Phase | Depends on | Title |
|---|---|---|---|---|
| A1 | merged | A | none | ★ Toolchain + quickjs-ng |
| A2 | merged | A | none | ★ TinyCC |
| A3 | merged | A | A2 | ★ PDB risk check |
| A4 | merged | A | none | Initial JS test corpus |
| A5 | merged | A | A1 | test262 + check scripts |
| A6 | merged | A | A5 | test262 multiline error parsing fix |
| A7 | merged | A | A6 | Differential fail-closed and unified Python tests |
| B1 | merged | B | A1, A5 | ★ Engine hook + glue skeleton |
| B2 | merged | B | B1 | ★ Decoder + analysis |
| B3 | merged | B | B1 | Differential runner with modes |
| B4 | running | B | B1, B3 | ★ Enforce fallback on initial coroutine activation |
| B5 | running | B | B2, B3 | Decode the JS corpus in its execution grammar |
| B6 | running | B | B1 | Incremental registry and multi-family hook proof |
| C1 | running | C | B2 | ★ Emitter framework + memory driver + first opcodes |
| D1 | todo | D | C1 | ★ DLL driver |
| D2 | todo | D | D1 | ★ PDBs, JavaScript lines and named locals |
| D3 | todo | D | D1 | ABI, reentrancy and DLL stress |
| D4 | todo | D | D2 | DbgHelp checks on real qn DLLs |
| D5 | todo | D | D2 | qn-run flags for runtime controls |
