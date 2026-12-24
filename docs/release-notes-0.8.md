# GSX Office 0.8: speed

0.8 makes all three apps much faster. **Emulator only:** every time below was measured in CiderGS at 2.8 MHz with a ROM 03. Nothing has run on a real Apple IIgs.

## Before and after

### Standard benchmarks (`tools/measure.py`, sample documents, median of 3)

| App | Action | 0.7 (s) | 0.8 (s) | Faster by |
|---|---|---|---|---|
| Write | Launch | 12.08 | 9.10 | 1.3x |
| Write | Keystroke | 0.88 | 0.25 | 3.5x |
| Write | Return | 2.55 | 0.60 | 4.3x |
| Write | Full repaint | 2.48 | 1.00 | 2.5x |
| Grids | Launch | 17.02 | 8.28 | 2.1x |
| Grids | Move selection (arrow) | 5.62 | 0.13 | 43x |
| Grids | Type first character | 5.63 | 0.17 | 33x |
| Grids | Return | 11.83 | 0.30 | 39x |
| Grids | Full repaint | 6.03 | 3.00 | 2.0x |
| Slides | Launch | 7.85 | 6.67 | 1.2x |
| Slides | Select a slide | 1.92 | 0.95 | 2.0x |
| Slides | Start show | 2.38 | 1.43 | 1.7x |
| Slides | Next slide (with transition) | 13.68 | 1.38 | 9.9x |

### Large documents

These were timed once each while the change was being made, not again on the final combined build.

| Document | Action | Before (s) | After (s) |
|---|---|---|---|
| Write, 39 KB plan | Key at top | 3.72 | 0.43 |
| | Key at end | 6.23–6.32 | 0.28 |
| | Delete at top | 3.87 | 0.43 |
| | Return at top | 3.92–4.05 | 1.20–1.32 |
| | Return at end | 6.47 | 1.37 |
| Write, sample table | Key in a cell | 0.68–0.75 | 0.35–0.40 |
| Grids, nine-sheet case | Open | 51.7 | 35.9–39.1 |
| | Change a cell nothing reads | 48.5 | 2.0 |
| | Change an input much of the model reads | 48.6 | 8.0 |
| | Undo those two changes | 55.1 / 55.2 | 5.2 / 11.1 |
| | Clear a cell | 49.2 | 10.6 |
| | Redo that clear | 54.6 | 10.7 |
| Slides, 16-slide test deck | Next slide, transition kinds 1–8 | about 20–150 | 2.6–6.2 |

The large-document "before" figures for Write and Grids were taken part way through 0.8, so the gain since 0.7 is larger than shown.

### Size

The optimiser makes the apps about a fifth smaller (from 1.55 MB to 1.26 MB when it was turned on; later features of this release add back about 30 KB).

## Also changed

- Slides titles now use the Title style.
- Choosing a menu command with no document open beeps instead of hanging the machine.
- Fixed, found in code review of this release: an undo that runs short of memory now changes nothing instead of stopping half way (Write) or later hitting the wrong cell (Grids); a refused entry in manual calculation no longer leaves a wrong result; typing over a selection clears its highlight; removing a section break lays the text out again; unknown data from newer files survives a text replace when there is undo history; sideways slide transitions keep their colours (not yet with Letter-size slides). Write now has an 8 KB stack; it had little margin in 4 KB.
- Fixed, present before 0.8: `COUNTIF` and related functions with an error value as the criterion crashed; deleting a row inside a two-cell merge saved a file that would not reopen.

## Known issues

Read these before you keep anything you care about in GSX Office. Keep a second copy of important documents.

| Severity | Problem | Issue |
|---|---|---|
| High | A document that saves to over 60,000 bytes can never be reopened, and Save reports success | #1 |
| High | Write crashes if you type after closing the document | #2 |
| High | A formula with about 15 or more nested parentheses overflows the stack; 18 crashes Grids | #3 |
| High | Saving to a full disk destroys the previous good copy | #4 |
| Medium | Save fails with only a beep when memory is very low | #5 |
| Medium | Undo on a large Write document takes about 44 s | #6 |
| Low | Some slide transitions show wrong colours with Letter-size slides | #7 |
| Low | Data from newer files can be lost on text replace | #8 |

## Still slow or not done

- Grids: full repaint (target 1.5 s), launch, and scrolling by one row (about 5 s).
- Grids: undo after paste, format, sort and sheet operations still saves the whole workbook, so expect tens of seconds on a large one.
- Write: Return in a long document (target 0.3 s). Undo on a long document takes about 44 s.
- Write: keys can be lost when typing fast in a table cell (also true in 0.7).
