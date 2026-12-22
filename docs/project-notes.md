# GSX project notes (status, architecture, open items)

Project-specific notes for people and agents working on GSX. General IIgs / GS/OS / ORCA knowledge lives in the separate `iigs-dev` skill (https://github.com/CosmicCEO/GSOS-Apple-Progrogramming-Claude); the GSX-specific details of its lessons are in `docs/lessons-gsx.md`.

A concept for a native office suite for the Apple IIgs: Word, Grid (spreadsheet) and Deck (slides) sharing one document core and one compact chunked file format, plus a host-side bridge to docx/xlsx/pptx/csv.

## Status (at 0.6)

- GSX-Write, GSX-Grids, GSX-Slides and the GSX Office start screen run in CiderGS from the release volume. What each does: README. Real hardware untested.
- The portable core builds with ORCA/C 2.3.0 B1; device and host suites pass (counts below).
- `platform/gsxword.c` is an old sketch that was never compiled. Treat as superseded.
- Host bridge (Python standard library, plus an opt-in Rust engine `bridge-rs` on craft-libs): docx, xlsx, pptx, csv, txt to and from GSX with a loss report `[host]`.

## Scope (locked)

| Module | In | Out |
|---|---|---|
| Word | styled text, paragraph/character styles, tables, headers/footers, footnotes | charts, equations, floating layout, text wrap, track changes |
| Spreadsheet | grid, number formats, core functions on SANE, sorting, tables shared with Word | charts, pivots, macros |
| Slides | masters/layouts, text and image placeholders, few shapes, transitions only, full-screen show | animations, SmartArt, audio/video |

Dropped: draw/art, page layout, telecom, database, OpenType/outline fonts. No OS modifications.

## Architecture

1. Portable C core: document model, one story engine, calc engine, undo (snapshot-based, shared blocks), command table, display-list layout.
2. Thin Toolbox UI layer.
3. GSX interchange format: small chunked file, one for all three apps (`docs/gsx-interchange-spec.md`).
4. Host bridge.

Story = text run with paragraph and character formatting; used for Word bodies, table cells, footnotes, headers, slide text. Tables share one grid structure between Word and Grid. Every action is a registered command.

Core files: `gsx_base`, `gsx_story`, `gsx_common`, `gsx_word`, `gsx_layout`, `gsx_grid`, `gsx_formula`, `gsx_deck`, `gsx_macroman.inc`. Tools: `gsxconv` (GSX ↔ `gsxt` text), `mkprodos.py`, `mkorca_src.py`, `gen_macroman.py`.

## Open items (carry forward)

- 0.6 is released (GitHub pre-release). Next: 0.7 (`docs/feature-plan.md`).
- Device suites `[emu]` at 0.6: smoke 37, Word 477, Grid 1119, Deck 132, Layout 2385, 0 failed. The grid test file needs two code segments.
- Write and Slides share text drawing in `platform/gsxtext.h` (fonts, widths, colours, runs); the including program supplies `Common()` and `FacePt()`. Slides now links the word, table and layout modules.
- Open: a Grids selection move repaints the whole window, 5.5 s at 2.8 MHz `[emu]` (11 s after Return); same in 0.5. Planned: the 0.8 speed pass (screen drawing and text optimisation).
- Memory `[emu]`: all apps start at 1.25 MB; at 1 MB Grids does not load. The loaders now allocate the file's size, not 60,000 bytes.
- Speed `[emu]`, 2.8 MHz: no characters lost over 400. First key on an empty page not re-measured (0.65 s in 0.4).
- Not driven on screen in 0.6 `[verify]`: Slides Replace Fonts paths, pasting an object or slide into another deck (host test only), Outline and Shadow text, line-to-line arrow keys in a wrapped Slides box.
- Lesson L-054: one 32-bit multiply and divide added per measured character (zoom) was enough to drop typed characters. Keep the per-character path free of `long` math and rerun the typing test each release.
- Not driven on screen `[verify]`: Write Full Screen and ruler clicks, Grids delete and move sheet, Slides Delete Box while editing it, push transition direction.
- Cosmetic: scrollbar-like pixels remain at the screen edge right of the Slides window.
- Reflow on window resize (width fixed at 600 px).
- Real-hardware run; independent mount of the ProDOS image.

## Repository hygiene

The canonical GSX repo is `CosmicCEO/GSX-Office-Suite-for-GS-OS-` (git, MIT). The old numbered working copies are retired. Update the repo docs and this skill at each milestone or key learning, not only at the end.
