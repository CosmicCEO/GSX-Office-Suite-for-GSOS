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

**L-030 · `[emu]` · Restarting the emulator between phases does not cure a missing link output.**
For GSX Slides (`cb3c710`): `execute buildslides` prints "12 segments ... done" yet the shell then answers "File not found" for the exe, while `buildgrid` run in the same session works. A `m.reset()` and a fresh `Orca.start()` between `compall` and the link changed nothing, the image had 7.8 MB free, and the volume header said 16384 blocks. Still open: what the link wrote. Do not repeat these probes.

**L-032 · check · Mount slot and ProDOS block count.**
A volume that lands on a floppy slot stops at 800 KB. Mount build disks as `s7dN` (the harness does: `m.status()["disks"]` lists them) and read the block count at offset 0x29 of the volume directory key block (block 2) to confirm the volume is as big as the image (GSX images: 16384 blocks = 8 MB).

**L-033 · host · Cross-check with independent readers.**
Writing .docx/.xlsx/.pptx through craft-libs (`gsx-craft gsxt2docx|xlsx|pptx`, GSX `685129f`) was verified by reading the output with three independent readers: the Python bridge, python-docx / openpyxl / python-pptx, and LibreOffice (PDF). That found three reader bugs in our own Python bridge (transitions inside `mc:AlternateContent`, the empty paragraph Word needs after a final table, column-width truncation). A round trip through your own writer and reader proves nothing about the third party.

**L-034 · `[emu]` · `QuitGS` needs an S16, not the linker's EXE.**
A launcher app starting another with `QuitGS` (pathname, flags `$8000` = restartable) printed `Loader: Not found` until the target was typed `$B3` (S16). ORCA's `link keep=x` writes a shell executable (`$B5`), which the shell runs by name but GS/OS will not quit-and-run. End the build script with `filetype x S16`. Verified in GSX `cfbe059`: start screen to Grid, Apple-Q back, click to Word. Shell launches by name keep working with S16.

