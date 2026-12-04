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
| B4 | merged | B | B1, B3 | ★ Enforce fallback on initial coroutine activation |
| B5 | merged | B | B2, B3 | Decode the JS corpus in its execution grammar |
| B6 | merged | B | B1 | Incremental registry and multi-family hook proof |
| C1 | merged | C | B2 | ★ Emitter framework + memory driver + first opcodes |
| C2 | review | C | C1 | Constants and literals |
| C3 | review | C | C1 | Locals, arguments and TDZ checks |
| C4 | review | C | C1 | Arithmetic, comparisons and type predicates |
| C5 | review | C | C1 | Control flow and operand-stack shuffles |
| C6 | review | C | C1 | Calls, construction, apply and argument arrays |
| C7 | review | C | C1 | Objects and property access |
| C8 | review | C | C1 | Closures and captured variable references |
| C9 | running | C | C1 | Globals and declarations |
| C10 | merged | C | C1 | Find and reduce the full test262 gate's long tail |
| C11 | review | C | C10 | Schedule the long full-mem test262 identities independently |
| C12 | deferred | C | C8, C5, C6 | Revisit captured lexical this initialization |
| C13 | todo | C | C3, D1 | Preserve the original caller context for generated-frame helpers |
| C14 | todo | C | C3, C5, C13 | Lower checked local operations with the correct error realm |
| C15 | deferred | C | C2, C5, D1 | Characterize TinyCC large-frame refusals under the existing stack budget |
| C16 | todo | C | C6, C7, D1 | Hand live tail-call operands to the normal QuickJS return path |
| C17 | deferred | C | C5, C6, C7 | Prove spread apply in its original JavaScript callers |
| C18 | deferred | C | C7, D1 | Revisit the supported contract for indexed reads |
| C19 | deferred | C | C7, C5, D1 | Distinguish callback-visible and exceptional caller locations |
| C20 | deferred | C | C7, C5, C18 | Restore two-operand property-key conversion on original source |
| D1 | review | D | C1 | ★ DLL driver |
| D2 | todo | D | D1 | ★ PDBs, JavaScript lines and named locals |
| D3 | todo | D | D1 | ABI, reentrancy and DLL stress |
| D4 | todo | D | D2 | DbgHelp checks on real qn DLLs |
| D5 | todo | D | D2 | qn-run flags for runtime controls |
