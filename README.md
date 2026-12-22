# GSX Office Suite for GS/OS

A concept for a **native office suite for the Apple IIgs** (65816 CPU, GS/OS) built on a modern, testable foundation: a word processor, a spreadsheet and a presentation app that share one document core and one compact file format, with a host-side bridge to today's open file formats.

> **Status: the portable core runs on a IIgs: it compiles with ORCA/C 2.3.0 B1 and its test suites pass in the CiderGS emulator (smoke 37/37, Word 364/364, Grid 304/304, Deck 53/53, the same counts as the Linux host). A first on-device app, GSX View (`platform/gsxview.c`), also runs in the emulator: it opens GSX Word files through the Standard File dialog and shows styled text and tables with a scroll bar. It now edits: caret, selection, cut/copy/paste through the Scrap Manager, text inside table cells, bold/italic/underline, paragraph alignment, undo, and Save / Save As (all tested in the emulator only).** Items marked **[verify]** in the spec depend on IIgs documentation that still needs checking.

### What exists and how it was checked

| Piece | Where | Check |
|---|---|---|
| Portable C core: GSX container, Word story engine, layout, tables, Grid (formulas, number formats, CSV, sort), Deck (slides, notes, transitions, outline import) | `core/` | `make check`: suites (462 + 1025 + 72 + 5 checks, plus formula and layout checks) under ASan/UBSan, including random-byte and mutation fuzzing of every loader and the formula parser |
| Portable core **on the device** (ORCA/C 2.3.0 B1, GS/OS 6.0.1, CiderGS) | `ondevice/`, `tools/mkorca_src.py` | `gsxsmoke.exe` 37/37, `tword.exe` 462/462, `tgrid.exe` 1025/1025, `tdeck.exe` 72/72, `tlayout.exe` 2385/2385 (emulated; real hardware untested) |
| `gsxconv` CLI (GSX <-> `gsxt` text, see `docs/gsxt.md`) | `tools/gsxconv.c` | `make build/gsxconv`, used by the bridge tests |
| Host bridge: docx/xlsx/pptx/csv/txt <-> GSX with loss report (`xRPT` chunk + `.loss.txt`) | `bridge/gsxbridge.py` (stdlib only) | `tests/test_bridge.py`, cross-checked by reading its output with python-docx, openpyxl and python-pptx |
| Word processor front end (GSX-Write) | `platform/gsxview.c` | Compiles with ORCA/C and runs in an emulator: menus, Open dialog, styled text via the core layout engine, tables, scrolling, resize, zoom. Editing, selection, clipboard, table cells, fonts and sizes, styles, undo and redo, Save, unsaved-changes prompt, lists, table editing, colours, page break, word count (0.4) |
| Spreadsheet front end (GSX-Grids) | `platform/gsxgrid.c` | Runs in an emulator: entry bar, recalculation, Cut/Copy/Paste, fill, formats, fonts, sort, find, go to, function menu, Open, Save |
| Start screen (GSX Office) | `platform/gsxoffice.c` | Runs in an emulator: lists Word, Grid and Slides, starts an app with a click or key through `QuitGS`; Apple-Q in an app returns to it. Word, Grid and Slides all start from it. |
| Toolbox front end sketch | `platform/gsxword.c` | **None: never compiled.** Older sketch, superseded by GSX View |
| ProDOS image builder (`.po`/`.hdv` + `.2mg`, up to 32 MiB) and verifier | `tools/mkprodos.py` | `tests/test_prodos.py`: round trips, tree files, subdirectories, corruption detection. **Self-consistency only; not yet mounted by an independent ProDOS tool or GS/OS.** |

`make check-host` runs the bridge and image tests; `make disk` builds `build/gsx-office.po` and `.2mg` with sample documents. Bridge MVP limits: Word keeps paragraphs, headings, bold/italic/underline, centre alignment and simple tables; Grid keeps values, formulas the core can parse, number formats and merges; Deck keeps title/body/notes text and transition kind. PPTX export writes speaker notes (checked by reading the result back with python-pptx). Test target for on-device work is the CiderGS emulator. **On-device build and tests:** `tools/mkorca_src.py` stages the core (renamed for ProDOS, CR line endings, code segments) and the Word/Grid/Deck suites into a ProDOS image; run `compall`, then one test build per shell session, (see `ondevice/README.md`). This needs a complete ORCA/C install (the ORCA/C 2.3 update package alone is not enough; it must go on top of an ORCA/C 2.1.x or 2.2.x install). ORCA files are never added to this repository (private-use license). The Python bridge is the tested default. A Rust bridge on the Craft libraries, `bridge-rs` (`gsx-craft`, see `bridge-rs/README.md`), now **reads and writes** .docx, .xlsx and .pptx through `craft-docx`, `craft-xlsx` and `craft-pptx`; turn it on with `python3 bridge/gsxbridge.py --craft ...` (or `GSX_ENGINE=craft`). `tests/test_craft_bridge.py` checks that both bridges read the sample files the same way and that files written by craft read back to the original; the written files also open in python-docx, openpyxl, python-pptx and LibreOffice. It expects craft-libs cloned next to this repository (revision in `bridge-rs/CRAFT_LIBS_REV`) and builds with `cd bridge-rs && cargo build --release`. Transition direction (wipe/push/cover/uncover) now travels in the gsxt `dir` field.

