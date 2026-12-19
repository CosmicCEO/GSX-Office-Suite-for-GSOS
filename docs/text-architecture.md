# Text architecture: one story engine, standard Toolbox pieces where they fit

Decision for all GSX apps (Word, Grid, Slides). Written after reading the IIgs documentation, not from memory.

## Decision

1. **The core story engine (`core/gsx_story.c`, `gsx_layout.c`) is the single model for text in every app.** Word body
   text, Slides text boxes and Grid cell text are all stories. It is portable C, runs on the host test suite, has undo,
   per-paragraph formatting, tables, and round-trips through the bridge.
2. **The on-device editing layer follows the standard IIgs behaviour** (the key and mouse behaviour that TextEdit
   documents) instead of inventing new conventions, and uses the standard tools for what they do well:
   - **Scrap Manager** for cut, copy and paste: plain text in the public text scrap (type 0) so other IIgs programs can
     paste from us, and styled GSX text in a private scrap type.
   - **LineEdit** for single-line fields (Grid formula bar and cell entry, dialog fields).
   - **Standard File** for open and save dialogs (already in use).
   - Standard Edit menu item ids (Undo 250, Cut 251, Copy 252, Paste 253, Clear 254).
3. **TextEdit (tool 0x22) is not used for Word body text.** It may be used for small single-format text areas
   (for example a notes pane) where its limits do not matter.

## Why not TextEdit for the Word body

Evidence from Apple IIgs Toolbox Reference Volume 3, chapter 49 (TextEdit), and the Byte Works "Toolbox
Programming in C" course, Lesson 11:

- **One ruler per record.** The TERecord field `rulerList` is documented as: "only the first ruler is currently used
  by TextEdit". The TEParamBlock flag `fSingleFormat` is documented "Only one ruler is allowed for record - must be set
  to 1". A ruler holds justification, margins, indents, line spacing and tabs. So alignment, indents and spacing
  cannot differ between paragraphs. Our own sample has a centred title over left-aligned text.
- **No horizontal scrolling and no wrapping text around pictures** (Byte Works course).
- **No undo call** in the TextEdit chapter. Edits made in TextEdit would not reach the core's undo.
- **No tables.** A table would need one TextEdit record per cell.
- **Tabs are left-justified only** (centre, right and decimal tabs are not available as real tab stops).
- **A second model.** TextEdit keeps its own text and style lists. Opening and saving would convert the story to and from
  TextEdit, losing anything TextEdit cannot represent (per-paragraph rulers, styles, markers).

What TextEdit does well is recorded so we reuse the behaviour: mouse selection with double click (word) and triple click
(line); command-arrow for word, option-arrow for line start or end, shift to extend a selection; delete, forward delete;
smart cut and paste (blank handling); caret blinking driven by idle events; a dirty flag that the program clears on save.

## Consequences and work list

- **Incremental layout in the core** (re-lay out only the edited paragraph and the ones that move). The IIgs is slow, and
  re-laying out the whole document per keystroke is the main cost left after the width and style caches.
- **Selection** with mouse and shift-arrows, then Cut, Copy, Paste and Clear through the Scrap Manager.
- **Caret in table cells**, then paragraph and character style commands, then Save.
- **Caret blinking** from null events, drawn in XOR mode, as the Byte Works course describes.

## Open points to confirm

- Toolbox Reference Volume 3 was written for an earlier system release than 6.0.1. The System 6.0 notes ("Toolbox Changes for System Software 6.0",
  TextEdit update) list only small fixes (scrolling past 64 KB, printable control characters, Command keys no longer
  swallowed), so the limits above still apply in System 6.0.1. Nothing found suggests multiple rulers were added.
- Memory use of a long document under the Memory Manager is not measured yet.

## Sources used (reference only, nothing copied into the repo)

- Apple IIGS Toolbox Reference Volume 3, chapter 49 TextEdit (public library copy on apple2.gs).
- Apple IIGS Toolbox Changes for System Software 6.0, "034 Text Edit Update".
- Byte Works, Toolbox Programming in C (1992), Lessons 11 and 12.
- ORCA/C `TEXTEDIT.H`, read from a System 6.0.1 image.
