# AGENTS.md — `tamp` Architecture & Conventions

`tamp` is a lightweight, native cross-platform (macOS / Linux / Windows) desktop text editor written in **100% pure Sidra** and powered by the Carafe GPU UI engine, with built-in JSON / YAML / TOML structured views, a GB-scale SumTree text engine, and pure-Sidra hardware SIMD JSON Structural Tape & Virtual Pretty-Print.

## Hard Architectural Redlines

1. **Strict Zero-C Policy & Primitive Escalation**:
   - `tamp` is strictly a **100% pure Sidra** application. **NEVER** add any new C / Objective-C / C++ / Python / JS / HTML code to the `tamp` repository.
   - **NEVER** put any business logic, parsers, state machines, search, formatting, or diff algorithms (e.g. JSON Structural Tape, Virtual Pretty-Print, Filter Lens, Diff) into C.
   - When an OS, hardware, or GUI primitive is missing (e.g. `mmap`, streaming `FileWriter + fsync`, portable byte-level SIMD, `argv` injection under `owns_main`, live modifier keys), **STOP and sink that primitive upstream into the Sidra standard library or Carafe** instead of piling C shims in `host/`.
   - The existing `host/` directory (`host/tamp_io/`, `host/tamp_cli.c`, `host/linux/`) is strictly a **temporary transitional shim**; once the upstream Sidra / Carafe primitives land, the entire `host/` directory will be deleted to reach 0 lines of C.
2. **Spec-First Formal Verification & Zero-Orphan Kernels**:
   - All decidable state-transition, bounds, indexing, bit-packing, and bidirectional mapping invariants MUST live in `*_kernel.sdr` (`verified def`) and serve as the single source of truth called directly by production hot paths (`MACOSX_DEPLOYMENT_TARGET=14.0 sidra verify --check-wired --timeout 15000`, strictly **0 orphan**).
3. **Strict Effect, Loop & Layer Discipline**:
   - `[lints] effect-l3 = "deny"` and `effect-accidental-l3 = "deny"` in `sidra.toml`.
   - Zero `while` loops: **NEVER** use `while` anywhere in `src/` or `tests/`. Always use immutable state loops `for (a = init, ...) { ... continue(nextA, ...) }` (or `for x in xs { ... }` for traversal), avoiding redundant `Cell` counters.
   - Zero `carafe.flex` imports; zero `Mk*` constructor prefixes; use `cell` / `@` / `<-`.
4. **Visual Taste**:
   - Flat, restrained minimalism: zero gradients, zero shadows on flat surfaces, crisp 1px hairline dividers, muted `tabularNums` line-number gutter, generous optical breathing room, soft diffuse shadow + hairline only on floating overlays (Command Palette, dialogs, toasts).
5. **macOS Deployment Target**:
   - Always pass `MACOSX_DEPLOYMENT_TARGET=14.0` for native macOS builds and tests.

## Architecture & Module Map

