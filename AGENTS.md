# AGENTS.md — `tamp` Architecture & Conventions

`tamp` is a lightweight, native cross-platform (macOS / Linux / Windows) desktop text editor written in pure Sidra and powered by the Carafe GPU UI engine, with built-in JSON / YAML / TOML structured views and a GB-scale SumTree text engine.

## Architecture & Module Invariants

1. **100% Pure Sidra Core (Zero FFI outside `src/platform.sdr`, `src/main.sdr`, and `host/tamp_io/`)**:
   - `host/tamp_io/`: Self-contained non-`owns_main` cross-platform C bridge (`tamp_io.c` + `src/tamp_io.sdr`) providing strictly 4 OS/hardware primitives: read-only `mmap`/`CreateFileMapping`, SIMD NEON/AVX2/SSE2 newline+UTF-16 chunk scanning, 64KB streaming zero-bloat atomic save (`fsync` + `rename`), and process memory probing.
   - `src/buffer_kernel.sdr` & `src/sumtree_kernel.sdr`: SMT-verified pure bounds, UTF-8, Piece-Table split, SumTree summary conservation, B-Tree split/bulk-group fanout, 4KB Checkpoint window alignment & token clipping, compact `LexerState` bit-packing, single-pass multi-cursor offset advancement, viewport cursor clipping, and minimap kernels (`verified def`). Every verified function MUST be called by production code (`sidra verify --check-wired`, 0 orphan kernels).
   - `src/sumtree.sdr`: Persistent structural-sharing B-Tree SumTree (`MIN_FAN=8`, `MAX_FAN=16`, tracking `byteLen`, `newlines`, `utf16Len`) with O(log N) split/concat/typing-coalescing/queries and O(N) bottom-up bulk loading.
   - `src/vim_kernel.sdr` & `src/vim.sdr`: SMT-verified 80/20 Vim Mode state-machine kernels (`VimMode`, `VimOp`, IME/block-cursor arbitration, counts, half-page deltas, visual spans) + full 80/20 Vim modal editing engine with Text Objects, Command-line (`:`/`/`), and `.` dot-repeat.
   - `src/buffer.sdr`: GB-scale SumTree document engine (zero `lineStarts` / `lineIndexDirty`), auto-`mmap` (>4MB) + SIMD 64KB chunk open, streaming zero-bloat atomic save (<4MB peak RAM delta), zero-line-materialization `sliceViewportWindow`, O(1) structural-sharing Undo/Redo, and 100k+ cursor vectorized O(P + K) Multi-Select (`Cmd/Ctrl+D`, `Cmd/Ctrl+K->D`, `Cmd/Ctrl+Shift+L`, `Alt+Click`).
   - `src/yaml_parser.sdr`: Pure-Sidra line-aware YAML 1.2 parser with exact `(line, col)` source mapping and precise error diagnostics.
   - `src/structured.sdr`: Unified JSON / YAML / TOML structured tree engine (reusing `json` and `toml` official Sidra packages + line mapping), virtualized flattened tree with expand/collapse, path breadcrumbs (`root.server.ports[0]`), real-time key/value filtering, and source-line jump.
   - `src/highlight.sdr`: Dual-Checkpoint incremental syntax highlighter (64-line sparse checkpoints + 4KB byte-block checkpoints for mega single-lines) with compact bit-packed `LexerState`, three-layer left-rollback + right-lookahead + viewport-clip rendering, localized dirty-region invalidation, and Early-Stop.
   - `src/editor_view.sdr`: 120Hz viewport-virtualized GPU canvas code editor (`Painter` draw ops strictly for visible lines & horizontal byte windows, with O(log K) viewport cursor clipping and O(1)-bounded minimap sampling).
   - `src/structured_view.sdr`: Viewport-virtualized structured tree panel with semantic type coloring, copy path/value, filter bar, and jump-to-source.
   - `src/app_state.sdr` & `src/app_ui.sdr`: Multi-tab workspace state, large-file `mmap` open & streaming atomic save, Find/Replace, Goto Line, Command Palette (`Cmd/Ctrl+P`), and flat minimalist UI shell.
   - `src/platform.sdr` & `src/main.sdr`: Thin native host bridge (CLI argv + live modifiers + Carafe event/IME routing).
2. **Strict Effect & Layer Discipline**:
   - `[lints] effect-l3 = "deny"` and `effect-accidental-l3 = "deny"` in `sidra.toml`.
   - Zero `carafe.flex` imports; zero `Mk*` constructor prefixes; use `cell`/`@`/`<-`.
3. **Visual Taste**:
   - Flat, restrained minimalism: zero gradients, zero shadows on flat surfaces, crisp 1px hairline dividers, muted `tabularNums` line-number gutter, generous optical breathing room, soft diffuse shadow + hairline only on floating overlays (Command Palette, dialogs, toasts).
4. **macOS Deployment Target**:
   - Always pass `MACOSX_DEPLOYMENT_TARGET=14.0` for native macOS builds and tests.

## Verification Commands

```sh
MACOSX_DEPLOYMENT_TARGET=14.0 sidra check
MACOSX_DEPLOYMENT_TARGET=14.0 sidra verify --check-wired --timeout 15000
MACOSX_DEPLOYMENT_TARGET=14.0 sidra test
MACOSX_DEPLOYMENT_TARGET=14.0 make release
./build/tamp --smoke
```