## Why this is feasible

The GS/OS Toolbox already provides the GUI (QuickDraw II, Window, Menu, Control and Dialog Managers, LineEdit, TextEdit, Font Manager, Print Manager, Scrap Manager, Standard File, Resource Manager). SANE provides floating point. So the work is the document engines, not a widget toolkit. The hard parts are the text engine, a 2.8 MHz CPU, 16-bit integers with 64 KB bank limits, and bitmap-only fonts. The estimate for the locked scope is **about 0.9-1.5 person-years**, roughly 10-14 months for a team of two.

## Scope (locked)

| Module | In | Out |
|---|---|---|
| **Word** | Styled text, paragraph and character styles, tables, headers and footers, footnotes, Print Manager output | Charts, equations, floating layout and text wrap, track changes |
| **Spreadsheet** | Grid, number formats, a core function set on SANE, sorting, tables shared with Word | Charts, pivots, macros |
| **Slides** | Masters and layouts, text and image placeholders, a few shapes, **transitions only**, full-screen show | Animations, SmartArt, audio and video |

**Dropped from the project:** draw/art, page layout, telecom, database, OpenType/outline fonts, charts, slide animations.

**Platform:** native GS/OS (System 6.x) with the stock Toolbox and installed bitmap fonts. **No OS modifications.** GS/OS is extendable (system tools, inits, drivers, FSTs, NDAs/CDAs, CDevs), but nothing in this scope needs it, and patching the system file or ROM is fragile. Modern open-format support comes from the host bridge, not from changes to the OS.

## Architecture

```
 Modern world                                    Apple IIgs (65816, GS/OS)
 .docx .xlsx .pptx .odt .rtf .csv                Native apps, compact format
        |                                                ^
  Host-side readers/writers                              |
        |                                                |
  Bridge: modern model <-> GSX  -------------------------+
  (maps down gracefully, preserves the rest)
```

1. **Portable C core:** document model, text engine, calc engine, undo, command table, and a display-list layout. It is built for a 16-bit target but also compiles on a modern host for unit tests, fuzzing and round-trip tests.
2. **Thin Toolbox UI layer:** menus, windows and dialogs using QuickDraw II, the stock fonts and the Print Manager.
3. **GSX interchange format:** one small chunked file format for all three apps (see below).
4. **Host-side bridge:** converts `.docx`, `.xlsx`, `.pptx`, RTF, ODT and CSV to and from GSX.

### One document idea for all modules

- A **story** is a run of text with paragraph and character formatting. Word bodies, table cells, footnotes, headers and footers, and slide text boxes are all stories, so there is a single text engine.
- **Tables** share one grid structure between Word and the spreadsheet, so moving data between them is cheap.
- **Boxes** (positioned rectangles) exist only for slide placeholders, shapes and images.
- **Every action is a registered command** (menus, shortcuts, undo, scripting), so features are not tied to UI code.
- **Undo is snapshot-based** with shared blocks, which fits handle-based memory in small RAM.
- **Layout produces a display list** that the renderer paints. It is cached per page and updated incrementally so a 2.8 MHz machine stays responsive.

### Hardware limits the design respects

Bitmap fonts only; Mac OS Roman text (no Unicode); 16-bit `int`; 64 KB bank boundaries (documents are held as many small handles, never one big array); SHR display with no anti-aliasing or alpha; no JPEG or PNG decode on device (images are converted on the host to SHR previews); a baseline of 2 MB RAM is recommended.

## GSX: the interchange format

GSX is a little-endian, byte-aligned, chunked format kept entirely in the data fork. It is cheap to read on a 65816 and designed so **nothing the IIgs cannot edit is lost**.

- **Chunks:** 4-letter tag plus a 24-bit size and a flags byte. An uppercase first letter means critical (refuse if not understood); lowercase means ancillary (skip on read, copy on write).
- **Property lists** in styles use tag-length-value entries, so unknown properties survive.
- **Preserve-unknown:** unmodeled content (charts, comments, animations, text wrap) is kept as blobs anchored to an object id. Large originals stay in a host sidecar store, identified by UUID and hash, with a map from each object to its source node.
- **Edit flags:** every object records whether it was edited on the IIgs, so a round trip regenerates only what changed and copies everything else back unchanged.
- **Loss report:** the bridge writes one the app can show on open.

Full details are in [`docs/gsx-interchange-spec.md`](docs/gsx-interchange-spec.md).

## Host-side bridge and prior art

The bridge maps each modern document model to GSX and back, degrading gracefully: fonts map to the nearest installed bitmap font, colors quantize to the IIgs palette, floating images become inline, and charts or SmartArt become placeholder boxes with the original preserved for export.

