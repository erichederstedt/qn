# Adding an opcode

Start with [the execution architecture](ARCHITECTURE.md) and your task's
`Owns` list. Own an opcode in exactly one family. Do not edit the decoder,
frame, glue or generated registries to make a family test pass. Request a
core change if an opcode needs unsupported control flow, a new frame kind,
more cleanup machinery or a new generated type.

## 1. Find the final opcode and the interpreter case

Use the pinned `third_party/quickjs-ng/quickjs-opcode.h` final `DEF` list.
`def` entries are temporary compiler instructions and not executable.
Look in `JS_CallInternal` in the pinned `quickjs.c` for `CASE(OP_name)`.
Read any shared labels, macros and functions it dispatches to, through
their success **and** failure exits. Check implicit operands and optimized
variants; the JavaScript spelling alone doesn't tell you what ran.

Use `QN_DUMP=1` for the actual disassembly of the root and nested
functions, with the same qjs grammar selection as the B3 corpus runs:

```powershell
$env:QN_DUMP = "1"
.\build\tools\qn-run\qn-run.exe --decode-only --auto path/to/fixture.js
Remove-Item Env:QN_DUMP
```

Use `--script` only to explicitly inspect forced Script bytecode, as in
the supplemental decode sweep. In `QnInstruction`, use B2's decoded
operands (including implicit short forms and sign extension), `depth`,
`depth_out`, and `target`. Do not re-read little-endian bytecode in an emitter.
An exception region or a finally/resume/iterator edge is not an ordinary
transfer. Defer those changes to the task implementing the relevant
runtime path.

## 2. Write the private runtime helper

Add a `static qn_op_<name>` function to `src/qn/ops/<family>.inc`. This is
compiled inside the real engine TU after `quickjs.c`, so use the same
internal operations and order as the interpreter. Match its fast-path
representations and slow-path behavior: `arith.inc` shows the `add` and
`sub` integer/float paths and how to adapt the VM's two-slot slow helpers.
Document which parameters/results are borrowed or owned and what the helper
consumes even when it throws. Never clear or replace the pending exception
as part of generated cleanup.

Some opcodes only need inline C and existing helpers (e.g. getting a local
uses `H->dup_value`). Do not copy private object layouts or import runtime
symbols into generated C.

## 3. Append the helper ABI entry

Add a one-line declaration to `src/qn/helpers/<family>.def`, for example
the existing add helper:

```c
QN_HELPER(5, JSValue, add, (JSContext *ctx, JSValue lhs, JSValue rhs))
```

The third argument is the member name (`H->add`); glue binds it to
`qn_op_add`. Use C types available to both the host and the headerless
prelude. If a necessary type isn't there, ask for a core change. The
generator reads the family files and emits both declarations from this entry.

Slots begin at zero **after** `abi_version`. Append at the current next slot;
never fill a hole, insert into a released prefix, recycle a number or sort
by family. Parallel workers append on their branches; the coordinator
assigns final slots or renumbers **only the new unmerged suffix** before
integration. Duplicate slots/names and gaps are generator errors. Do not
reorder, change signatures or subtly change the ownership contract of
existing slots. Such changes, including layout changes, require a core
task and `QN_HELPERS_ABI_VERSION` bump.

## 4. Register and emit the opcode

In `src/qn/emit/<family>.c`, include `qn_emit_core.h`. Add a literal
registration with a **distinct emitter symbol** for each final opcode.
The generator rejects duplicate opcodes and duplicate registered symbols.
To share code, let separate thin shims call a private lowering, as in
`emit/arith.c`:

```c
QN_REGISTER_OP(OP_add, qn_emit_add) { return qn_lower_binary_consume(opaque); }
QN_REGISTER_OP(OP_sub, qn_emit_sub) { return qn_lower_binary_consume(opaque); }
```

Here the macro starts the definition of `int emitter(void *opaque)`. With a
semicolon it instead declares that prototype. In the lowering, cast `opaque`
to `QnEmitter *` and get the current
`QnInstruction` with `qn_emit_insn`. `qn_emitf` appends C text to the
function; return zero when the lowering is complete. Return nonzero for
unsupported operand/control/cleanup shapes. The entire candidate is then
discarded and may interpret from the beginning. Do **not** emit a runtime
fallback or an unchecked helper call as a placeholder.

For `add`, `left = depth - 2` gives the lower input slot. Emit
`qn_emit_pc(e)` **before** the `H->add` call, store the owned result in
`stk[left]`, and test its exception tag. Use `qn_emit_exception(e, left)`
to declare the error edge, and format its returned depth as
`goto qn_exception_<depth>;`. The handoff moves only the surviving lower
prefix into the real operand buffer for shared engine cleanup; `add`
already consumed both inputs. Do not re-use the old RHS or free the result
slot on error. Use each helper's actual failure convention, including
negative status returns.

