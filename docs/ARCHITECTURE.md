# qn execution architecture

This describes the C1 backend for the pinned quickjs-ng on Windows x64.
`interp` bypasses native execution. `mem` can compile a whole ordinary
bytecode function. `dll` still falls back for generated code. Decoding,
compilation and native calls are separate events.

## From a call to a native entry

1. `JS_CallInternal` performs the interpreter's initial interrupt poll,
   argument/stack checks and real frame setup, including var refs, the current
   stack frame and the callee realm. The B1 hook is after that setup. Generator
   resumes take the existing interpreter path, not this ordinary-frame hook.
2. `qn_glue.inc` applies the ordinary B1 entry policy. The low 31 bits of
   `qn_state` are a saturating call count; the high bit marks bytecode already
   counted as installed. At threshold `N` the first eligible call is `N+1`. Thresholds
   must be in `[0, 2147483646]`; minus-signed inputs are rejected. A B1
   hand-installed entry takes precedence. Generated entries currently require
   ordinary calls, including the usual `COPY_ARGV` variant. Constructor flags,
   bytecode-step tracing and insufficient remaining stack budget are per-call
   fallbacks, not permanent bytecode rejections.
3. If `mem` needs an entry, the glue bounds the bytecode length and operand
   depth (4,096 bytes and 32 slots in C1), then requires successful B2
   analysis. `qn_emit_core.c` preflights every instruction and CFG edge and
   emits one C translation unit. Nothing runs if any part is unsupported.
   The sizes are conservative limits for the initial compiler, not engine
   limits. The glue also checks for 32 KiB of spare QuickJS stack budget.
4. `qn_driver.c` optionally keeps and lints the C, compiles it with libtcc
   and relocates it as `TCC_OUTPUT_MEMORY`. It resolves `qn_set_helpers` and
   `qn_entry` by symbol and requires successful helper setup before publishing
   any entry. Decode, emission, compilation, relocation and ABI failures
   leave no entry and store a sticky rejection on the bytecode. A later call
   does not try the same failed compilation again.
5. Once entered, the function is never replayed in the interpreter.
   `qn_try_native` returns the owned result or `JS_EXCEPTION` with the original
   pending exception and, for generated failures, the surviving operand
   extent. The original `JS_CallInternal` `done` and `exception` labels
   finish the call. `QN_STRICT=1` instead throws on a **pre-entry** fallback
   and names the function, reason and (when known) blocker opcode.

There is no partially native function, OSR, deoptimization or interpreter call
from an emitter failure. A native `call` opcode can call another function
through normal `JS_CallInternal`; **that callee** independently follows
the entry policy for its class.

B4 handles non-ordinary entries separately. In mem and dll, each initial
generator, async-function (including `JS_EVAL_FLAG_ASYNC`), or
async-generator class activation records one fallback at its class entry.
Strict mode refuses synchronously, before allocating a saved frame or
promise or running initializers or body code. A saved-frame resume stays
interpreted without another policy check or count. The async bytecode
wrapper for module linking has the ordinary bytecode class: the ordinary
hook records `module_init` at linking, before executing the wrapper. Module
evaluation and top-level-await resumes are not additional fallback events.
These paths never attempt a C1 compilation. Interp neither refuses nor
counts them.

C1 registers integer/primitive/constant-pool pushes, simple arg/local
get/put/set (including short forms), `add`, `sub`, `lt`, `add_loc`, normal
`if`/`goto`/`return` variants, `drop`, simple `call` variants, and the B1
`nop`. No globals, properties, closure creation, constructors, tail calls,
or argument materialization are lowered. The generated registry, not a
separate support list, is the source of truth.

## Frame, slots and ownership

- The entry ABI is the B1 by-value `QnEntry` in `include/qn.h`. The entry
  borrows `ctx`, `sf`, the input `this` and `new.target`, and the frame-owned
  buffers. `sf->arg_buf`, not the original `argv` parameter, reflects padding
  and copying decisions. Reading locals/args duplicates their value; a
  consuming write transfers a value, publishes it in the real slot and frees
  the old value with the interpreter's `set_value`. The frame and any var
  refs are never copied. Shared teardown still closes var refs and frees owned
  arguments and locals. The interpreter's `sp` starts at `stack_buf` and
  remains there on native success, hand-installed exits and policy refusal.