The open-source **Craft apps** by ArtCraft ([WordCraft](https://github.com/storytold/wordcraft), [GridCraft](https://github.com/storytold/gridcraft), [DeckCraft](https://github.com/storytold/deckcraft), with shared crates in [craft-libs](https://github.com/storytold/craft-libs)) are written in Rust under MIT or Apache-2.0 and already read and write `.docx`, `.xlsx`, `.pptx`, RTF, ODT and more. The plan is to reuse them as the **host-side conversion layer**, and to borrow their design ideas (strict layering, a command registry, snapshot undo, display lists, preserving unknown content, an explicit feature catalog). Their code does not run on a 65816: Rust has no usable target for it, and their models are far larger than this machine can hold. Reuse on the device is limited to behavior specifications and test cases (for example spreadsheet function semantics and number formats).

**Pin and re-survey.** The Craft projects change quickly (hundreds to thousands of commits a week) and their models keep getting richer. The bridge is built against a **pinned revision** of the shared craft-libs crates (`wordmodel`, `docx`, `xlsx`, `pptx`, `odf`, `rtf`, `csv`, `codepage`) rather than app internals, is re-surveyed at each pin bump, and keeps its mapping layer thin and driven by fixture documents. Prefer calling the library crates directly over shelling out to the command-line converters, whose arguments have changed upstream.

Clean-room note: no code or assets from AppleWorks GS or other proprietary products are used or copied.

## UI mockup

A design reference for the look and feel (640 mode, black, white and two grays, menus and Apple-key shortcuts, no toolbar). These are pictures of static HTML pages, not the running app. The HTML sources are in [`docs/mockup/`](docs/mockup/) and the decisions behind them are in [`docs/ui-decisions.md`](docs/ui-decisions.md).

| Word (Style menu) | Grid (Number Format) | Slides (Transition) |
|---|---|---|
| ![Word mockup](docs/mockup/word.png) | ![Grid mockup](docs/mockup/grid.png) | ![Slides mockup](docs/mockup/slides.png) |

## Feature plan

The reference apps' feature catalogs, mapped to GSX release tiers (0.2 through 1.0): [`docs/feature-plan.md`](docs/feature-plan.md), with the per-feature matrix in [`docs/feature-matrix.csv`](docs/feature-matrix.csv).

## Build order

1. Core and text engine, plus the GSX format
2. Word processor
3. Spreadsheet, with tables shared into Word
4. Slides on top of the text engine
5. Host bridge, built alongside from step 2 so round trips are tested early
6. Distribution disk image, built reproducibly from the release artifacts (see below)

## Distribution: GS/OS hard disk image

The suite ships on a **bootable-capable GS/OS hard disk image** so it can be used on real hardware, flash-based drives and emulators without hand-copying files.

- **Primary image:** a **ProDOS-format volume of up to 32 MB** (the ProDOS limit of 65,535 blocks of 512 bytes), as a raw block image in **ProDOS order** (`.hdv` / `.po`), plus the same image in a **2IMG (`.2mg`) wrapper** for emulators and tools that expect a header. A ProDOS volume works on any IIgs with System 6.x and with CompactFlash/SD hard-disk adapters. Long file names would need an HFS volume (31 characters instead of 15), which is an alternative if ProDOS names prove too tight.
- **Contents:** the three apps (Word, Grid, Slides), shared resources, sample documents and templates in GSX, a bundle of host-converted sample files, and documentation. Folder layout, file types and auxtypes follow the file-type decisions still open in the spec.
- **System software:** whether the image can include System 6.x depends on the redistribution rights for those files, which must be confirmed before shipping. If they cannot be included, ship an **apps-only volume** to be added to a user's own System disk, and document the install steps.
- **Smaller variants:** an 800 KB 3.5-inch image for a minimal install, if the apps fit once built.
- **Reproducible build:** the image is assembled in CI from release artifacts with cross-platform ProDOS image tools (for example Cadius or CiderPress II), checksummed, and smoke-tested in an emulator where headless testing allows.
- **Naming:** the volume name, file types and auxtypes are registered consistently with the spec so the Finder shows the right icons and opens documents in the right app.

## Biggest risks

1. The word processor's text engine: the largest piece, at 2.8 MHz with 64 KB bank limits.
2. Keeping the bridge honest, since the modern models are much richer than the IIgs subset.
3. Print quality and font availability, limited to the installed bitmap fonts.

## Open decisions

See section 13 of the spec. The main ones are file type and auxtype allocation, where per-object edit flags live in each record, the date encoding, SANE double compatibility, the image codec (PackBytes or plain RLE), and where the sidecar store lives.

## Toolchain (planned)

ORCA/C and ORCA/M for the native build (with 65816 assembly for hot paths), a host compiler for tests of the portable core, and a GS emulator for smoke tests. Distribution images (ProDOS volume, 2IMG wrapper) built with standard cross tools.

## License

[MIT](LICENSE). This covers this repository's own content. Third-party tools and the Craft projects used by the bridge keep their own licenses, and Apple system software is not covered (see the distribution section).