At branches use the decoded block/PC accessors, emit the opcode's explicit
taken/jump edges, and preserve the interpreter's interrupt polling. The
core emits the ordinary `NEXT` gotos. Finish zero-successor blocks with a
return or a measured exception exit; never let a C label fall into another
block or into the handoff by accident. Only `[0, depth_out)` remains live on
ordinary exits. New call-like operations that borrow mutable contiguous
arguments can request statically sized `qn_argv` scratch with
`qn_emit_need_argv`; consult `emit/calls.c` before sharing that logic.

### Ownership checklist

- Identify each stack/arg/local input as borrow, duplicate, move, or
  consume. At merges every live C slot must have exactly one owned value.
- Do not release a frame buffer or own its lifetime. Use real arg/local
  slots, `set_value` ordering, and the same ref-count operations as the VM.
- For each throwing path, inventory the values already consumed and the
  owned values still live. Transfer only the contiguous live prefix in
  interpreter order; never free it ahead of engine exception handling. If
  the real cleanup needs additional machinery, defer the opcode.
- Write the bytecode PC before allocating, throwing, calling JS or
  doing effectful frees. Update at each relevant operation, including
  polls after choosing a branch. Do not reset the PC on error.
- Read conversion and callback cases for reentry, twice-read locals,
  mutable argv, and freeing a displaced value. For `call`, the callee and
  current, not original, scratch argv survive on error. On exception
  preserve the pending value (including non-`Error` throws); do not retry
  in the VM.
- Verify terminal success transfers the return value without a duplicate
  or a subsequent free. Keep shared interpreter teardown in charge of the
  frame and all frame-owned slots.

## 5. Prove the opcode executed

Add differential tests in `tests/js/<family>/` for normal cases, value/tag
edges, and throwing/reentrant cases with live refcounted operands.
For a fixture where **all executed bytecode functions** should compile, the
strict headers are:

```js
// qn: strict
// qn: min-compiled=1
```

They apply to **all selected native modes**. Select `--modes interp,mem`
for a focused alternate corpus under `build/strict-<family>/` only if
every executed wrapper and function is eligible in the default B3 grammar.
Copying a fixture or selecting only mem does **not** bypass B4's strict
`module_init` refusal at module linking. Do not add mem-only strict
headers to the shared all-mode corpus before DLL and module support,
remove existing headers, or count wrapper fallback as native execution.
Keep unannotated parity tests in the shared family directory.

Even a Script declaration wrapper can need globals, `fclosure` and other
not-yet-supported opcodes. When the wrapper is ineligible (including
module-init refusal), use a focused CTest like `tests/c/native_mem_test.c`:
compile-only the wrapper, instantiate the real child bytecode function,
and call it under strict mem with interpreter reference output. Require
an actual generated entry/native calls and record how execution reaches
each assigned opcode; a static install row, successful decode or matching
output alone proves neither. Use `JS_ABORT_ON_LEAKS` in a build with
`ENABLE_DUMPS`, and exercise normal and exceptional releases of owned values.

Per [the task board](../tasks/README.md#phase-c-family-handoff), declare
your compiled test target and `qn_family.<family>` CTest(s) in
`tests/c/families/<family>/tests.cmake`. Your only shared root CMake change
is an additive `include(...)` of that file in the test section. Run with
`QN_THRESHOLD=0`, `QN_STRICT=1` in mem and `QN_LINT=1`; retain the interpreter
comparison and leak checks. Do not edit the registry rules or another
family's tests.

## 6. Run the checks

In the VS 2022 x64 environment from [Toolchain](NOTES.md#toolchain), use
worktree-local directories. For PowerShell:

```powershell
$env:QN_DIR = "$PWD\out\qn"
$env:TEMP = "$PWD\out\tmp"
$env:TMP = $env:TEMP
New-Item -ItemType Directory -Force $env:QN_DIR, $env:TEMP | Out-Null
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_LINKER=lld-link
cmake --build build
ctest --test-dir build --output-on-failure
python scripts/run_js_tests.py --modes interp,mem

$env:QN_THRESHOLD = "0"
$env:QN_LINT = "1"
ctest --test-dir build -R '^qn_mem\.' --output-on-failure
ctest --test-dir build -R '^qn_family\.consts' --output-on-failure
# Only for an eligible strict corpus with no refused module wrapper:
python scripts/run_js_tests.py --modes interp,mem --tests build/strict-consts
Remove-Item Env:QN_LINT
python scripts/check.py --quick
```

Substitute your family CTest name and, if applicable, the directory staged
for its strict corpus.
`QN_KEEP_C=1`
keeps C for debugging; `QN_STATS=1` displays installs, native calls,
fallback reasons and opcode counts, and `QN_DUMP=1` prints bytecode.
Leave diagnostics off for raw stream comparisons except as enabled by the
harness. Inspect the produced C and the exact stack slots on error if an
opcode fails lint, reference parity, or a leak check. Defer unsupported
shapes before native entry; never fix a failing proof by weakening it.
