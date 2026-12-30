# Tamp

A fast, lightweight native text editor for **macOS**, **Linux**, and **Windows** — built to open, search, diff, and edit multi-gigabyte files at 120 Hz without freezing or blowing up memory.

![Tamp split source and structured JSON view](assets/tamp-editor.png)

## Built for Files Other Editors Can't Open

Measured on real multi-GB workloads (Apple Silicon, Release build):

| Workload | What Tamp Does | Measured Result |
| --- | --- | --- |
| **1 GB log file** | Cold open, mid-file edit, and atomic save to disk | **681 ms** open · **+1.96 MB** RAM · **46 µs** edit · zero-growth streaming save |
| **10 GB live filter & `tail -f`** | Literal/regex search, edit matches in place, follow growing logs | **15–22 GB/s** search · direct write-back with undo · **0 px** scroll jump while reading history |
| **Dual 512 MB side-by-side diff** | 1 GB total file comparison with live editing on either pane | **28 ms** diff · **120 Hz** synced scroll · **< 0.5 ms** live edit recompute |
| **500 MB–2 GB minified JSON** | Virtual pretty-print and collapsible tree without modifying the file | Instant formatting & folding on disk-unchanged single-line JSON |
| **100,000+ cursors** | Multi-select and batch replace across massive files | **120 Hz** multi-cursor editing · Vim mode · GPU minimap |

![Tamp side-by-side diff view](assets/tamp-diff.png)

## Highlights

- **Multi-GB editing without OOM** — memory-mapped opening, incremental syntax highlighting (accurate even 50 MB into a single line), instant undo/redo, and crash-safe atomic saves that never duplicate the file in memory.
- **Editable Filter Lens + `tail -f`** — filter 10 GB logs by literal text or regex, edit or batch-replace matching lines directly inside the filtered view, and tail live logs without losing your scroll position.
- **120 Hz Side-by-Side Diff** — compare gigabyte files side by side with inline word/character highlights, collapsible unchanged context, `F7`/`Shift+F7` hunk navigation, and live in-place editing.
- **Structured JSON / YAML / TOML View** — switch between **Source**, **Structured**, and **Split** (`Cmd/Ctrl+1/2/3`), toggle zero-copy virtual pretty-print (`Cmd/Ctrl+Shift+P`), filter keys/values, copy paths or values, and jump straight to the exact source line.
- **Native desktop experience** — OS-native open/save/folder dialogs, lazy folder sidebar (`Cmd/Ctrl+B`), macOS native menu bar & file-association support, dedicated Settings tab (`Cmd/Ctrl+,`) with live font switching and 10 curated color schemes, **Vim mode** (`--vim`), **Sublime-style multi-select** (`Cmd/Ctrl+D`, `Cmd/Ctrl+Shift+L`, `Alt+Click`), **Command Palette** (`Cmd/Ctrl+P`), **GPU minimap** (`Cmd/Ctrl+M`), and full CJK IME support.

## Download

Prebuilt native binaries for **macOS (Apple Silicon)**, **Linux (`x86_64`)**, and **Windows (`x86_64`)** are available on [GitHub Releases](https://github.com/nameoverflow/tamp/releases):

- **macOS (`arm64`)** — `tamp-macos-arm64.zip` (`Tamp.app`, macOS 14+, ad-hoc signed)
- **Linux (`x86_64`)** — `tamp-linux-x86_64.tar.gz` (requires X11, Cairo, and Pango runtime libraries)
- **Windows (`x86_64`)** — `tamp-windows-x86_64.zip` (`tamp.exe`, native Direct3D 11)

Verify any archive against `checksums.txt`:

```sh
sha256sum -c checksums.txt   # Linux
shasum -a 256 -c checksums.txt  # macOS
```

## Quick CLI Usage

```sh
# Open a blank window or one or more files
tamp
tamp config.json deploy.yaml

# Live-filter a large log file and follow new lines as they arrive
tamp --filter ERROR --tail /var/log/app.log

# Compare two files side by side
tamp --diff old.log new.log

# Start directly in Vim mode
tamp --vim server.toml
```

### Key Shortcuts

| Action | Shortcut |
| --- | --- |
| Command Palette | `Cmd/Ctrl+P` |
| Editable Filter Lens | `Cmd/Ctrl+Shift+F` |
| Find & Replace | `Cmd/Ctrl+F` / `F3` |
| Next / Previous Diff | `F7` / `Shift+F7` |
| Virtual Pretty-Print (JSON) | `Cmd/Ctrl+Shift+P` |
| Source / Structured / Split | `Cmd/Ctrl+1` / `2` / `3` |
| Multi-Select (Next / All Lines / Click) | `Cmd/Ctrl+D` / `Cmd/Ctrl+Shift+L` / `Alt+Click` |
| Toggle Minimap | `Cmd/Ctrl+M` |
| Go to Line | `Cmd/Ctrl+G` |

## Build from Source

Requires the [Sidra](https://github.com/sidra-lang/sidra.sdr) toolchain (`v0.10.0`+) and `clang` (plus `libx11-dev libcairo2-dev libpango1.0-dev` on Linux):

```sh
# Build optimized release binary
MACOSX_DEPLOYMENT_TARGET=14.0 sidra build --target native --release -o build/tamp

# Optional: package macOS Tamp.app bundle
MACOSX_DEPLOYMENT_TARGET=14.0 make app

# Run test suite and headless smoke check
MACOSX_DEPLOYMENT_TARGET=14.0 sidra test
./build/tamp --smoke
```

## License

Licensed under the [GNU Affero General Public License v3.0 (AGPL-3.0)](LICENSE).
