# tamp

A lightweight, native cross-platform (macOS / Linux / Windows) desktop text editor written in pure **Sidra** and powered by the **Carafe** GPU UI engine — built for instant cold startup, 120Hz viewport-virtualized editing of large files, minimalist visual clarity, and native structured views for **JSON / YAML / TOML**.

## Features

- **GB-Scale Persistent B-Tree `SumTree` Engine** (`byteLen`, `newlines`, `utf16Len`) with O(log N) edit/query, continuous typing coalescing, O(1) structural-sharing Undo/Redo snapshots, zero-copy read-only `mmap` (>4MB) + ARM64 NEON / x86 AVX2+SSE2 SIMD 64KB chunk indexing, streaming zero-bloat atomic save (<4MB peak RAM delta), zero-line-materialization viewport slicing (`sliceViewportWindow`), and 56 SMT-verified (`sidra verify`, 0 orphan) kernels.
- **500MB Minified JSON: Pure-Sidra Hardware SIMD Structural Tape + Virtual Pretty-Print + Zero-AST Structured Tree**: 100% pure-Sidra `std.simd` (`U8x16` + `prefixXor`) flat Tape index (zero AST object tree, O(1) subtree skip, emitting 4KB JSON `LexerState` checkpoints + 64-entry sparse virtual-line checkpoints), zero-copy **Virtual Pretty-Print** (`Cmd/Ctrl+Shift+P` or Raw/Pretty pill) with indent guides and O(1) code folding without mutating a single byte of the source file, direct value editing with choice of compressed save (`Cmd/Ctrl+S`) or streaming atomic pretty-formatted save, and instant 500MB Structured Tree browsing with virtual mega-array buckets, 2.5 GB/s pure-Sidra SIMD Key/Value filtering, breadcrumb copy, and exact source-byte jump.
- **120Hz Viewport-Virtualized GPU Canvas + Dual-Checkpoint Highlighting + Vector Code Minimap**: renders strictly visible lines and horizontal byte windows with muted `tabularNums` line numbers, 64-line sparse + 4KB byte-block state-machine Checkpoint highlighting with localized Early-Stop & lookahead clipping (16+ languages, accurate even 50MB deep into a single line), CJK IME support, and a `74px` 120Hz GPU vector minimap (`Cmd/Ctrl+M`).
- **80/20 Vim Mode** (`--vim`, status bar `VIM` toggle, or Command Palette): `Normal` (Block Cursor) / `Insert` / `Visual` (`v`/`V`) / `Command-line` (`:w`, `:q`, `:wq`, `:q!`, `:<line>`, `/<term>`, `n`/`N`), `[count]` + `h/j/k/l`/`w/b/e`/`0/^/$`/`gg/G`/`%`/`f/F/t/T` + `;`/`,`/`Ctrl+d`/`Ctrl+u`/`{`/`}`, operators `d/c/y/>/<` × motions & text objects (`iw/aw/i"/a"/i'/a'/i(/a(/i[/a[/i{/a{`), `dd/yy/cc/D/C/Y`, `i/I/a/A/o/O`, `x/X`, `r<ch>`, `J`, `p/P`, `u`/`Ctrl+r`, `.` dot-repeat, and system clipboard sync.
- **100,000+ Cursor Vectorized Multi-Select**: `Cmd/Ctrl+D` (select word / add next occurrence), `Cmd/Ctrl+K` then `Cmd/Ctrl+D` (skip & add next), `Cmd/Ctrl+Shift+L` (split selection into line-end cursors), `Alt/Option+Click` (toggle cursor), `Esc` (collapse to primary), backed by single-pass O(P + K) SumTree rebuild, O(1) structural-sharing Undo/Redo, and O(log K) viewport cursor clipping.
- **Native JSON / YAML / TOML Structured View**: toggle seamlessly between **Source / Structured / Split** (`Cmd/Ctrl+1/2/3`), expand/collapse nodes, inspect `root.a.b[0]` breadcrumbs, filter keys/values in real time, copy path or value, click any node to jump straight to its source line, and view exact `Ln:Col` diagnostics when syntax is invalid.
- **Keyboard-First Editing**:
  - `Cmd/Ctrl+P` — Command Palette
  - `Cmd/Ctrl+Shift+P` — Toggle JSON Virtual Pretty-Print (Zero-Copy)
  - `Cmd/Ctrl+D` / `Cmd/Ctrl+K → Cmd/Ctrl+D` / `Cmd/Ctrl+Shift+L` — Multi-Select
  - `Cmd/Ctrl+M` — Toggle Code Minimap
  - `Cmd/Ctrl+O` / `Cmd/Ctrl+S` / `Cmd/Ctrl+N` / `Cmd/Ctrl+W` — Open / Save / New Tab / Close Tab
  - `Cmd/Ctrl+F` / `F3` — Inline Find & Replace
  - `Cmd/Ctrl+G` — Go to Line
  - `Cmd/Ctrl+1` / `2` / `3` — Source / Structured / Split view
  - `Cmd/Ctrl+Z` / `Cmd/Ctrl+Shift+Z` — Undo / Redo
  - `Cmd/Ctrl+A` / `C` / `X` / `V` — Select All / Copy / Cut / Paste
  - `Tab` / `Shift+Tab` — Indent / Outdent, `Enter` — Auto-indent

## Usage

```sh
# Open a blank scratch tab
./build/tamp

# Open one or more files directly from the command line
./build/tamp config.toml package.json deploy.yaml
```

## Build & Verify

```sh
# Typecheck, static Z3 verification, and unit/perf/UI tests
MACOSX_DEPLOYMENT_TARGET=14.0 sidra check
MACOSX_DEPLOYMENT_TARGET=14.0 sidra verify --check-wired --timeout 15000
MACOSX_DEPLOYMENT_TARGET=14.0 sidra test

# Build optimized Release binary (and optional macOS Tamp.app)
MACOSX_DEPLOYMENT_TARGET=14.0 make release
MACOSX_DEPLOYMENT_TARGET=14.0 make app

# Run headless native smoke test
./build/tamp --smoke
```
