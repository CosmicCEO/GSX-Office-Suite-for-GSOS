# GSX-specific detail of the iigs-dev lessons

The general lessons (`L-nnn`) live in the iigs-dev skill repo (https://github.com/CosmicCEO/GSOS-Apple-Progrogramming-Claude,
`skills/iigs-dev/references/gotchas.md`). They are written without project names. This file keeps what GSX observed:
commits, image names, counts, helper names. Evidence tags are as in the skill.

## Short notes

- **L-001** The GSX helpers are `gx_wb_f64` / `gx_rb_f64` in `core/gsx_base.c`; tested against `memcpy` on about 600k values `[host]`.
- **L-003** The GSX replacement for `memmem` is in `ondevice/t.h`.
- **L-005** Object code per file was about 50-60 KB for the two biggest core files, `gsx_grid.c` and `gsx_formula.c`, which `tools/mkorca_src.py` splits in two (`SPLIT`). Segment names (`GXBASE`, `GXSTORY`, ...) are in its `SEGS` table.
- **L-009** The field that broke was `family` (`control.h` has `#define family 0x007F`); renamed `fam` in the core.
- **L-011** The core layout width is fixed at 600 px, so GSX View does not reflow on resize yet.
- **L-014** `test_edit` (3000 random edits) is shortened on device through a switch in `ondevice/t.h`. The whole GSX suite takes 12 s wall headless.

## Verbatim entries from the first version of the skill (GSX names kept)

**L-015 · `[emu]` · The Toolbox click count did not give double and triple clicks.**
Symptom: double-click and triple-click both acted as single clicks. Fix: count clicks yourself from `when` and `where` (within `GetDblTime()` ticks and about 4 pixels), cycling 1, 2, 3. Worked in the emulator.

**L-016 · `[emu]` · Scrap Manager works after `startdesk(640)`.**
`ZeroScrap` / `PutScrap(len, 0, ptr)` / `GetScrapSize(0)` / `GetScrapHandle(0)` (under `HLock`) round-tripped plain text between the body and table cells. No separate Scrap startup was needed (compare L-013).

**L-017 · `[emu]` · Per-keystroke full repaint makes typing unusable.**
Cause: relayout and repaint of the whole page on every key. Fix in three steps, each tested: a per-face character width cache (a Toolbox width call per character is far too slow), repaint only the lines whose start, length, x, y or height changed, and an incremental layout in the core (`gx_layout_update`: re-lay out only the touched paragraphs and shift the rest). The host test compares every incremental result with a full layout over about 25,000 random edits `[host]`. Multi-byte edits (selection delete, paste) use a full repaint.

**L-018 · `[emu]` · Caret and selection by XOR.**
`InvertRect` draws and erases the caret and the selection. Hide it before any edit or scroll; every full repaint ends by drawing it again. Table text needs its own cell geometry (cell box from the row heights), and the caret in a cell works on that cell's story, not the body.

**L-019 · `[emu]` · Style commands and Save.**
Face toggling through `gx_story_format(GP_FACE)` and alignment through `gx_story_par_prop(GP_ALIGN)` work on body and cells; face changes need a width-cache and face-cache reset and a full repaint. `SFPutFile` works for Save As; written with `fopen("wb")`, so the ProDOS file type is whatever ORCA assigns `[verify]`. The built-in sample opens as read-only for Save (Save As instead).

**L-020 · `[emu]` · Shift-Tab did nothing.**
The Shift bit did not arrive with Tab in the emulator (cause not found; it may be the emulator host). Option-Tab and Apple-Tab work as "previous cell". Test any shifted special key on the target emulator before relying on it.

**L-021 · process · Test image per build.**
Each build gets a fresh volume (`GSX.SEGn`) from `mkorca_src.py --volume`; the emulator caches writes to an image, so eject the volume before reading saved shell output on the host. A `.po` and a `.2mg` of the same name are different files; save to the one you mounted.

**L-022 · `[emu]` · An agent can run the emulator: `cidergs-headless`.**
`tools/cidergs-headless/` (a headless build of the CiderGS/KEGS core, GPL-3.0) boots GS/OS 6.0.x, clicks, types, reads RAM and the text page, and writes PNG screenshots, driven over JSON lines (`tools/cgh.py`, `tools/orca.py`). Verified end to end on `GSX.SEG19` (commit `00f2733`): `execute compall` 0 errors, `gsxsmoke.exe` 37/0, `tword.exe` 364/0, `tgrid.exe` 304/0, `tdeck.exe` 53/0, 12 s wall in total at ZipGS 128. Compiler banner: `ORCA/C 2.3.0 B1`. Setup and commands: `references/headless.md`. The earlier rule "no agent can run the emulator, only the user mounts images and reports PASS or FAIL" no longer holds. Real hardware is still unchecked.

