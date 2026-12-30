# AGENTS.md — `tamp` Architecture & Conventions

`tamp` is a lightweight, native cross-platform (macOS / Linux / Windows) desktop text editor written in pure Sidra and powered by the Carafe GPU UI engine, with built-in JSON / YAML / TOML structured views.

## Architecture & Module Invariants

1. **100% Pure Sidra Core (Zero FFI outside `src/platform.sdr` & `src/main.sdr`)**:
   - `src/buffer_kernel.sdr`: SMT-verified pure bounds/index/UTF-8/multi-select-merge/minimap/viewport-window kernels (`verified def`). Every verified function MUST be called by production code (`sidra verify --check-wired`, 0 orphan kernels).
   - `src/vim_kernel.sdr` & `src/vim.sdr`: SMT-verified 80/20 Vim Mode state-machine kernels (`VimMode`, `VimOp`, IME/block-cursor arbitration, counts, half-page deltas, visual spans) + full 80/20 Vim modal editing engine with Text Objects, Command-line (`:`/`/`), and `.` dot-repeat.
   - `src/buffer.sdr`: Piece-Table document engine + line-offset index + Sublime-grade Multi-Select (`Cmd/Ctrl+D`, `Cmd/Ctrl+K->D`, `Cmd/Ctrl+Shift+L`, `Alt+Click`) + single-transaction atomic multi-edit Undo/Redo + UTF-8/word navigation + find/replace + auto-indent.
   - `src/yaml_parser.sdr`: Pure-Sidra line-aware YAML 1.2 parser with exact `(line, col)` source mapping and precise error diagnostics.
   - `src/structured.sdr`: Unified JSON / YAML / TOML structured tree engine (reusing `json` and `toml` official Sidra packages + line mapping), virtualized flattened tree with expand/collapse, path breadcrumbs (`root.server.ports[0]`), real-time key/value filtering, and source-line jump.
   - `src/highlight.sdr`: Viewport-only syntax highlighter reusing `carafe_ui.syntax` with bounded per-line caching and file-extension auto-detection.
   - `src/editor_view.sdr`: 120Hz viewport-virtualized GPU canvas code editor (`Painter` draw ops strictly for visible lines).
   - `src/structured_view.sdr`: Viewport-virtualized structured tree panel with semantic type coloring, copy path/value, filter bar, and jump-to-source.
   - `src/app_state.sdr` & `src/app_ui.sdr`: Multi-tab workspace state, file I/O, Find/Replace, Goto Line, Command Palette (`Cmd/Ctrl+P`), and flat minimalist UI shell.
   - `src/platform.sdr` & `src/main.sdr`: Thin native host bridge (CLI argv + Carafe event/IME routing).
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
