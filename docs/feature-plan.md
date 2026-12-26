# Feature plan: reaching the reference-app feature sets on GS/OS

GSX Office is three apps in one package: **GSX-Write** (word processor), **GSX-Grids** (spreadsheet) and **GSX-Slides** (presentations). The open-source **Craft** apps are the reference: [WordCraft](https://github.com/storytold/wordcraft), [GridCraft](https://github.com/storytold/gridcraft) and [DeckCraft](https://github.com/storytold/deckcraft). They publish their feature catalogs (the commands of the office suites they follow). This plan takes those catalogs as the full list, picks what fits the locked scope and the hardware, and schedules the rest.

Target: every catalog feature inside the locked scope is either **editable on the IIgs** or **preserved by the bridge** (kept intact through a round trip, not editable). Nothing is silently dropped.

## How the plan is measured

`tools/feature_matrix.py` reads the catalogs (feature names only) and writes [`feature-matrix.csv`](feature-matrix.csv): one row per feature with a tier and a note. The rules in that script are the plan; change a rule, rerun, review the diff. The catalogs were read at the revisions pinned in `bridge-rs/CRAFT_LIBS_REV` and the sibling checkouts of the three apps; reruns will move the counts as the Craft apps grow.

| Tier | Meaning |
|---|---|
| shipped | in the 0.1 volume (rows tiered 0.2 to 0.5 are also released unless noted) |
| 0.2 to 0.7, 1.0, 1.5 | planned release (printing is a 1.0 deliverable; spelling is 1.5 or later) |
| stretch | wanted, targeted at 0.9 if it fits (pictures) |
| host | done by the host bridge, not on the IIgs (PDF/PNG export, file-format conversion) |
| preserved | not editable on the IIgs; the bridge keeps it through a round trip (comments, tracked changes, pictures, charts, equations) |
| out | outside the locked scope, or needs an OS service stock GS/OS lacks (mail merge, ink, cloud, speech, add-ins) |

| App | Catalog features | shipped | 0.2 | 0.3 | 0.4 | 0.5 | 0.6 | 0.7 | 1.0 | 1.5 | stretch | host | preserved | out |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| GSX-Write | 529 | 16 | 21 | 13 | 25 | 10 | 3 | 67 | 1 | 2 | 1 | 2 | 125 | 243 |
| GSX-Grids | 296 | 4 | 0 | 27 | 14 | 16 | 0 | 53 | 10 | 0 | 0 | 3 | 0 | 169 |
| GSX-Slides | 191 | 0 | 0 | 0 | 13 | 5 | 13 | 35 | 1 | 2 | 11 | 8 | 0 | 103 |

Worksheet functions are tracked apart (below): GridCraft implements about 514 of Excel's 523; GSX-Grids has 29 today.

The point of the large "out" and "preserved" columns: the Craft apps copy a whole desktop suite. A 2.8 MHz machine with bitmap fonts targets the commands people use in everyday letters, budgets and talks.

## Releases

| Release | Theme | What lands (tier rows) |
|---|---|---|
| **0.1** | First volume | Start screen, Write view and edit (bold, italic, underline, centre, tables, Scrap, undo, Open, Save As), Grids view and edit (BUDGET, formulas, Save As), sample documents |
| 0.2 | Write: a real editor | Font and size, left/right alignment, New, Close with an unsaved-changes prompt, full caret movement, Select All, caret blink, clear formatting, undo and redo menu items |
| 0.3 | Styles and Grids editing | Write: style palette (paragraph and character styles), Find and Replace, justify, indent, line and paragraph spacing, plain-text paste. Grids: New and Close, clipboard, bold/italic/underline, alignment, number formats (currency, percent, comma, decimals), insert and delete rows and columns, row height and column width, AutoSum, fill down and right, clear. Function set A |
| 0.4 | **Slides arrive** | Slides: slide list pane, new, duplicate, delete, reorder, text editing, transitions with direction, full-screen show, open and save. Write: tables (insert, rows, columns, merge, size), bullet and numbered lists, page break, strikethrough, sub and superscript, colours, word count. Grids: sort, find, function picker, calculation options, show formulas, font and size. Function set B |
| 0.5 | Masters, notes, footnotes | Slides: one master with layouts, tables, notes page, from outline. Write: footnotes, ruler, zoom, symbol palette, borders and shading, format painter. Grids: multiple sheets, freeze panes, paste special (values), wrap text, hide and AutoFit |
| 0.6 | Undo, basics, Slides | Undo and redo in Grids and Slides. Then, in order: (1) Grids edit caret and arrow keys in a cell, Write Tab and line break in body text, Slides Cut/Copy/Paste menu items; (2) Slides text boxes on Write's text engine: fonts, styles, alignment, bullets, find and replace; (3) Slides rectangle, ellipse and line, colours, move, size and order, copy and paste of slides and boxes |
| 0.7 | Pages, Grids, documents as files | In order: (4) Write headers, footers, page numbers, margins, orientation and size; (5) Grids merge, cell styles, clear formats, series fill, custom sort, zoom; (6) Write table sort and formulas, repeat header rows, other editing and selection commands; (7) Grids tables, defined names, remove duplicates, function set C. Then: properties, templates (Write), data validation, text to columns, Grids header and footer |
| 0.7.x | Fixes and open questions | The items in [`0.7.x-open-issues.md`](0.7.x-open-issues.md) |
| 0.8 | Feature freeze and polish | No new features. Bug fixes, look and About boxes, memory and speed pass (including screen drawing and text optimisation, such as the Grids full-window repaint), bridge coverage for everything marked preserved |
| 0.9 | Beta | Pictures in Write and Slides from host-made SHR previews (stretch, if they fit), user guide, release candidates for the 1.0 print work |
| **1.0** | Print, floppies and real hardware | **3.5" floppy release** (800K disks; see decision 4). **Printing** through the Print Manager for all three apps, page setup and print area (Grids), page layout. The same tests on a real IIgs with a real printer driver (the only gate that needs hardware). **Speed gate** for all three apps (see [Speed gate](#speed-gate-10)) |
| 1.x (option) | Ribbon | One-row strip of clickable controls for common commands, showing current state. Not part of the 1.0 MVP. See [Ribbon option](#ribbon-option-1x) |
| 1.x | Interoperability | Exchange files with other platforms from inside GSX: import and export `.txt`, `.csv`, `.docx`, `.xlsx` and `.pptx` on the IIgs, without the Mac converter. Order and size not yet designed; memory and speed not measured. Recorded 2026-12-23 |
| 1.x (option) | User journeys | Help with what the user is trying to get done, beyond editing functions. See [User journeys](#user-journeys-option-1x). Not part of the 1.0 MVP. Recorded 2026-12-24 |
| 1.5 or later | Spelling | Spelling check with a dictionary that fits; thesaurus |
| 2.0 | Multiple documents | Two documents open at once in separate windows (for example two Slides files). Needs per-document state and a memory budget check on 1.25 MB |

Every release ends with the same exit check: all suites pass in the emulator (`[emu]`), the sample round trip through the bridge is clean, the release volume boots and starts each app (`tools/build_release.py`).

## Speed gate (1.0)

Added 2026-12-24. Responsiveness is treated as critical to sales and adoption. It applies to Write, Grids and Slides alike, measured at 2.8 MHz on a large sample for each app. A missed limit blocks the release. The work to meet it is 0.8.x optimization, done before 0.9 and 1.0. Exceptions, decided 2026-12-25: five timings move to 1.x optimization and do not block 1.0 (see [0.8.x next steps](0.8.x-next-steps.md)).

| Action | Limit |
|---|---|
| Click or keystroke | 0.5 s |
| Scroll one step | 1 s |
| Any edit or format | 2 s |
| Open to first screen | 10 s |

- Anything over 1 s shows a progress bar or busy pointer.
- `tools/measure.py` gains these cases, with a large sample for each app, and runs for every release.
- Each app gets the same improvements: redo only what changed, draw only what is visible, cache what is costly to work out, and finish the rest when idle.
- The limits are targets. None is shown to be reachable for every app, and only emulator measurements exist.

## Ribbon option (1.x)

Recorded 2026-12-22 as an option for a 1.x release. 1.0 stays a robust MVP without it. No design yet.

- **Idea:** clickable controls for everyday commands in all three apps, showing current state (bold pressed, current font and alignment). References: AppleWorks GS and the Craft apps.
- **Standing decision:** [`ui-decisions.md`](ui-decisions.md) says "Toolbar: None"; adopting the ribbon changes that.
- **Height:** of 200 screen lines a document window has about 165. A one-row strip of 16 lines takes about 10% of it. A tabbed two-row ribbon is ruled out.
- **Speed:** a Grids full repaint already takes about 5.5 s at 2.8 MHz `[emu]`. The strip must redraw only the control that changed.
- **To check:** AppleWorks GS uses ruler icons and tool palettes rather than a ribbon, as far as known; not checked against a copy.
- **Open:** what it should improve first (finding commands, showing formatting, mouse speed or look); this decides the controls.

## User journeys option (1.x)

Recorded 2026-12-24 as options for a 1.x release. No design yet.

**Concept:** GSX Office helps with what the user is trying to get done around a document, not only with editing it. An idea that slows the apps down is a net loss.

Examples:

| Journey | What it could do | Speed, not measured |
|---|---|---|
| Never lose work | Keep the previous version on each save; a recovery copy every few minutes | The previous version should cost little. A recovery copy would pause the app while it writes |
| Get it onto paper | Page preview, fit to page, then print | Printing is already a 1.0 deliverable; preview and fit are the addition |
| Exchange with modern computers | Open and save `.docx`, `.xlsx`, `.csv` and `.txt` on the IIgs | See the Interoperability row above |
| Keep a small calendar | A simple calendar for dates and reminders | A separate program should not slow the other apps |

## Status at 0.6

0.1 to 0.6 are released or tagged. 0.6 delivered what its row above lists. Parts of the 0.2 to 0.6 rows were **not** built; each is marked "not built in 0.x" in the matrix with its new tier.

| Not built | Now |
|---|---|
| Grids undo (planned "all three apps", 0.2) | done in 0.6 |
| Slides undo beyond box text | done in 0.6 |
| Slides cut, copy, paste of slides and boxes | done in 0.6 |
| Grids merge and unmerge cells, cell indent, clear formats, custom sort, categorized function picker | 0.7 |
| Slides text formatting, alignment, bullets, find and replace | done in 0.6 |
| Slides hide slide, reset slide, change case, clear formatting, indents and spacing, align and distribute, paste special | 0.7 |
| Slides effect duration, advance timing, delete table row or column | 0.7 |
| Write Tab and line break in body text | done in 0.6 |
| Write delete next word, page up/down, replace one, find previous, Heading 3, select table/row/column/cell, next footnote, page-width zoom, clear all formatting | 0.7 |
| Write style editing, table styles, border painter, delete cells, extend selection; Slides master view, themes, layout editing, table merge and fill, slide sorter, document properties; Grids insert and delete cells | 0.7 |
| Spelling and thesaurus in Slides | 1.5 |
| Picture bullets, text effects, vertical text, right-to-left, East Asian text, equations, transition sounds, Morph | out |

The order for the rest of 0.6 and for 0.7 was approved on 2026-12-22. 0.6 (items 1 to 3) is released. Grids and Slides keep up to 16 saved copies of the whole document (64 KB in all); Slides also keeps its per-keystroke undo while a box is being edited.

## Status at 0.7

Every row in [`0.7-scope.md`](0.7-scope.md) is built; that file says what was driven on screen and what was only host-tested. Evidence is emulator and host only. "Summarize with PivotTable" and "Insert Slicer" moved to out (charts and pivots are out of scope), decided 2026-12-22.

Limits found while building, tracked in [`0.7.x-open-issues.md`](0.7.x-open-issues.md):

- Grids: function set C is the 30 functions listed below; `TRANSPOSE` does not spill; `INDIRECT` reads A1 references only; `SUBTOTAL` 1-11 includes filtered rows; turning Header Row off removes only the styling; header and footer text is stored but not printed.
- Slides: no emoji glyphs; hyperlinks are shown, not opened; handout slides-per-page changes the screen view only; layouts keep placeholder position, not formatting; table cells have plain text; master edits undo as one step per visit; indents and tabs are in pixels.
- Write: a table formula inserts its result as text; Paste Special "Formatted" remembers the last copy in the same document; Column Selection is body text only; templates need a writable volume.

The apps no longer fit a 1 MB volume; the release volume is 2 MB.

## GSX-Write

Reference: WordCraft, 529 catalog commands.

| Area | Plan |
|---|---|
| Text and keyboard | Typing, caret movement, selection by word, sentence and paragraph: 0.1 to 0.3. Core exists (`gsx_story`, `gsx_layout`); the work is UI wiring |
| Character formatting | Bold, italic, underline now; font and size 0.2 (bitmap sizes the system offers, nearest match on import); strike, super and subscript, colours 0.4 (16-colour palette) |
| Paragraph formatting | Left, right, justify, indent, spacing 0.2 to 0.3; bullets and numbers 0.4 (single level) |
| Styles | Palette of named styles from 0.3 (the core's style table exists); no style gallery thumbnails |
| Tables | Edit cells now; insert, delete, merge, size 0.4; borders and shading 0.5; sort and formulas 0.7 on the shared grid engine |
| Page items | Page break 0.4; footnotes 0.5; header, footer, page numbers 0.7; margins, orientation, size 0.7 (on screen); printing 1.0 |
| Find and Replace | 0.3, case and whole-word options only |
| View | Print layout view only; ruler and zoom 0.5; full screen 0.5 |
| Preserved, not edited | Comments, tracked changes, pictures, text boxes, fields, links, equations, charts, diagrams (125 catalog commands) |
| Out | Mail merge, ink, add-ins, cloud, accessibility tools, speech, content controls |

## GSX-Grids

Reference: GridCraft, 296 catalog commands and about 523 worksheet functions.

| Area | Plan |
|---|---|
| Cells and editing | Edit now; clipboard, fill and clear 0.3; paste special (values) 0.5 |
| Number formats | Core has them; commands and a Format dialog 0.3 |
| Rows, columns, sheets | Insert, delete, sizes 0.3; hide and AutoFit 0.5; multiple sheets 0.5; freeze panes 0.5 |
| Sort and find | Sort 0.4 (limited to a column range); find and replace 0.4; remove duplicates 0.7 |
| Tables | Header row, total row, banding 0.7 on the shared table structure |
| Names and calculation | Calculation options and show formulas 0.4; defined names 0.7 |
| Print | Page setup, print area and titles, printing 1.0 |
| Out | Charts, pivots, macros and scripts, queries, data types, forecasting, conditional formatting |

### Function tiers

The core evaluates 29 functions today (SUM, AVERAGE, MIN, MAX, COUNT, COUNTA, IF, AND, OR, NOT, ROUND, ABS, INT, MOD, SQRT, POWER, LEN, UPPER, LOWER, LEFT, RIGHT, MID, CONCAT, CONCATENATE, TRIM, SIGN, PRODUCT, ISNUMBER, ISBLANK, IFERROR, VLOOKUP, PI). Targets follow Excel's behavior as GridCraft's `function-parity.md` documents it, on SANE types.

| Set | Release | Functions |
|---|---|---|
| A (about 60) | 0.3 | Math: SUMIF, SUMIFS, SUMPRODUCT, CEILING, FLOOR, ROUNDUP, ROUNDDOWN, TRUNC, EXP, LN, LOG, LOG10, RAND, RANDBETWEEN, EVEN, ODD. Logic: TRUE, FALSE, IFS, XOR. Stats: COUNTIF, COUNTIFS, COUNTBLANK, AVERAGEIF, MEDIAN, MODE, LARGE, SMALL, RANK, STDEV, VAR. Text: FIND, SEARCH, SUBSTITUTE, REPLACE, TEXT, VALUE, REPT, EXACT, PROPER, CHAR, CODE, T |
| B (about 40) | 0.4 | Lookup: HLOOKUP, INDEX, MATCH, CHOOSE, ROW, COLUMN, ROWS, COLUMNS. Date and time: DATE, TODAY, NOW, YEAR, MONTH, DAY, HOUR, MINUTE, SECOND, WEEKDAY, DATEVALUE, TIME, EDATE, EOMONTH, DAYS, NETWORKDAYS. Financial: PMT, PV, FV, NPV, IRR, RATE, NPER, SLN. Info: ISTEXT, ISERROR, ISNA, ISLOGICAL, NA, TYPE |
| C (about 40) | 0.7 | Stats: AVERAGEA, MAXIFS, MINIFS, PERCENTILE, QUARTILE, CORREL, SLOPE, INTERCEPT, FORECAST. Math: SUMSQ, FACT, COMBIN, GCD, LCM, SUBTOTAL, AGGREGATE. Text: TEXTJOIN, CLEAN, UNICODE (as MacRoman), VALUETOTEXT. Lookup: XLOOKUP, OFFSET, INDIRECT, TRANSPOSE (fixed range), ADDRESS. Financial: DB, DDB, SYD, XNPV, XIRR |
| Out | none | Dynamic-array and lambda functions (FILTER, LET, LAMBDA, MAP and relatives), CUBE, WEBSERVICE, FILTERXML, COPILOT, PY. Parsed and preserved by the bridge; evaluated to a clear error on the device |

About 170 functions in total on the device; the host bridge keeps all others in the file untouched.

## GSX-Slides

Reference: DeckCraft, 191 checklist features.

| Area | Plan |
|---|---|
| Slides | Slide list pane (titles, not thumbnails; see `docs/ui-decisions.md`), new by layout, duplicate, delete, reorder: 0.4 |
| Text | Same story engine as Write; placeholders for title and body: 0.4 |
| Transitions | Kinds and direction (wipe, push, cover, uncover, fade and friends the core already carries): 0.4. This is the single animation-like feature in scope |
| Show | Full-screen show from the first or the current slide, keyboard and click advance: 0.4 |
| Masters, layouts | One master, a few layouts: 0.5; notes page 0.5; slides from outline 0.5 |
| Tables | The shared table structure: 0.5 |
| Shapes and format | Rectangle, ellipse, line; fill and line from 16 colours; move, size, order: 0.6 |
| Text formatting | Fonts, styles, colour, highlight, alignment, bullets, numbering, find and replace: 0.6 |
| Pictures | Stretch: the host converts to SHR previews; none decoded on the device |
| Print | Slides, handouts and notes through the Print Manager: 1.0 |
| Out | Animations, charts, diagrams, media, ink, comments, presenter view, ink during the show |

## Cross-cutting work

| Work | Why | When |
|---|---|---|
| Command registry on the device | Every menu action is a registered command, so the catalog ids map to code one to one and `feature_matrix.py` can later report implemented versus planned automatically | 0.2 |
| Undo and redo | Snapshot undo exists in the core; expose in all three apps | 0.2 |
| Shared font and size handling | Bitmap font availability, nearest-size matching, and the same on import in the bridge | 0.2 |
| Shared table engine | Write, Grids and Slides use one grid structure; build it once | 0.4 |
| Memory budget | Each app links only the core it calls (125 to 280 KB). At 0.5 all start at 1.25 MB; Grids does not at 1 MB `[emu]` | 0.4 |
| Speed | Incremental layout exists; keep a typing benchmark in the emulator; target one keystroke repaint inside half a second at 2.8 MHz | each release |
| Bridge | Keep up with every feature marked preserved: round-trip tests per feature, a loss report line for anything degraded | each release |
| Craft catalog re-survey | Rerun `tools/feature_matrix.py` at each craft-libs pin bump and review new rows | at each pin bump |
| Tests | One emulator scenario per release theme; sample files that use the new features | each release |
| Docs | A user guide page per app, a keyboard reference, and the release notes | 0.9 |

## Decisions made

1. **Printing** is a 1.0 deliverable, for all three apps. `docs/ui-decisions.md` (printing not in v1) is superseded.
2. **Pictures** stay a stretch goal for 0.9, via host-converted SHR previews.
3. **Spelling** is 1.5 or later.
4. **3.5" floppies** are in 1.0 scope (2026-12-24): three 800K disks, two as a goal. At 0.8.1 the apps total 1.3 MB, so one disk does not fit. Write, the launcher and the samples fit on one disk; Grids and Slides together are about 18 KB too big for a second. Needed: the launcher asks for the right disk (today it only finds apps on its own), and load times from floppy are measured. Printing will add code. The disks do not include GS/OS.

## Open decisions

1. **Per-app executables.** Each app links the full core today. A shared library or segment loader would cut size and load time; decide after the 0.4 memory measurements.

## Regenerate

```
python3 tools/feature_matrix.py --craft-root DIR --csv docs/feature-matrix.csv --summary
```

`DIR` holds checkouts named `wordcraft`, `gridcraft` and `deckcraft`. The script reads feature names only and stores no code or assets from those projects.