- Each B2 block has one C label. An instruction's `depth` and `depth_out`
  determine which named C locals (`stk0`, `stk1`, …) are live. There is no
  dynamic operand-stack pointer or tag/owner bitmap. On each normal incoming
  edge, the successor uses the same slot numbers and receives exactly its
  validated depth. A slot outside the live range may contain stale bits and
  must not be read or freed. A return transfers its one result (or immediate
  `undefined`); a residual operand stack on a normal return is not supported.
- Before a helper that can throw, allocate, invoke JS or free a value with
  finalization, emit a source-backed `sf->cur_pc` update. It normally denotes
  the end of the opcode, so the engine's `cur_pc - byte_code_buf - 1` lookup
  is valid. For interrupt polls, set the selected successor PC, clamping
  bytecode offset zero to the valid entry PC. Follow the interpreter's poll
  sites, including both conditional outcomes and all unconditional branches;
  the normal call path supplies its own initial poll. A host handler may
  change during a callback. Pure dup and bytecode/constant reads cannot call
  JS and do not need to publish a new PC.
- Helpers mirror the pinned `JS_CallInternal` cases, including slow paths.
  The exception handoff is specified at the **point of failure**, not by the
  opcode's input or output depth. For instance, `add`, `sub`, and `lt`
  consume both inputs even if conversion throws; the interpreter clears the
  corresponding slots to `undefined` on that edge. Generated code transfers
  neither input. `add_loc` borrows the real local slot and consumes only
  the RHS. It follows the pin's string branch, including reading the local
  again after conversion.
- `call` moves its argument values to mutable, contiguous `qn_argv`
  scratch. The helper uses `JS_CallInternal` with flags zero, so the callee
  may replace its arguments in that array. The helper consumes the callee
  and the **current** argument values in forward order on success only.
  On error, the emitter retains the callee, moves the current `qn_argv`
  values back to their original `stkN` positions, and hands off the full
  failing call operand set, including any earlier live prefix.
- Per-depth `qn_exception_N` labels move the remaining owned prefix
  `[0, N)` to the real operand buffer in stack order. No dup, free or JS
  call occurs during the transfer. The non-empty tail uses
  `H->exception_stack` to publish the extent in this ordinary activation's
  otherwise unused `sf->cur_sp`. The hook initializes and consumes that
  slot only for its own generated entry, using the active image reference
  even if a callback replaced the cached entry. It restores the engine's
  local `sp` and clears the out slot before dispatching to `exception`.
  Generated locals, argv and the out slot are per activation; there is no
  global scratch, frame layout change or coroutine handoff.
- The engine prepares the backtrace before releasing surviving operands.
  It walks catchable operands top-down; an uncatchable interrupt instead
  closes frame var refs and releases the frame's owned slots (including
  live operands) in forward order. Generated tails leave the failing PC
  and pending exception alone and do not implement any of this logic.
  There are no native catch targets, iterator closes, finally continuations
  or coroutine resume edges. B2 marker and edge metadata describes analysis,
  not permission to execute those paths. Reject them before entry. E1 owns
  native handlers; E4 owns full diagnostic/stack-text parity.

## Prelude and helper ABI

`tools/gen/gen_registry.py` generates the opcode registry, private ops
includes, helper definitions and prelude into `build/generated/`. The
prelude contains no system headers: it uses the host declarations of
`JSStackFrame` and the pin's unboxed `JSValue`/union, with fixed Windows x64
scalar types and generated size/offset assertions. Generated code contains
neither embedded engine pointers nor direct references to JS engine symbols.
It calls runtime operations only through `const QnHelpers *H`. The
freestanding `memset`/`memcpy` in the same unit serve compiler-generated
aggregate operations, not JS runtime calls.

