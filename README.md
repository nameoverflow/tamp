# tamp

A lightweight, native cross-platform (macOS / Linux / Windows) desktop text editor written in pure **Sidra** and powered by the **Carafe** GPU UI engine — built for instant cold startup, 120Hz viewport-virtualized editing of large files, minimalist visual clarity, and native structured views for **JSON / YAML / TOML**.

## Features

- **Piece-Table Document Engine** with transactional Undo/Redo, UTF-8 safe editing, and SMT-verified (`sidra verify`) cursor/selection/line/viewport boundary kernels.
- **120Hz Viewport-Virtualized GPU Canvas**: renders strictly visible lines with muted `tabularNums` line numbers, multi-language syntax highlighting (16+ languages), active-line subtle cue, click/drag selection, double-click word selection, CJK IME support, and smooth scrolling.
- **Native JSON / YAML / TOML Structured View**: toggle seamlessly between **Source / Structured / Split** (`Cmd/Ctrl+1/2/3`), expand/collapse nodes, inspect `root.a.b[0]` breadcrumbs, filter keys/values in real time, copy path or value, click any node to jump straight to its source line, and view exact `Ln:Col` diagnostics when syntax is invalid.
- **Keyboard-First Editing**:
  - `Cmd/Ctrl+P` — Command Palette
  - `Cmd/Ctrl+O` / `Cmd/Ctrl+S` / `Cmd/Ctrl+N` / `Cmd/Ctrl+W` — Open / Save / New Tab / Close Tab
  - `Cmd/Ctrl+F` — Inline Find & Replace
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
