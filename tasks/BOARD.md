# Task board summary

| ID | Status | Phase | Depends on | Title |
|---|---|---|---|---|
| A1 | merged | A | none | ★ Toolchain + quickjs-ng |
| A2 | merged | A | none | ★ TinyCC |
| A3 | merged | A | A2 | ★ PDB risk check |
| A4 | merged | A | none | Initial JS test corpus |
| A5 | merged | A | A1 | test262 + check scripts |
| A6 | merged | A | A5 | test262 multiline error parsing fix |
| A7 | running | A | A6 | Differential fail-closed and unified Python tests |
| B1 | running | B | A1, A5 | ★ Engine hook + glue skeleton |
| B2 | todo | B | B1 | ★ Decoder + analysis |
| B3 | todo | B | B1 | Differential runner with modes |
| C1 | todo | C | B2 | ★ Emitter framework + memory driver + first opcodes |