`abi_version` is first. Helper slots are explicitly numbered in their
families' `.def` files; the generator sorts on slot number, not file name.
An append preserves the established prefix. Changing any existing slot
(order, signature, semantics or ownership), the entry ABI, or any exposed
layout is a coordinated ABI change requiring a version bump. New memory
images are built and bound within one engine build; no module is reused
across ABI versions or processes. Version 2 changes slot 11 (`call`) from
consuming on both exits to consuming only on success and appends the
non-throwing `exception_stack` helper at slot 12. See [Adding an opcode](ADDING_AN_OPCODE.md)
for the exact registration and merge convention.

## Cache lifetime, threading and tooling

- `JSFunctionBytecode.qn_mem` is zeroed on allocation/deserialization,
  process-local and not serialized. Every closure of a bytecode shares its
  entry and rejection record. The cache owns one reference to a `QnMemImage`
  retaining the `TCCState` that owns relocated executable pages and unwind
  registration. The code only borrows its bytecode during an active call.
- Bytecode release drops the cache reference. `qn_set_native` can clear or
  replace an entry and releases the previous image; clearing permits an
  eligible, unrejected bytecode to compile again. Each active native call
  pins its image until it returns, including if a JS/host callback replaces
  the entry. No failed compile or failed install publishes an entry.
  `tcc_delete` unwinds and releases the mapping on final release or failed
  relocation/setup. The Windows build adapter in `qn_driver_win.h` passes
  size zero for `VirtualFree(MEM_RELEASE)`: the pin supplies a nonzero size,
  which Windows rejects. This is not a permanent-memory cache or the future
  DLL never-unload policy. Hand entry lifetimes remain the caller's
  responsibility.
- QuickJS owns runtime/thread isolation. Cache and image-reference writes
  are confined to the thread operating that runtime. Independent worker
  runtimes may compile concurrently; qn serializes all its libtcc API
  operations including deletion, as the pin has compiler-global state.
  Decode, emission, lint, entry execution and JS callbacks run outside that
  lock. The helper table is immutable after publication and points to
  engine operations, not a particular runtime.
- The engine consumers link the vendored static `qn::tcc`. The driver uses
  the staged `build/tinycc/runtime` predefines via the configured lib path,
  but memory code is linked `-nostdlib`. `QN_KEEP_C=1` saves `.c` files to
  `QN_DIR` (default `%TEMP%\qn\<pid>`). `QN_LINT=1` runs real `clang-cl`
  syntax checking with `/W4 /WX /TC -fsyntax-only` and rejects failures.
  An exclusive create retries with a fresh serial if a retained name
  already exists; other source I/O failures reject before entry. Lint
  artifacts are removed unless requested. DLLs, PDBs, source mapping
  directives and debug-level integration are not emitted by C1.

## Statistics and strict tests

`QN_STATS=1` writes a separate stderr trailer. Counters aggregate runtimes
and are atomic, not a transactional snapshot. `compile_attempts` counts
preparations of an eligible empty memory cache, including preflight
rejections and recompilations after an explicit clear; `compile_time_ms` is
cumulative elapsed milliseconds for these attempts (including compiler lock
wait and optional lint). Cached rejection or reuse does not add attempts.
`compiled_functions` is the B1 unique install count and can include hand
entries. `native_calls` counts completed entries, including
`native_exceptions`. Each fallback increments one `fallback.*` reason,
including strict refusals that run no body. The printed `fallbacks` total is
the sum of the same sampled reason rows. `compiled_opcode.<name>` counts
**static instruction occurrences** for each successful generated install, not
executions; `fallback_opcode.<name>` counts fallback calls with that known
first blocker, including repeated calls to rejected bytecode. Unidentified
failures, for example a TCC diagnostic, have no opcode row.

B3 compares raw streams and status with stats off, then probes stats
separately. A strict/min-compiled annotation applies to every selected
native mode. The shared corpus is not made strict before DLL support; C1's
`qn_mem.focused` uses `interp,mem`, strict policy, exact counters and real
cache inspection to prove addition, a bounded loop and a call. Its
compile-only wrappers never execute, so wrapper fallback cannot masquerade
as native success.