**L-027 · `[emu]` · Headless driver runs the whole GSX check on the Mac.**
`tools/run_gsx.py` on `GSX.SEG19` (`00f2733`): compall and testall pass; smoke 37/0, Word 364/0, Grid 304/0, Deck 53/0 in 12 s. It runs from a Mac checkout of this repo with the user's ROM 03, the TOSEC 6.0.1 hard disk, `Byteworks.po` and the staged images; `make` in `tools/cidergs-headless` needs only the Xcode tools. Fetch the repo as a `codeload.github.com` tarball into a new folder on the Mac.

**L-028 · `[emu]` · Scripted UI runs work.**
`Orca.run("execute buildview")` and `execute buildgrid` compile and link the front ends (0 errors). Then `m.type("gsxgrid\r")`, wait 15 s, `m.png`, and read the picture. Clicks use 640x400 screen coordinates; in a screenshot add about (32, 32) for the border (a cell at screenshot (165, 187) is click (133, 155)). Apple-key shortcuts through `m.hotkey("n", apple=True)` reach menu items. `tools/gsx_headless_ui.py` in the GSX repo does this for Grid and View. GSX Grid 0.1 worked on its first device run: headers, right-aligned numbers, entry, recalculation, and the Save dialog.

**L-030 · `[emu]` · After `execute buildslides` the ORCA shell fails every command; the program itself is fine.**
Symptom (GSX Slides, `cb3c710` to `d8c744b`): `execute buildslides` prints "12 segments, for a length of $000366F6 bytes ... done", then typing `gsxslides` prints a row of dots and `File not found: :GSX.S1:SRC:gsxslides`. Cause: the shell session, not the file. In that same session `gsxsmoke.exe` and even `filetype :HARDDISK:CGHW.EXEC $B0 6` (the driver's own scratch file) also answer "File not found", and a later `execute buildgrid` never finishes. The linked `GSXSLIDES` (S16, 13 OMF segments, largest $6CBF, segment lengths summing to exactly the $366F6 the linker printed, same layout as `GSXSMOKE.EXE`) runs in a fresh emulator session: slide list, show, next and previous. Why the Slides build breaks the shell is not known `[verify]` (its precompiled header `SLIDEAPP.SYM` is 117 KB against 22 to 46 KB for the other files; not tested as a cause).
Fix: build Slides last in a session (`build_release.py`, `gsx_headless_ui.py` do), and start programs in a fresh emulator session on the built image (`gsx_headless_ui.py` now uses one session to build and one to run). Earlier probes that `m.reset()` in the build session did not test this: typing after a reset is garbled (L-031).

**L-035 · `[emu]` · A `QuitGS` launch can leave the previous program's menus in the bar.**
Started from the GSX Office start screen, Grid showed "Edit, Apple, File" and Slides showed its Show menu followed by garbled titles (menus whose strings belonged to the program that had quit). Fix: right after `startdesk(640)` call `SetSysBar(NewMenuBar(NULL)); SetMenuBar(NULL);` so every program starts with an empty system menu bar. Verified: launcher, Grid, View and Slides all show their own bars after launches and Apple-Q returns.

**L-036 · process · `cgh.py` with a relative `cwd`.**
`Cgh(..., cwd="relative/dir")` writes relative disk paths into the emulator config while the emulator runs in that directory, so no disk mounts and the first `Orca.run` times out. Pass an absolute `cwd`.

**L-032 · check · Mount slot and ProDOS block count.**
A volume that lands on a floppy slot stops at 800 KB. Mount build disks as `s7dN` (the harness does: `m.status()["disks"]` lists them) and read the block count at offset 0x29 of the volume directory key block (block 2) to confirm the volume is as big as the image (GSX images: 16384 blocks = 8 MB).

**L-033 · host · Cross-check with independent readers.**
Writing .docx/.xlsx/.pptx through craft-libs (`gsx-craft gsxt2docx|xlsx|pptx`, GSX `685129f`) was verified by reading the output with three independent readers: the Python bridge, python-docx / openpyxl / python-pptx, and LibreOffice (PDF). That found three reader bugs in our own Python bridge (transitions inside `mc:AlternateContent`, the empty paragraph Word needs after a final table, column-width truncation). A round trip through your own writer and reader proves nothing about the third party.

**L-034 · `[emu]` · `QuitGS` needs an S16, not the linker's EXE.**
A launcher app starting another with `QuitGS` (pathname, flags `$8000` = restartable) printed `Loader: Not found` until the target was typed `$B3` (S16). ORCA's `link keep=x` writes a shell executable (`$B5`), which the shell runs by name but GS/OS will not quit-and-run. End the build script with `filetype x S16`. Verified in GSX `cfbe059`: start screen to Grid, Apple-Q back, click to Word. Shell launches by name keep working with S16.


**L-037 · `[emu]` · `WriteTo` compared a length after freeing the buffer.**
`gx_wb_free(&w)` clears `w.len`, so `n == w.len` was always false and every Save/Save As reported failure (the file was still written). Capture `want = w.len` before `fwrite`. Fixed in `gsxview.c` and `gsxgrid.c` (`d0f257d`). Found by drawing a debug string into the dialog; `fopen` tracing crashed the app.

**L-038 · `[emu]` · Headless relaunch after a quit is flaky.**
After `QuitGS`/Apple-Q the shell prefix resets to `/`, and typing a `prefix` command then fails with "keyboard did not accept all text". Run all checks in one session instead (`gsx_headless_ui.py`, `5d23463`).

**L-039 · `[emu]` · Option-Left via `m.hotkey("left", option=True)` types a stray character (¬).**
Use raw key codes: Option = 0x3A down, Left = 0x3B down/up, Option up. Then Option-Left moves by word.

**L-040 · `[emu]` · UNRESOLVED: Undo (Apple-Z) leaves typed text on screen.**
Typed "AB", Apple-Z: text unchanged, also after moving Undo to id 265 (250 is a reserved system-edit id; kept the move). Redo untested for the same reason. Host undo test passes. Next probe: on-screen readout of `gx_story_undo` return code (branch `handoff/wip`, `6db9114`), or choose Undo with the mouse to see whether the key equivalent or the handler is at fault.

**L-041 · `[emu]` · UNRESOLVED: menu bar shows garbage glyphs behind the Save-changes window.**
Seen in `view_10_ask_on_quit` (Apple-Q at the prompt): the menu bar title area is a row of `?` boxes. Not seen in shot 8 (Apple-N). Theory: Apple-Q highlights/redraws the menu bar while the custom modal is up.

**L-042 · `[emu]` · L-040 solved: a pending style made two undo steps per keystroke.**
`TypeKey` inserted and then formatted each character, so Apple-Z removed only the format snapshot. Fix: `gx_story_undo_join` after the format (host test `test_undo_join`).

**L-043 · `[emu]` · L-041 solved: menu id read after a nested event loop.**
`HandleMenu` took the menu id for `HiliteMenu` from `lastEvent` after `AskSave` had reused it for its own `TaskMaster` loop. The junk id drew garbage over the menu bar. Fix: copy the id on entry.

**L-044 · `[emu]` · After the Write 0.2 link the ORCA shell hangs on the next build.**
`execute buildgrid` after `execute buildview` in one session never finished (empty shell window); same family as L-030. Fix: `build_release.py` runs each build step in a fresh emulator session on the disk the previous one left.

**L-045 · `[emu]` · A local named like a typedef breaks ORCA/C.**
Moving the evaluator types `V` and `E` into a shared header made `static const char *E[]` in `gsx_grid.c` fail with `':' expected`. Host compilers accept the shadowing. Fix: long, prefixed type names (`gx_val`, `gx_ectx`).

**L-046 · `[emu]` · Copying a cell's shown text turns numbers into strings.**
Copy and the entry bar used the formatted value (`1,200.00`), which does not parse back as a number, so pasting or re-entering it silently changed the type. Fix: edit and copy the unformatted value. A number that does not fit its cell is drawn as `####`, never cut off.

**L-047 · `[emu]` · Recursive cell evaluation overflows the 65816 stack.**
Each reference to a not-yet-calculated formula cost a 2.7 KB value array plus frames, on a 4 KB stack: `tgrid.exe` died with `Detected trashed memory` ($0682) while every host run passed. It passed once by luck when run in the same shell session as the build. Fix: value stack on the heap, and cells calculated from a heap work list in dependency order. Run each suite in a fresh session before trusting it.

**L-048 · `[emu]` · At 2.8 MHz typed characters were lost.**
One keystroke took about 0.8 s to lay out and repaint; the event queue holds about 20 events, so steady typing overflowed it. Accelerated test runs never showed it. Fix: take every queued printable key and insert them together with one repaint. Measure typing at `speed(2)` with keys spaced like a typist.

**L-049 · `[emu]` · An identifier that the Toolbox already uses fails with a misleading error.**
`ok` gave `identifier expected`, a `Line` typedef and a second `askWin` gave `duplicate symbol`; host builds were clean. Fix: rename (`hit`, `TLine`).

**L-050 · `[emu]` · 640-mode text colours and `SetSolidPenPat` keep only two bits.**
Coloured text and highlights came out wrong. Fix: draw black on white, then paint the run with a full 32-byte dither pattern (`SetPenPat`): `modeOR` colours the ink, `modeBIC` colours the background.

**L-051 · `[emu]` · Linking the whole core into every app outgrew a 1 MB volume.**
Each app was about 350 KB. Fix: each app links only the core modules it calls (Write 173 KB, Slides 125 KB, Grids 280 KB).

**L-052 · `[host]` · Sorting rows left formulas pointing at the old row.**
`gx_grid_sort` moved token streams unchanged. Fix: shift relative references by the row distance.

**L-053 · `[emu]` · One `testall` session for all test programs no longer finishes.**
It passed 600 s, and a test program run in the shell that had just linked it hung too. Fix: build each test in one session and run it in the next (`BTWORD` and friends).

**L-054 · `[emu]` · A feature that added `long` math per character dropped typed keys.**
Zoom made `FacePt` do a 32-bit multiply and divide for every character measured; at 2.8 MHz a 400-character fast typing run lost characters that 0.4 kept. Fix: skip the math at 100%. Rerun the typing test every release.

**L-055 · `[emu]` · A test file can outgrow one code segment.**
The grid test stopped linking ("error found during link") while the apps with the same core linked. Fix: split it in `tools/mkorca_src.py` (`SPLIT`).

**L-056 · `[emu]` · A fixed 60,000-byte load buffer made Grids run out of memory at 1.25 MB.**
Fix: allocate the file's size.

**L-057 · `[emu]` · A Grids selection move takes 5.5 s to repaint at 2.8 MHz.**
The whole window is redrawn; Return commits and moves, so two repaints (11 s). Screenshots taken sooner show the previous value and look like a bug. Wait for the screen to stop changing before judging. Not fixed; 0.5 is the same.

**L-058 · `[emu]` · XOR with a black pen draws nothing.**
Edit frames and the caret were invisible on a dark slide. Draw them with a white pen (`SetSolidPenPat(15)`) instead.

**L-059 · `[emu]` · TaskMaster gave no click count with `wmTaskMask = 0x1FFF`.**
`wmClickCount` stayed below 2, so double-click did nothing. Each program counts clicks itself from `when`, `where` and `GetDblTime()`.

**L-060 · `[emu]` · The ORCA linker can write references to load segments that do not exist.**
`execute buildview` reported success, but GSX-Write stopped at launch with system error `$1101`. From some segment on, references to the static data segment (6) named segment 46. Relinking gave the same bytes, and changing the link order did not cure it. Replacing six small functions with macros and inline code did, so the trigger appears to be the number or size of symbols (cause not confirmed). `tools/check_omf.py` detects it and `tools/build_release.py` now fails on it.
It came back when the Grids functions were merged. The lasting fix was to stop linking `gsx_edit.c` into GSX-Write: the two functions `gsx_grid.c` needs moved to `gsx_ref.c`, which took about 45 KB off the program. When it recurs, link less into the program that fails.

**L-061 · `[emu]` · A button panel as a second window.**
A frameless window with `fVis|fQContent` below the menu bar takes clicks; the document window is moved down, so its scrolling and click mapping are untouched. Two traps: TaskMaster still brought the panel to the front until `tmContent` ($0080) was cleared from `wmTaskMask`; and opening a window over a scrolled document and closing it again repainted the wrong part until the document port was put back at origin (0,0) first. Under PRIZM's shell the program shares the window list, so a panel opened at the back is covered by the shell window: open it in front.

**L-062 · `[emu]` · `while (n) f(v[--n].p);` with a `gx_u32` index never ends.**
ORCA/C 2.3.0 B1 compiled the undo clean-up loop `while (got) gx_free(v[--got].tok);` (32-bit `got`, array of structures) into code that hangs; the host was fine. Fix: change the index in a statement of its own, `while (got) { got--; gx_free(v[got].tok); }`. The generated code was not studied. `v[k++] = x;` with a 32-bit index is used in many places and works; the pre-decrement inside the index of a structure whose member is then read is the case seen to fail. To `tools/orca.py` a failed suite looks much the same as a hang, because the end marker is never printed: look at the screen first, then put progress markers in the test.