- `host/tamp_io/` *(transitional shim — frozen, pending upstream stdlib deletion)*: Minimal cross-platform C bridge providing read-only `mmap`/`CreateFileMapping`, SIMD newline+UTF-16 chunk scanning, 64KB streaming atomic save (`fsync` + `rename`), and process memory probing.
- `src/buffer_kernel.sdr`, `src/sumtree_kernel.sdr`, `src/json_tape_kernel.sdr`, `src/filter_lens_kernel.sdr`, `src/diff_kernel.sdr`, `src/vim_kernel.sdr`: 70 SMT-verified pure kernels (`verified def`, 109 obligations, 0 orphan) covering bounds, UTF-8, Piece-Table splits, SumTree summary conservation, B-Tree split/bulk fanout, 4KB Checkpoint alignment & token clipping, compact `LexerState` bit-packing, multi-cursor offset advancement, viewport cursor clipping, minimap geometry, 64-bit JSON Structural Tape bit-packing, O(1) subtree skip bounds, depth clamping, code folding hidden-line accounting, bidirectional Virtual Pretty-Print column/source-byte mapping, Filter Lens bidirectional projection & monotonicity preservation, `tail -f` growth/truncation/inode-rotation classification & zero-jump viewport stability, Side-by-Side Diff Hunk row alignment, context-collapse conservation, intra-line highlight clamping, and Vim state transitions.
- `src/sumtree.sdr`: Persistent structural-sharing B-Tree SumTree (`MIN_FAN=8`, `MAX_FAN=16`, tracking `byteLen`, `newlines`, `utf16Len`, with `SrcOrig`, `SrcAdd`, and zero-copy `SrcTail(Int)` segments) with O(log N) split/concat/typing-coalescing/queries and O(N) bottom-up bulk loading.
- `src/filter_lens.sdr`: 100% pure-Sidra multithreaded `mmap` (`ImmBytes`) 64-byte hardware SIMD chunked search (`std.simd` + `std.conc.parMap`), linear-time Thompson NFA regex engine (ReDoS-immune, with automatic required-literal SIMD pre-filtering), editable Filter Lens virtual projection (writing edits & Multi-Select batch replace directly back to the SumTree with single-step Undo), and real-time `tail -f` incremental append + POSIX inode rotation detection + zero-jump historical viewport stability.
- `src/diff_engine.sdr` & `src/diff_view.sdr`: 100% pure-Sidra parallel line-level xxHash64 fingerprinting (`~76MB/10M lines`), adaptive linear/incremental Histogram Diff (with O(1) midpoint alignment probing + strided anchors + Myers fallback), synchronized O(log S) display segments with clickable unchanged-context folding, viewport-only character/word intra-line diff, live <1 ms incremental re-diff on direct editing, and 120Hz dual-pane GPU Diff canvas & minimalist toolbar.
- `src/json_tape.sdr`: 100% pure-Sidra hardware SIMD (`std.simd` `U8x16` + `std.bits.prefixXor`) JSON Structural Tape builder (zero AST object tree, ~1/8 source footprint, emitting 4KB JSON `LexerState` checkpoints + 64-entry sparse virtual-line checkpoints), Virtual Pretty-Print projection & O(1) code folding, zero-allocation Key/Value search, ancestor breadcrumb reconstruction, and streaming zero-bloat formatted JSON save.
- `src/vim.sdr`: Full 80/20 Vim modal editing engine with Text Objects, Command-line (`:`/`/`), and `.` dot-repeat.
- `src/buffer.sdr`: GB-scale SumTree document engine (zero `lineStarts` / `lineIndexDirty`), auto-`mmap` (>4MB) + SIMD 64KB chunk open, streaming zero-bloat atomic save (<4MB peak RAM delta), zero-line-materialization `sliceViewportWindow`, O(1) structural-sharing Undo/Redo, and 100k+ cursor vectorized O(P + K) Multi-Select (`Cmd/Ctrl+D`, `Cmd/Ctrl+K->D`, `Cmd/Ctrl+Shift+L`, `Alt+Click`).
- `src/yaml_parser.sdr`: Pure-Sidra line-aware YAML 1.2 parser with exact `(line, col)` source mapping and precise error diagnostics.
- `src/structured.sdr`: Unified JSON (zero-AST Structural Tape) / YAML / TOML structured tree engine with expand/collapse, path breadcrumbs (`root.server.ports[0]`), real-time key/value filtering, and source byte/line jump.
- `src/highlight.sdr`: Dual-Checkpoint incremental syntax highlighter (64-line sparse checkpoints + 4KB byte-block checkpoints seeded directly from JSON Structural Tape for mega single-lines) with compact bit-packed `LexerState`, three-layer left-rollback + right-lookahead + viewport-clip rendering, localized dirty-region invalidation, and Early-Stop.
- `src/editor_view.sdr`: 120Hz viewport-virtualized GPU canvas code editor (Raw horizontal windowing + Virtual Pretty-Print with fold chevrons, O(log K) viewport cursor clipping, and O(1)-bounded minimap sampling).
- `src/structured_view.sdr`: Viewport-virtualized structured tree panel (zero-AST Tape mode for 100MB–500MB JSON + YAML/TOML inspector) with semantic type coloring, copy path/value, live filter bar, and jump-to-source-byte.
- `src/app_state.sdr` & `src/app_ui.sdr`: Multi-tab workspace state, large-file `mmap` open & streaming atomic save (compressed or formatted), Raw/Virtual Pretty toggle, Find/Replace, Goto Line, Command Palette (`Cmd/Ctrl+P`), and flat minimalist UI shell.
- `src/platform.sdr` & `src/main.sdr`: Thin native host entry (CLI argv + live modifiers + Carafe event/IME routing).

## Verification Commands

```sh
MACOSX_DEPLOYMENT_TARGET=14.0 sidra check
MACOSX_DEPLOYMENT_TARGET=14.0 sidra verify --check-wired --timeout 15000
MACOSX_DEPLOYMENT_TARGET=14.0 sidra test
MACOSX_DEPLOYMENT_TARGET=14.0 make release
./build/tamp --smoke
```
