# Handoff: GSX Office (cloud session to local Mac session)

## a. State
- `main`: see the final SHA in the handoff reply (head is the revert commit `5401f2e` plus this doc). All pushed.
- `handoff/wip` = `6db9114` (main at `5ba8c81` + temporary on-screen undo readout in `DoUndo`). Broken-by-design debug code; not for main.
- `claude/slides-fix` = `de69a7d` (already merged into main). Local worktree `slides-fix-wt` in the container (cloud only).
- Nothing uncommitted. The Mac checkouts are tarball extracts under `GSX-test/rel/` (no git).
- Skill repo `GSOS-Apple-Progrogramming-Claude` main `31ad21c` + new lessons (see h).

## b. Current task: GSX-Write 0.2
Done (coded; `[emu]` screenshots only): unsaved-changes prompt (Save/Don't Save/Cancel, shown on New, Open, Close, Quit, go-away), Redo menu item, caret blink, Option/Apple arrow movement, Save-length fix (L-037), Apple-N/Q prompt paths, Cancel and Don't Save paths.
Remaining: make Undo work on device (L-040); fix garbled bar (L-041); font and size (core has `GP_FONT`/`GP_SIZE`, measure callback `Measure(ctx,font,size8,face,ch)`; UI still uses fixed `LINE_H = 10`; Font Manager is the risky part); clear formatting (Style>Plain should also reset font/size); save-then-reopen round trip on the emulator; then docs, README status, tag 0.2.
Next step I planned: rerun the scenario with the readout build (`handoff/wip`) to see the `gx_story_undo` return code.

## c. Open bugs
1. Undo leaves text (seen, repeatable, 3 runs). Repro: GSX-Write, type AB after "centered", Apple-Z. Tried: repaint via `RefreshAll` (bc8aebb), menu id 250 to 265 (5ba8c81). Theory: either the key equivalent never reaches `DoUndo`, or `gx_story_undo` returns an error (undo stack empty because the stack is cleared/replaced after Save As or because `ES()` differs). Host tests of undo pass.
2. Garbled menu bar behind the prompt (seen once, `shotsI/view_10_ask_on_quit.png`, after Apple-Q). Not seen after Apple-N. Not investigated.
3. Possibly: 0.1 release assets carry the `WriteTo` bug (Save As reports failure). Decide whether to cut 0.1.1/0.2.

## d. Verification
- `[host]` 0.1 era: `make check` 599,866 checks 0 failed, `tests/test_craft_bridge.py` 0 mismatches, `tests/test_bridge.py` OK, `tests/test_prodos.py` OK. Not rerun after the 0.2 UI edits (UI code is not host-built).
- `[emu]` (screenshots, not hand-tested): 0.1 volume launcher/Grids/Write/Slides; 0.2 prompt window; Save As to "RT2" succeeded with no prompt afterwards (`view_3_saved`, run `shotsG/H/I`); Option-Left moves to word start (`shotsH view_7`); Cancel returns to the document; Don't Save quits to shell.
- Never tested: Undo/Redo working, caret blink (frames 6b/6c not compared), Apple-Left/Right line movement, save then reopen, font/size, launch outside the ORCA shell, transitions beyond Fade/Wipe, decks > 2 slides, real hardware.

## e. Build and test
Mac, project `/Volumes/Mingus/Apple IIGS`:
- ROM: `/Volumes/Mingus/Apple IIGS/IIGS-ROMs/ROM03`
- Boot: `/Volumes/Mingus/Apple IIGS/TOSEC-Apple II GS Software Image Collection/System Software 6.0.1 Harddisk (1989)(Apple).2mg`
- Byte Works: `/Volumes/Mingus/Apple IIGS/The Software/For Emulators/Byteworks.po`
- Source image (staged from `d0f257d`, volume `GSX.WE`): `/Volumes/Mingus/Apple IIGS/GSX-test/rel/WE.2mg` (restage with `python3 tools/mkorca_src.py` for newer code; the scenario at `5ba8c81` was run against this older staged image, so re-stage to test 5ba8c81 and later, including the id-265 Undo change)
- Office image: `/Volumes/Mingus/Apple IIGS/GSX-test/GSX-OFFICE.2mg`
- Emulator driver: `/Volumes/Mingus/Apple IIGS/GSX-test/skillrepo/tools/cidergs-headless` (cgh at `tools/cgh.py`; older pull, lacks the abs-cwd fix)
- Run: fetch tarball by SHA into `GSX-test/rel`, then `python3 tools/gsx_headless_ui.py --cgh <driver> --rom <ROM> --boot-disk <boot> --orca-disk <byteworks> --src-disk <WE.2mg> --src-volume GSX.WE --office-disk <office> --png-dir <rel/shotsK> --app view > log 2>&1 &`, wait ~140 s, read PNGs. Mac Bash calls cap near 2 min.
- IMPORTANT: the last runs (shotsG/H/I) used `WE.2mg` staged at `d0f257d`, i.e. the source image may not contain later edits; `gsx_headless_ui.py` stages source itself only if it does so from the tarball; verify by checking the screenshot differences (Redo/Undo id change) or restage first.
- Next free `GSX.SEGn`: not tracked in repo; none existing on disk (`ls` found none), start at `GSX.SEG1`.
- Release build: `python3 tools/build_release.py` (see docs/on-device-notes.md).

## f. User decisions and instructions
- Names: GSX Office (package), GSX-Write, GSX-Grids, GSX-Slides; ProDOS names GSXOFFICE/GSXWRITE/GSXGRIDS/GSXSLIDES.
- Print = 1.0; pictures = stretch 0.9; spelling = 1.5+; no real hardware until 1.0.
- Strategy agent said no runtime plugins before 1.0; user said stay on plan and do not log it.
- Permissions: standing git/gh (see user preferences). The user said "Always run this when needed" for the headless-emulator run commands.
- Do not edit `config.kegs`, do not stop the user's own emulator, no installs on the Mac beyond repo tarballs, no broad Mac searches, never commit ORCA/Byte Works/Apple/ROM/disk files. Spell paths literally in Mac commands. Auto-mode denials are not retried by another route.
- User asked about `settings.local.json` allow rules; I gave the list from `skills/iigs-dev/templates/settings.local.example.json` and did not edit it.

## g. Pending
No scheduled tasks, watches or background jobs from me; `ps` on the Mac showed no `gsx_headless_ui` processes. The user interrupted my last Mac run (`shotsJ`, built from `6db9114`); it may have left a partial folder `rel/shotsJ` and an extracted tarball, no process. Open question for user: cut a 0.1.1 with the Save fix?

## h. Stale docs / lessons
- README status and `docs/on-device-notes.md` still describe 0.1; 0.2 not documented.
- `docs/feature-plan.md` 0.2 rows are not marked shipped.
- Lessons L-037 to L-041 added to `docs/lessons-gsx.md` (pushed). General ones (L-037 free-then-use length, L-038, L-039, reserved menu ids 250-254) pushed to the iigs-dev skill gotchas.
