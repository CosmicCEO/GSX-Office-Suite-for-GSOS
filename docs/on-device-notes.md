# On-device notes (ORCA/C 2.3.0 B1, GS/OS 6.0.1, CiderGS)

Names: the apps were renamed for 0.1: GSX View is now GSX-Write (`gsxwrite`), GSX Grid is GSX-Grids (`gsxgrids`), GSX Slides is GSX-Slides (`gsxslides`); the package is GSX Office. Older sections below keep the names used when the runs were made.

What the first real runs taught us. Everything here was observed in the emulator, not on hardware.

| Finding | Effect | What we did |
|---|---|---|
| ORCA/C passes a `double` in SANE extended form; the bytes at `&v` are not IEEE binary64 (1.0 printed as `00 00 00 00 00 00 00 80`) | A byte copy of a double is wrong; GSX stores numbers as IEEE | `gx_wb_f64` / `gx_rb_f64` encode and decode arithmetically (`frexp`, `ldexp`, `floor`); tested against `memcpy` for ~600k values on the host |
| A decimal literal such as `1.01` is held in extended precision | `double == literal` can be false after a correct round trip | Test code compares against a `double` variable |
| A code segment cannot pass 64 KB | One 200 KB segment fails to link ("Code exceeds code bank size") | The staging script adds `segment "NAME";` per file and splits the two largest files |
| ProDOS root directory holds at most 51 entries | Compile output filled it; "Error writing ...root" | Sources live in a `/SRC` folder, which can grow |
| No `memmem` (GNU extension) in ORCA's `string.h` | "type conflict" errors in test code | `ondevice/t.h` supplies one |
| `EXEC` only changes the shell's current language | `exec compall` gives "unknown parameters on line" | Use `execute compall` or just `compall` |
| `int` is 16 bits, `long` 32 bits | The core's explicit-width types held | No changes needed |
| Emulated runs are slow | `test_edit` (3000 random edits) takes minutes | `ondevice/t.h` can shorten the loops |

Toolbox findings from GSX View (also emulator only):

| Finding | What we did |
|---|---|
| `control.h` has `#define family 0x007F`; our `gx_common.family` field broke every header that used it (345 errors) | Renamed the field to `fam`. Watch for other Toolbox macro names (`ok` in `dialog.h`, `topMost`, `NULL`) when naming core identifiers |
| Window frame bits `0xD5E4` (title, close, zoom, grow, vertical scroll, move) with `SetDataSize` give working scroll, resize, zoom and move through `TaskMaster` | Layout width is fixed at 600 px; no reflow on resize yet |
| The QuickDraw underline face bit did not show | `gsxview.c` draws the underline itself with `GetPen`/`LineTo` |
| `SFGetFile` works after `startdesk(640)` without starting Standard File separately | Used as is |

Editing findings from GSX View (emulator only; the numbered lessons L-015 to L-021 live in the iigs-dev skill repo):

| Finding | What we did |
|---|---|
| The Toolbox click count did not give double and triple clicks | Count clicks from `when` and `where` with `GetDblTime()` |
| The Scrap Manager works after `startdesk(640)` | Cut, Copy and Paste use scrap type 0 |
| A full repaint per keystroke is unusable | Width and face caches, changed-lines repaint, incremental layout in the core (`gx_layout_update`) |
| Caret and selection drawn with `InvertRect` | Hidden before any edit; table cells use their own geometry |
| Shift-Tab was not delivered | Option-Tab and Apple-Tab go to the previous cell |
| `SFPutFile` works for Save As | The sample is never overwritten; file type is whatever `fopen` gives |

Not checked: real hardware, memory use under the Memory Manager, speed.

Headless emulator results (commit `00f2733`, image `GSX.SEG19`, driver from the iigs-dev skill repo, `[emu]`):

| Check | Result |
|---|---|
| `compall`, `testall`, four suites | smoke 37/0, Word 364/0, Grid 304/0, Deck 53/0 |
| `buildview` (GSX View with New and pending style) and `buildgrid` (GSX Grid 0.1) | compile 0 errors, link OK |
| GSX Grid, scripted | opens BUDGET with headers and right-aligned numbers; typing 500 in B3 recalculates Total to 1,700.00; `=B2*2` in C2 shows 2,400.00; Apple-S opens the Save As dialog |
| GSX View, scripted | File > New, Bold with no selection applies to the typed word, Align Center works |

`tools/gsx_headless_ui.py` reproduces the UI run and saves screenshots. GSX Grid round trip, scripted: edit B3 to 500, Save As `RT1`, quit, relaunch, File > Open..., type `RT1`, Return: B3 shows 500.00 and Total 1,700.00. GSX View round trip, scripted: File > New, type with bold and centering, Save As `RT2`, quit, relaunch, open `RT2`: text, bold and centering are all kept. Not checked yet: long documents, tables after reopen.

