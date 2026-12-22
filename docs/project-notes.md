# GSX project notes (status, architecture, open items)

Project-specific notes for people and agents working on GSX. General IIgs / GS/OS / ORCA knowledge lives in the separate `iigs-dev` skill (https://github.com/CosmicCEO/GSOS-Apple-Progrogramming-Claude); the GSX-specific details of its lessons are in `docs/lessons-gsx.md`.

A concept for a native office suite for the Apple IIgs: Word, Grid (spreadsheet) and Deck (slides) sharing one document core and one compact chunked file format, plus a host-side bridge to docx/xlsx/pptx/csv.

## Status (as of this snapshot)

- Portable C core compiles with ORCA/C 2.3.0 B1; suites pass in CiderGS: smoke 37/37, Word 462/462, Grid 1025/1025, Deck 72/72, layout 2385/2385 `[emu]`, one test build per session (L-053). Real hardware untested.
- GSX-Write (`platform/gsxview.c`, built as `gsxwrite`) edits in the emulator: caret, mouse selection (drag, word, paragraph), Cut/Copy/Paste/Clear/Select All through the Scrap Manager, typing in table cells, Style menu (bold, italic, underline, plain, alignment), undo, Save and Save As. 0.2 adds fonts and sizes (Font menu), Plain clears formatting, New/Close/Quit with a save prompt, redo, word, line, paragraph and document caret keys `[emu]`.
- `platform/gsxword.c` is an old sketch that was never compiled. Treat as superseded.
- GSX Office start screen (`platform/gsxoffice.c`): lists the apps, `QuitGS` to start one, verified in the emulator for Word, Grid and Slides. GSX Slides 0.1 (`platform/gsxslides.c`): slide list, show with transitions, next and previous `[emu]`. Build Slides last in an ORCA session and run programs in a fresh session (L-030).
- Host bridge (Python stdlib, plus an opt-in Rust engine `bridge-rs`/`gsx-craft` on craft-libs that reads and writes docx/xlsx/pptx, `--craft`): docx, xlsx, pptx, csv, txt ↔ GSX with a loss report; cross-checked by reading output with python-docx, openpyxl, python-pptx `[host]`.
- ProDOS image builder (`.po`/`.hdv`/`.2mg`, up to 32 MiB) and verifier: self-consistency tests only.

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

- 0.2, 0.3 and 0.4 are tagged. 0.5 to 0.7 are open.
- 0.4 adds `[emu]`: Write lists, table editing, colours, highlight, strikethrough, super/subscript, page break, word count; Grids sort, find, go to, function menu, manual calculation, show formulas, fonts and sizes; Slides text editing, slide reorder, transitions.
- Not in 0.4: Write table row/column/cell selection, delete cells, autofit; Slides notes view, images, shapes, text selection; Grids replace.
- Memory `[emu]`: all apps start at 1.25 MB. At 1 MB Write reports out of memory and Grids does not load (started from the ORCA shell).
- Speed `[emu]`, 2.8 MHz: no characters lost over 400 typed; the first key on an empty page takes about 0.65 s to show (target 0.5 s, not met).
- Bridge: list, colour, highlight, strike/super/sub, font, size and page break do not reach `.docx`; grid cell fonts do not reach `.xlsx`. All are listed in the loss report. Releases as in `docs/feature-plan.md`.
- Fixed after `v0.3` `[emu]`: typed characters were lost at 2.8 MHz (L-048).
- Not yet driven on screen: most Grids Sheet and Format items; Write Styles menu except Heading 1.
- Reflow on window resize (width fixed at 600 px).
- Real-hardware run; Memory Manager measurements; speed.
- Independent mount of the ProDOS image.
- Estimate: about 0.9–1.5 person-years (10–14 months, team of two). `[verify]`

## Repository hygiene

The canonical GSX repo is `CosmicCEO/GSX-Office-Suite-for-GS-OS-` (git, MIT). The old numbered working copies are retired. Update the repo docs and this skill at each milestone or key learning, not only at the end.
