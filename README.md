# GSX Office Suite for GS/OS

A native office suite for the Apple IIgs (65816, GS/OS 6): a word processor, a spreadsheet and a presentation app on the stock Toolbox. They share one document core and one compact file format, and a host-side bridge converts to and from `.docx`, `.xlsx` and `.pptx`.

> **Status: 0.8.1 (pre-release). All three apps run in an emulator (CiderGS/KEGS, ROM 03, System 6.0.1). Nothing has been tested on real IIgs hardware.** Real hardware and printing gate 1.0.


https://github.com/user-attachments/assets/1d2a41fa-44d3-4793-8a59-d136fa6ffd25

Using Bernie Unleashed 4.2.0 emulator (www.bernie.gs)

## Download

Get `GSX-OFFICE-0.8.1.2mg` (or `.po`, or the `.zip`) from [Releases](https://github.com/CosmicCEO/GSX-Office-Suite-for-GSOS/releases). Mount it next to your GS/OS 6.0.x system, or copy the files to a hard disk, and run `GSXOFFICE`. Keep the volume name `GSX.OFFICE` so the samples open at start-up. The volume holds the apps only, not System software.

## What the apps do

| App | In 0.8.1 |
|---|---|
| **GSX-Write** | Styled text, named and custom styles, colour and highlight, paragraph layout, bullets and numbering, tables with styles, sort and formulas, headers, footers, page numbers, page setup, sections and columns, footnotes, ruler, zoom, symbols, borders and shading, tab stops, multilevel lists, formatting marks, page borders, insert date, find and replace, templates, document properties, undo and redo |
| **GSX-Grids** | Formulas with more than 100 functions, defined names, number formats, fonts, merge and cell styles, tables, data validation, filter, remove duplicates, text to columns, fill series, custom sort, multiple sheets, freeze panes, zoom, header and footer, properties, typed money and dates, date, custom and accounting formats, colours and borders, conditional formatting, column filter, format painter, copy sheet, undo and redo |
| **GSX-Slides** | Layouts and masters, themes, slide sorter, text boxes with the Write text engine, shapes with align and distribute, tables, speaker notes and handouts, footer and slide numbers, date and time field, line styles, transparency, size and position by number, replace fonts, format painter, outline import, links, properties, full-screen show with transitions, undo and redo |
| **GSX Office** | Start screen that launches each app; Apple-Q in an app returns to it |

Write, Grids and Slides have a panel under the menu bar with a style or layout list, format controls and each app's own tools (View > Button Panel hides it), and a context menu on Control-click.
| GSX-Write | GSX-Grids |
|---|---|
| ![GSX-Write with a sample business plan](docs/screenshots/write.png) | ![GSX-Grids with sample planning figures](docs/screenshots/grids.png) |

| GSX-Slides | Style list in the panel |
|---|---|
| ![GSX-Slides with a sample deck](docs/screenshots/slides.png) | ![The style list open in GSX-Write](docs/screenshots/write-list.png) |

*0.8.1 in an emulator (CiderGS). The sample company is fictional.*

## Known limits

- **Emulator only.** No real hardware, no other System version.
- No printing (1.0). No pictures.
- Undo in Grids and Slides keeps up to 16 copies of the whole document, 64 KB in all, so large files get fewer steps.
- Column selection works in body text only.
- Grids header and footer text is stored, not printed. `TRANSPOSE` does not spill. `INDIRECT` does not read the R1C1 form.
- Slides has no pictures or emoji. Hyperlinks are shown, not opened. Table cells take character formatting but not paragraph formatting.
- The apps are large (GSX-Write is about 550 KB), so the release volume is 2 MB. Copy the apps to a hard disk.
- Memory: all four apps start and take input with the emulator's expansion memory set to 1 MB (ROM 03); less was not tried for 0.7, and large documents were not tried. 2 MB or more recommended.
- Formulas can be nested 16 deep.
- Speed: much faster than 0.7; times are in [`docs/release-notes-0.8.md`](docs/release-notes-0.8.md) and [`docs/release-notes-0.8.1.md`](docs/release-notes-0.8.1.md). Some actions on large documents still take tens of seconds.
- The bridge does not carry all formatting; what it drops is listed in a loss report.

## How it was checked

| Piece | Where | Check |
|---|---|---|
| Portable C core: container, text engine, layout, tables, formulas, deck | `core/` | `make check`: host suites under ASan/UBSan with random and mutated-input fuzzing |
| The same core on the device (ORCA/C 2.3.0 B1) | `ondevice/`, `tools/mkorca_src.py` | In the emulator: smoke 37, Word 572, Grid 2124, Deck 311, Layout 2385, Section 115 checks, 0 failed |
| Apps | `platform/` | Release volume boots and starts each app from the start screen; many new 0.7 features driven by script in the emulator; [`docs/0.7-scope.md`](docs/0.7-scope.md) says which. Not every menu item has been driven |
| Bridge | `bridge/gsxbridge.py` (Python, standard library only), `tools/gsxconv.c` | `make check-host`; tests that need missing Python packages are skipped |
| Optional Rust bridge on the Craft libraries | `bridge-rs/` | `tests/test_craft_bridge.py` (see `bridge-rs/README.md`) |
| ProDOS image builder | `tools/mkprodos.py` | Round-trip tests; images mount in GS/OS in the emulator |

## Build

```
make check          # host tests
make check-host     # bridge and image tests
```

On-device builds need a complete ORCA/C install (see `ondevice/README.md`); `tools/build_release.py` makes the release volume with a headless emulator. ORCA, Apple and Byte Works files are private-use licensed and are never added to this repository.

## Scope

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

The design reference for the look (640 mode, menus and Apple-key shortcuts). These are static HTML pictures from `docs/mockup/`, not screenshots; decisions are in [`docs/ui-decisions.md`](docs/ui-decisions.md).

| Word (Style menu) | Grid (Number Format) | Slides (Transition) |
|---|---|---|
| ![Word mockup](docs/mockup/word.png) | ![Grid mockup](docs/mockup/grid.png) | ![Slides mockup](docs/mockup/slides.png) |

## Plan

[`docs/feature-plan.md`](docs/feature-plan.md) has the releases and what moved out of each; [`docs/feature-matrix.csv`](docs/feature-matrix.csv) lists every feature. Next are the open [issues](https://github.com/CosmicCEO/GSX-Office-Suite-for-GSOS/issues) found in 0.8.

## License

[MIT](LICENSE). This covers this repository's own content. Third-party tools and the Craft projects used by the bridge keep their own licenses. The released programs are built with ORCA/C and linked against its libraries. Apple system software is not covered.