## GSX Office start screen (commit `cfbe059`, image `GSX.SEG25`, `[emu]`)

`platform/gsxoffice.c`: a window with Word, Grid and Slides rows. A click on a row (or `w`, `g`, `s`, or `1`-`3`) starts the app with the GS/OS `QuitGS` call and a pathname (`1/gsxview` next to the launcher, then the current directory). All three rows start their app (Slides since the L-030 fix).

| Check | Result |
|---|---|
| `buildoffice` | compile 0 errors, link OK (2 segments) |
| Start screen draws | title, three bordered rows, bold app names |
| Press `g` | GSX Grid starts with the BUDGET sample |
| Apple-Q in Grid | the start screen is back (restartable quit) |
| Click the Word row | GSX View starts with the welcome sample |

Found on the way: the first build printed `Loader: Not found` because the linker writes a shell executable (`$B5`); `QuitGS` needs a GS/OS program (`$B3`). The build scripts now end with `filetype <app> S16`. Apps started from the shell by name are unaffected.

Run it with `tools/gsx_headless_ui.py ... --app office`.


## GSX Slides from the start screen (branch `claude/slides-fix`, image `GSX.S8`, `[emu]`)

Run with `tools/gsx_headless_ui.py ... --app office`, which now builds in one emulator session (`compall`, `buildview`, `buildgrid`, `buildoffice`, `buildslides` last) and runs in a fresh one on the built volume (L-030).

| Check | Result |
|---|---|
| `buildslides` | link OK, 12 segments, $36722 bytes; `GSXSLIDES` is S16 |
| Start screen | Slides row in bold, "Presentations: slide list, show with transitions" |
| Press `s` | GSX Slides starts with the INTRO sample: "1 GSX Office [Fade]", "2 What is here [Wipe]" |
| Apple-G | show starts on slide 1 ("GSX Office", "Word, Grid and Slides for GS/OS") |
| Space | wipe to slide 2: a frame-by-frame capture shows slide 2 coming in from the left while the right of slide 1 is still on screen; ends on "What is here" with three bullets |
| Delete | back to slide 1 |
| `q`, Apple-Q | show ends, Slides quits, the start screen is back |
| Menu bars | each app shows its own bar after a `QuitGS` launch (L-035; before the fix Grid showed "Edit, Apple, File" and Slides garbled titles) |

Not checked: other transition kinds on screen (only Wipe was captured mid-way), Open... with Standard File, a deck with more than two slides, real hardware, launching from the Finder without the ORCA shell.

## Release volume 0.1 (`tools/build_release.py`, commit `0ba9099`, `[emu]`)

`tools/build_release.py` compiles the apps in the headless emulator (Slides last, L-030), copies the linked programs out of the emulator's copy of the source volume, and writes a fresh ProDOS volume `GSX.OFFICE` (1 MB, `.po` and `.2mg`): `GSXOFFICE`, `GSXWRITE`, `GSXGRIDS`, `GSXSLIDES` (all S16, aux $0100), `README`, and `SAMPLES/{WELCOME,BUDGET,INTRO}`. Sizes: GSXWRITE 260,929 bytes, GSXGRIDS 236,477, GSXSLIDES 235,646, GSXOFFICE 13,524. Volume layout verified with `mkprodos.py --verify`.

Booted in the emulator with the volume mounted, `prefix :GSX.OFFICE`, `gsxoffice` (screenshots checked, not hand-tested): the start screen draws with GSX-Write, GSX-Grids and GSX-Slides rows; `g` starts GSX-Grids with BUDGET; Apple-Q returns to the start screen; a click on the GSX-Write row starts GSX-Write with WELCOME; `s` starts GSX-Slides with the INTRO slide list; Apple-G starts the show; Space shows slide 2. Not tested: launching from the Finder with no ORCA shell, transition kinds beyond Fade and Wipe, decks with more than two slides, real hardware. The volume contains programs linked against ORCA's libraries; the Byte Works licence terms for redistributing such programs are the project owner's call.

## Write 0.2 (`[emu]`, 2026-12-21)

Device suites: smoke 37/0, Word 373/0, Grid 304/0, Deck 53/0. UI scenario (`tools/gsx_headless_ui.py --app view`): typing, styles, Save As, undo, redo, Helvetica, Bigger, Plain, pending font and size, word-left, save and reopen keeping fonts, save prompt on New and Quit, Cancel, Don't Save. The Font Manager came up without extra setup beyond the code in `main`. A new Word document uses Times 12 (its `Normal` style), which 0.1 drew in the system font.
Not checked: caret blink, Shift-selection with the new keys, Option-Delete, Apple-Up/Down, table cells in a non-default font, real hardware, speed.
